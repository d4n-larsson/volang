/* serve_workers (spec 028): W worker processes, forked when the server starts, each run the setup once
 * and then answer one request at a time. The parent keeps the connections (serve.c's loop, R1): it gives
 * the oldest complete request to a free worker over that worker's request pipe and writes the response
 * the worker sends back on its control pipe, with the request's output (its stdout and stderr pipes)
 * written whole at that moment (R7). Messages on the control pipe use task.c's framing (task_send): the
 * task kinds for trace and recording events and the program's end, and the TW_ kinds below. */
#include "vo.h"

#define WORKER_MAX 64
#define PIPE_BYTES (1L << 20)
#define POLLIN 1
#define SIG_BLOCK 0
#define SIG_SETMASK 2
#define SIGPIPE 13
#define TM_TRACE 4 /* task.c's kinds */
#define TM_RECORD 5
#define TM_EXIT 3
#define TM_COUNTS 6

enum { TW_READY = 20, TW_SETUP_FAILED, TW_RESPONSE, TW_TAKE, TW_HOLD, TW_PUBLISH, TW_BACK_END, /* the last three: spec 070 */
       TW_HOLD_WS, TW_HELD_OP, /* spec 071 */
       TW_TEARDOWN }; /* spec 072: a teardown's result (ok byte, the error's text) */
enum { W_NONE, W_STARTING, W_READY, W_BUSY, W_BACK, W_TEARING }; /* W_TEARING: spec 072, it runs its teardown */

typedef struct Worker {
    long pid;
    int req, ctl, out, err; /* the parent's ends: requests to it; messages, stdout, stderr from it (-1: closed) */
    int state;
    long conn;   /* the connection of the request it holds, -1 */
    long number; /* that request's arrival number */
    int pair;    /* spec 063: the parent's end of a socket pair: a taken connection goes down it (-1) */
    int talking; /* spec 063: its handler holds the request's connection (it stays W_BUSY) */
    int held;    /* spec 070: its request's connection became a held stream: the response goes nowhere */
    long delivering; /* spec 071: the id of the held conversation whose message it handles, -1 */
    int deliver_end; /* that delivery is the conversation's end */
    int torn;        /* spec 072: its teardown's result came (TW_TEARDOWN) */
    long rooming;    /* spec 073: the room whose call it runs (its row), -1 */
    long room_gen;   /* that room's generation */
    SB *msgs, *obuf, *ebuf, *events; /* (globals are collector roots) */
} Worker;

static Worker sw[WORKER_MAX + 1]; /* the last one: the background process (spec 070) */
#define sw_bg (&sw[WORKER_MAX])
static long sw_n;
static Closure *sw_setup, *sw_answer; /* the functions the workers call */
static Closure *sw_back, *sw_back_next; /* spec 070: the background function of this server; of the next one */
static Closure *sw_deliver, *sw_deliver_next; /* spec 071: the delivery closure of held conversations (fn(S, str) -> str) */
static Closure *sw_rooms, *sw_rooms_next;     /* spec 073: the room closure (fn(S, str) -> str) */
static long sw_bg_started, sw_bg_again; /* when its run began; when to start it again (0: it runs, or never) */
static long sw_bg_pause;                /* the next pause, in seconds: 1, doubling to 30 */
static Node *sw_call;
static long sw_state; /* in a worker: the setup's result */
static long sw_answered; /* spec 055: responses relayed (the stop record's count of those drained) */
static int sw_pair = -1; /* spec 063: in a worker, its end of the socket pair (-1 elsewhere) */
static Closure *sw_teardown; /* spec 072: in a worker or the background process, its teardown (or 0) */
static int sw_stop_seen;     /* spec 072: in a worker or the background process, a stop byte was read */
static int sw_i_am_bg;       /* spec 072: this process is the background process */
static int sw_sleep_woken;   /* spec 072: the stop ended one of its sleeps (or its function's run is over) */
static int sw_teardown_blocks; /* spec 072: teardown blocks recorded in this server's stop */
static int sw_bg_failed;     /* spec 072: the background function's last run failed */
static int sw_cleanup;       /* spec 072: in the server, a worker's setup registered a teardown */
static StopCounts sw_counts; /* spec 072: what the stop's cleanup did */
static void worker_flush_events(void);
static void sw_write_all_held(void);
static void sw_held_answer(Worker *w, char *p, long len);
static int read_full(int fd, char *p, long n);

/* ---- spec 063 (research R1, R3): a handler in a worker takes its connection ---- */

#define AF_UNIX 1
#define SOCK_STREAM 1
#define SOCK_CLOEXEC 0x80000
#define SOL_SOCKET 1
#define SCM_RIGHTS 1

typedef struct IoVec {
    void *base;
    long len;
} IoVec;

typedef struct MsgHdr {
    void *name;
    int namelen;
    int pad0;
    IoVec *iov;
    long iovlen;
    void *control;
    long controllen;
    int flags;
    int pad1;
} MsgHdr;

typedef struct FdControl { /* struct cmsghdr with one descriptor */
    long len;
    int level, type;
    int fd;
    int pad;
} FdControl;

int sw_in_worker(void)
{
    return sw_pair >= 0;
}

/* Spec 075: the background process itself (not a task in it) starts workers, as a program does. */
int sw_may_start_workers(void)
{
    return sw_i_am_bg && task_depth == task_top_depth;
}

/* Spec 075: in a worker the background process started: the server's socket pair, its teardown and its
 * stop are the background process's, not this process's (outside a server, as in a program's worker). */
void sw_child_forget(void)
{
    if (sw_pair >= 0) sys_close(sw_pair);
    sw_pair = -1;
    sw_i_am_bg = 0;
    sw_teardown = 0;
    sw_stop_seen = 0;
}

int sw_pair_fd(void)
{
    return sw_pair;
}

long sw_talking(void)
{
    long n = 0;
    for (long i = 0; i < sw_n; i++) n += sw[i].talking;
    return n;
}

static void sw_gauge(void)
{
    sv_gauge_set();
}

/* At the first stop signal: every worker holding a conversation is woken (one byte, 9). */
static void sw_wake_talking(void)
{
    char stop = 9;
    for (long i = 0; i < sw_n; i++) /* spec 072 (R6): every worker, so stopping() can tell */
        if (sw[i].state != W_NONE && sw[i].pair >= 0) vo_syscall6(SYS_sendto, sw[i].pair, (long)&stop, 1, 0x4000 | 0x40, 0, 0);
}

/* Spec 072 (R7): a teardown's result (TW_TEARDOWN at p) from worker `number` (1-based; 0 the background
 * process): counted, and a record when it failed. */
static void sw_torn(Worker *w, long number, char *p, long len)
{
    w->torn = 1;
    if (rcd_mode == 1 && number > 0) { /* research R9: a block after every request's (the stop is last) */
        if (!sw_teardown_blocks++) sw_write_all_held(); /* (the held request blocks before the first) */
        Str *name = str_from_cstr("teardown");
        GC_ROOT(&name);
        rcd_event(EVK_TEARDOWN, 0, -1, 0, number - 1);
        rcd_take(w->events->ptr, w->events->len);
        w->events->len = 0;
        int ok = len >= 1 && p[0];
        rcd_event(EVK_TEARDOWN_END, name, ok ? EVR_OK : EVR_ERR, str_new(len >= 1 ? p + 1 : "", len >= 1 ? len - 1 : 0), 0);
        GC_UNROOT(1);
    }
    if (len >= 1 && p[0]) {
        sw_counts.torn++;
        return;
    }
    sw_counts.torn_failed++;
    Str *text = str_new(len >= 1 ? p + 1 : "", len >= 1 ? len - 1 : 0);
    GC_ROOT(&text);
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_cstr(sb, "\"worker\":");
    sb_str(sb, int_to_str(number));
    sb_cstr(sb, ",\"error\":");
    json_str_into(sb, text);
    Str *fields = sb_finish(sb);
    GC_ROOT(&fields);
    rt_log_write(2, str_from_cstr("\"teardown_failed\""), fields);
    out_flush();
    GC_UNROOT(3);
}

/* Sends one byte (1 granted, else the refusal: 2 busy, 3 bytes after the request) and, when granted, fd. */
static void sw_send_fd(int pair, char what, long fd)
{
    IoVec v = {&what, 1};
    FdControl c = {sizeof(long) + 2 * sizeof(int) + sizeof(int), SOL_SOCKET, SCM_RIGHTS, (int)fd, 0};
    MsgHdr m = {0, 0, 0, &v, 1, what == 1 ? &c : 0, what == 1 ? (long)sizeof c : 0, 0, 0};
    vo_syscall3(SYS_sendmsg, pair, (long)&m, 0x4000 /* MSG_NOSIGNAL */);
}

/* spec 083: one descriptor over a datagram or stream Unix socket (the terminators hand the server its
 * connections), and receiving one: the descriptor (close-on-exec), or -1 when none is waiting. Spec 124:
 * with the client's address (a sockaddr_in, 8 bytes) after the byte. */
void fd_send(int sock, long fd, const char *addr)
{
    char what[9] = {1};
    mem_copy(what + 1, (char *)addr, 8);
    IoVec v = {what, sizeof what};
    FdControl c = {sizeof(long) + 2 * sizeof(int) + sizeof(int), SOL_SOCKET, SCM_RIGHTS, (int)fd, 0};
    MsgHdr m = {0, 0, 0, &v, 1, &c, (long)sizeof c, 0, 0};
    vo_syscall3(SYS_sendmsg, sock, (long)&m, 0x4000 /* MSG_NOSIGNAL */);
}

long fd_receive(int sock, char *addr)
{
    char what[9] = {0};
    IoVec v = {what, sizeof what};
    FdControl c = {0};
    MsgHdr m = {0, 0, 0, &v, 1, &c, sizeof c, 0, 0};
    long n;
    do n = vo_syscall3(SYS_recvmsg, sock, (long)&m, 0x40000000 /* MSG_CMSG_CLOEXEC */ | 0x40 /* MSG_DONTWAIT */);
    while (n == -4);
    if (n != sizeof what || what[0] != 1 || c.level != SOL_SOCKET || c.type != SCM_RIGHTS) return -1;
    mem_copy(addr, what + 1, 8);
    return c.fd;
}

/* In a worker: asks the server for the connection of the request being handled; its descriptor, or -1
 * with *why. The server decides by the bound (research R3). */
long sw_take(long kind, long max_open, char **why)
{
    long msg_[2] = {kind, max_open};
    worker_flush_events();
    task_send(TW_TAKE, (char *)msg_, sizeof msg_);
    char what = 0;
    IoVec v = {&what, 1};
    FdControl c = {0};
    MsgHdr m = {0, 0, 0, &v, 1, &c, sizeof c, 0, 0};
    long n;
    do n = vo_syscall3(SYS_recvmsg, sw_pair, (long)&m, 0x40000000 /* MSG_CMSG_CLOEXEC */);
    while (n == -4);
    while (n == 1 && what == 9) { /* a stop byte meant for the handler before: not the answer */
        sw_stop_seen = 1;
        do n = vo_syscall3(SYS_recvmsg, sw_pair, (long)&m, 0x40000000);
        while (n == -4);
    }
    if (n == 1 && what == 1 && c.level == SOL_SOCKET && c.type == SCM_RIGHTS) return c.fd;
    *why = what == 2 ? "busy" : what == 3 ? "bytes after the request" : "no connection";
    return -1;
}

/* ---- spec 070 (research R1, R2): a worker asks the server to hold its request's connection, or to
 * publish. The answer comes on the socket pair: for a hold one byte (1 granted, 2 busy, 3 bytes after the
 * request, 4 no connection); for a publish the byte 7 and the count. ---- */

static int sw_stopping; /* in the server: the first stop signal came */

/* The next byte on the pair that is not a stop byte; 0 when the pair is closed. */
static int sw_answer_byte(void)
{
    char what = 9;
    int read = 0;
    while (what == 9) {
        if (read) sw_stop_seen = 1; /* spec 072: the stop byte came before the answer */
        long n = sys_read(sw_pair, &what, 1);
        if (n == -4) {
            what = 9;
            continue;
        }
        if (n != 1) return 0;
        read = 1;
    }
    return what;
}

static void sw_ask(int kind, Str *a, Str *b)
{
    GC_ROOT(&a);
    GC_ROOT(&b);
    worker_flush_events();
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_bytes(sb, (char *)&a->len, 8);
    sb_str(sb, a);
    sb_str(sb, b);
    task_send(kind, sb->ptr, sb->len);
    GC_UNROOT(3);
}

/* In a worker: the request's connection becomes a held stream; 0 with *why when refused. */
int sw_hold_ask(Str *spec, Str *first, char **why)
{
    sw_ask(TW_HOLD, spec, first);
    int what = sw_answer_byte();
    if (what == 1) return 1;
    *why = what == 2 ? "busy" : what == 3 ? "bytes after the request" : "no connection";
    return 0;
}

/* In a worker: text to the streams on topic; how many (0 when the server is stopping or gone). */
long sw_publish(Str *topic, Str *text)
{
    sw_ask(TW_PUBLISH, topic, text);
    long n = 0;
    if (sw_answer_byte() != 7 || !read_full(sw_pair, (char *)&n, 8)) return 0;
    return n;
}

/* Spec 071: in a worker, the request's connection becomes a held conversation; 1 with *id, or 0 with
 * *why. */
int sw_hold_ws_ask(Str *spec, Str *first, long *id, char **why)
{
    sw_ask(TW_HOLD_WS, spec, first);
    int what = sw_answer_byte();
    if (what == 1 && read_full(sw_pair, (char *)id, 8)) return 1;
    *why = what == 2 ? "busy" : what == 3 ? "bytes after the request" : "no connection";
    return 0;
}

/* Spec 071 (research R5): in a worker or the background process, an operation on held conversations
 * (6 send, 7 publish, 8 join, 9 leave, 10 close); the result text as __serve_hold gives it (*bad: an
 * error value). */
Str *sw_held_op(long op, Str *a, Str *b, int *bad)
{
    GC_ROOT(&a);
    GC_ROOT(&b);
    worker_flush_events();
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_bytes(sb, (char *)&op, 8);
    sb_bytes(sb, (char *)&a->len, 8);
    sb_str(sb, a);
    sb_str(sb, b);
    task_send(TW_HELD_OP, sb->ptr, sb->len);
    GC_UNROOT(3);
    int what = sw_answer_byte();
    long n = 0;
    if (what && !read_full(sw_pair, (char *)&n, 8)) what = 0;
    *bad = what == 5 || what >= 8;
    if (what == 5) return str_from_cstr("a conversation has 1 to 16 topics");
    if (what == 8) return str_from_cstr("the state is larger than the limit"); /* spec 073: rooms */
    if (what == 9) return str_from_cstr("a member is not a held conversation");
    if (what == 10) return str_from_cstr("this server has no room function");
    if (op == 7) return int_to_str(what == 1 ? n : 0);
    return str_from_cstr(what == 1 ? "ok" : what == 6 ? "taken" : what == 7 ? "full" : "gone");
}

static Str *sw_500(void)
{
    return str_from_cstr("HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
}

static int read_full(int fd, char *p, long n)
{
    while (n > 0) {
        long r = sys_read(fd, p, n);
        if (r == -4) continue;
        if (r <= 0) return 0;
        p += r;
        n -= r;
    }
    return 1;
}

/* ---- the worker ---- */

/* Pending output and events go up before the message that ends a step (ready, a response). */
static void worker_flush(void)
{
    out_flush();
    tr_task_end();
    rcd_task_end();
}

static void worker_flush_events(void)
{
    worker_flush();
}

/* Spec 072 (research R2, R7): this process's teardown, when its setup registered one, run as a handler is
 * (the recovery point, --timeout); its result sent: TW_TEARDOWN, 1, or 0 and the error's text. */
static void sw_run_teardown(void)
{
    if (!sw_teardown) return;
    Variant *r = rt_serve_call_n(sw_teardown, 0, 0, sw_call);
    Variant *inner = r->tag ? 0 : (Variant *)r->pay.p;
    int ok = !r->tag && !inner->tag;
    Str *text = r->tag ? r->pay.s : inner->tag ? inner->pay.s : str_new("", 0);
    GC_ROOT(&text);
    worker_flush();
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_byte(sb, (char)ok);
    sb_bytes(sb, text->data, text->len);
    task_send(TW_TEARDOWN, sb->ptr, sb->len);
    GC_UNROOT(2);
}

/* The stop's teardown phase told this worker to end (a header of kind 2): its teardown, then its end. A
 * request pipe that just closes ends it without one (a stop without the cleanup). */
static void sw_worker_end(void) NORETURN;
static void sw_worker_end(void)
{
    sw_run_teardown();
    vo_syscall1(SYS_exit_group, 0);
    __builtin_unreachable();
}

static void worker_run(Worker *w, int *p, long listener, long parent) NORETURN;
static void worker_run(Worker *w, int *p, long listener, long parent)
{
    sys_die_with_parent(parent);
    sw_i_am_bg = w == sw_bg; /* spec 072 */
    workers_forget(); /* spec 047: the program's workers are not this process's */
    term_forget(); /* spec 082: nor is the terminal */
    sv_child_close(listener);
    for (int i = 0; i <= WORKER_MAX; i++) { /* the other workers' pipes */
        Worker *o = &sw[i];
        if (o == w || o->state == W_NONE) continue;
        int *fds[5] = {&o->req, &o->ctl, &o->out, &o->err, &o->pair};
        for (int k = 0; k < 5; k++)
            if (*fds[k] >= 0) sys_close(*fds[k]);
    }
    sys_close(w->pair); /* the parent's end; p[8] is this worker's */
    sw_pair = p[8];
    /* p: request (0 read, 1 write), control, stdout, stderr (0 read, 1 write each) */
    sys_dup_to(p[5], 1);
    sys_dup_to(p[7], 2);
    for (int k = 0; k < 8; k++)
        if (k != 0 && k != 3) sys_close(p[k]);
    int req = p[0];
    task_ctl = p[3];
    cap_child |= cap_on; /* spec 104: a test's server: its log records go up with its output */
    cap_on = 0;
    task_depth++;
    task_top_depth = task_depth; /* a handler's tasks run as in a program (R10) */
    recover_point = 0; /* a runtime error outside a handler ends the program: the parent's to do */
    task_recover_base = 0;
    tr_task_child();
    rcd_task_child();
    deadline_ms = opt_timeout ? sys_clock_ms() + opt_timeout * 1000 : 0; /* the setup's time (R5) */
    Variant *v = (Variant *)call_value(sw_setup, sw_call, 0);
    deadline_ms = 0;
    worker_flush();
    if (w == sw_bg) { /* spec 070 (research R7): no requests; the background function, once */
        int how = 1; /* 0 it returned ok, 1 an error value (its setup's too), 2 a runtime error (its code) */
        Str *text = v->pay.s;
        int setup_ok = !v->tag; /* (v is not rooted across the function's run) */
        if (setup_ok) {
            sw_state = v->pay.i;
            opt_timeout = 0; /* it runs for as long as the server: --timeout is for handlers */
            Variant *r = rt_serve_call_n(sw_back, &sw_state, 1, sw_call);
            Variant *inner = r->tag ? 0 : (Variant *)r->pay.p;
            how = r->tag ? 2 : inner->tag ? 1 : 0;
            text = r->tag ? r->pay.s : inner->tag ? inner->pay.s : str_new("", 0);
        }
        GC_ROOT(&text);
        sw_sleep_woken = 1; /* (the stop's early end was its function's, not its teardown's) */
        if (setup_ok) sw_run_teardown(); /* spec 072 (R2): its run ended: its own setup's teardown */
        worker_flush();
        SB *sb = sb_new();
        sb_byte(sb, (char)how);
        sb_bytes(sb, text->data, text->len);
        task_send(TW_BACK_END, sb->ptr, sb->len);
        vo_syscall1(SYS_exit_group, 0);
    }
    if (v->tag) {
        Str *e = v->pay.s;
        task_send(TW_SETUP_FAILED, e->data, e->len);
        vo_syscall1(SYS_exit_group, 0);
    }
    sw_state = v->pay.i;
    char has = sw_teardown != 0; /* spec 072 (R3): the server learns that the stop cleans up */
    task_send(TW_READY, &has, 1);
    for (;;) {
        long head[3]; /* number, length, kind (spec 071: 0 a request, 1 a held conversation's delivery) */
        if (!read_full(req, (char *)head, sizeof head)) vo_syscall1(SYS_exit_group, 0); /* the server stops */
        if (head[2] == 2) sw_worker_end(); /* spec 072: the stop's teardown phase: the teardown, then the end */
        Str *raw = str_new("", 0);
        if (head[1] > 0) {
            raw = alloc_obj(OBJ_STR, head[1] + 9);
            raw->len = head[1];
            if (!read_full(req, raw->data, head[1])) vo_syscall1(SYS_exit_group, 0);
        }
        GC_ROOT(&raw);
        rt_request_seed(head[0]); /* R8 */
        if (head[2] == 1) { /* spec 071 (research R4): the message function, through std.websocket's closure */
            if (rcd_mode == 1) {
                rcd_event(EVK_HELD_DELIVERY, 0, -1, raw, 0);
                rcd_task_end();
            }
            long dvals[2] = {sw_state, (long)raw};
            Variant *dr = rt_serve_call_n(sw_deliver, dvals, 2, sw_call);
            int dok = dr->tag == 0 && ((Str *)dr->pay.s)->len == 0;
            Str *why = dr->tag ? dr->pay.s : (Str *)dr->pay.s;
            GC_ROOT(&why);
            if (rcd_mode == 1) rcd_event(EVK_SERVE_RESPONSE, 0, -1, why, 0); /* (the block ends as a request's) */
            worker_flush();
            SB *dsb = sb_new();
            GC_ROOT(&dsb);
            sb_byte(dsb, (char)dok);
            sb_bytes(dsb, why->data, why->len);
            task_send(TW_RESPONSE, dsb->ptr, dsb->len);
            GC_UNROOT(3);
            continue;
        }
        if (head[2] == 3) { /* spec 073 (research R8): a room call, through std.websocket's room closure */
            if (rcd_mode == 1) {
                rcd_event(EVK_ROOM_CALL, 0, -1, raw, 0);
                rcd_task_end();
            }
            long rvals[2] = {sw_state, (long)raw};
            Variant *rr = rt_serve_call_n(sw_rooms, rvals, 2, sw_call);
            Str *out = rr->pay.s; /* the closure's answer: "1" and the next state, or "0" and the error */
            GC_ROOT(&out);
            int rok = rr->tag == 0 && out->len >= 1 && out->data[0] == '1';
            Str *body = rr->tag ? out : str_new(out->len ? out->data + 1 : "", out->len ? out->len - 1 : 0);
            GC_ROOT(&body);
            if (rcd_mode == 1) rcd_event(EVK_SERVE_RESPONSE, 0, -1, body, 0);
            worker_flush();
            SB *rsb = sb_new();
            GC_ROOT(&rsb);
            sb_byte(rsb, (char)rok);
            sb_bytes(rsb, body->data, body->len);
            task_send(TW_RESPONSE, rsb->ptr, rsb->len);
            GC_UNROOT(4);
            continue;
        }
        if (rcd_mode == 1) { /* the request's block starts (and is up before the handler runs) */
            rcd_event(EVK_SERVE_REQUEST, 0, -1, raw, 0);
            rcd_task_end();
        }
        long vals[2] = {sw_state, (long)raw};
        Variant *r = rt_serve_call_n(sw_answer, vals, 2, sw_call);
        sv_take_end(); /* spec 063: a connection the handler took and left open is closed */
        int ok = r->tag == 0;
        Str *text = ok ? r->pay.s : sw_500();
        GC_ROOT(&text);
        if (rcd_mode == 1) rcd_event(EVK_SERVE_RESPONSE, 0, -1, text, 0);
        worker_flush();
        SB *sb = sb_new();
        GC_ROOT(&sb);
        sb_byte(sb, (char)ok);
        sb_bytes(sb, text->data, text->len);
        task_send(TW_RESPONSE, sb->ptr, sb->len);
        GC_UNROOT(3);
    }
}

/* ---- the parent ---- */

/* Recording (R9): request blocks are written in arrival order; a finished block waits here until the ones
 * before it are written. ponytail: a ring of HOLD blocks; a block more than HOLD requests ahead of the
 * oldest unfinished one is written at once, out of order. */
#define HOLD 4096
static Str *sw_held[HOLD]; /* (globals are collector roots) */
static long sw_written;    /* the next request number to write */

static void sw_write_held(void)
{
    for (Str *b; (b = sw_held[sw_written % HOLD]); sw_written++) {
        rcd_take(b->data, b->len);
        sw_held[sw_written % HOLD] = 0;
    }
}

static void sw_hold(long number, SB *events)
{
    Str *b = str_new(events->ptr, events->len);
    events->len = 0;
    if (number - sw_written >= HOLD) {
        rcd_take(b->data, b->len);
        return;
    }
    sw_held[number % HOLD] = b;
    sw_write_held();
}

/* Every block still held, in order, skipping requests that never finished (a second stop signal). */
static void sw_write_all_held(void)
{
    for (long k = 0; k < HOLD; k++, sw_written++) {
        Str *b = sw_held[sw_written % HOLD];
        if (b) rcd_take(b->data, b->len);
        sw_held[sw_written % HOLD] = 0;
    }
}

/* A worker's setup block (R9): its events between `setup` and `setup_end`. */
static void sw_setup_block(Worker *w, long index, int end)
{
    if (rcd_mode != 1) return;
    rcd_event(EVK_SETUP, 0, -1, 0, index);
    rcd_take(w->events->ptr, w->events->len);
    w->events->len = 0;
    if (end) rcd_event(EVK_SETUP_END, 0, -1, 0, 0);
}

static void sw_close(int *fd)
{
    if (*fd >= 0) sys_close(*fd);
    *fd = -1;
}

static int sw_spawn(Worker *w, long listener)
{
    int p[10];
    for (int k = 0; k < 4; k++)
        if (sys_pipe(&p[2 * k]) < 0) {
            for (int j = 0; j < 2 * k; j++) sys_close(p[j]);
            return 0;
        }
    if (vo_syscall4(SYS_socketpair, AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, (long)&p[8]) < 0) { /* spec 063 */
        for (int j = 0; j < 8; j++) sys_close(p[j]);
        return 0;
    }
    w->pair = p[9];
    for (int k = 0; k < 4; k++) sys_pipe_size(p[2 * k + 1], PIPE_BYTES);
    out_flush(); /* nothing pending is inherited and written twice */
    tr_flush();
    rcd_flush();
    long parent = sys_getpid();
    long pid = sys_fork();
    if (pid == 0) {
        w->pair = p[9];
        worker_run(w, p, listener, parent);
    }
    sys_close(p[8]);
    sys_close(p[0]);
    sys_close(p[3]);
    sys_close(p[5]);
    sys_close(p[7]);
    if (pid < 0) {
        sys_close(p[1]);
        sys_close(p[2]);
        sys_close(p[4]);
        sys_close(p[6]);
        sys_close(p[9]);
        w->pair = -1;
        return 0;
    }
    w->pid = pid;
    w->req = p[1];
    w->ctl = p[2];
    w->out = p[4];
    w->err = p[6];
    w->state = W_STARTING;
    w->conn = -1;
    w->talking = w->held = 0;
    w->delivering = -1;
    w->rooming = -1;
    if (!w->msgs) w->msgs = sb_new();
    if (!w->obuf) w->obuf = sb_new();
    if (!w->ebuf) w->ebuf = sb_new();
    if (!w->events) w->events = sb_new();
    w->msgs->len = w->obuf->len = w->ebuf->len = w->events->len = 0;
    return 1;
}

/* Reads what fd has into sb; 0 at end of file (fd closed). */
static void sw_read(int *fd, SB *sb)
{
    char buf[65536];
    long n = sys_read(*fd, buf, sizeof buf);
    if (n == -4 || n == -11) return;
    if (n <= 0) {
        sw_close(fd);
        return;
    }
    sb_bytes(sb, buf, n);
}

/* Everything the worker wrote to stdout and stderr up to now (it flushed before its message), written
 * whole. */
static void sw_output(Worker *w)
{
    while (w->out >= 0 && sys_wait_fd(w->out, POLLIN, 0)) sw_read(&w->out, w->obuf);
    while (w->err >= 0 && sys_wait_fd(w->err, POLLIN, 0)) sw_read(&w->err, w->ebuf);
    if (w->obuf->len) {
        if (cap_on) cap_bytes(w->obuf->ptr, w->obuf->len);
        else out_bytes(1, w->obuf->ptr, w->obuf->len);
    }
    if (w->ebuf->len) out_bytes(2, w->ebuf->ptr, w->ebuf->len);
    if (w->obuf->len || w->ebuf->len) out_flush(); /* a server's output appears as its requests end */
    w->obuf->len = w->ebuf->len = 0;
}

/* Every worker ends: with kill, at once; otherwise its request pipe closes and it returns from its loop. */
static void sw_bg_end(void);

static void sw_stop_all(int kill)
{
    sw_bg_end();
    for (long i = 0; i < sw_n; i++) {
        Worker *w = &sw[i];
        if (w->state == W_NONE) continue;
        if (kill) sys_kill(w->pid);
        sw_close(&w->req);
    }
    for (long i = 0; i < sw_n; i++) {
        Worker *w = &sw[i];
        if (w->state == W_NONE) continue;
        int st;
        sys_wait(w->pid, &st);
        if (!kill) sw_output(w);
        sw_close(&w->ctl);
        sw_close(&w->out);
        sw_close(&w->err);
        w->state = W_NONE;
        sw_close(&w->pair);
    }
}

static unsigned long sw_old_mask;

static void sw_pipe_signals(int on)
{
    unsigned long pipe_sig = 1UL << (SIGPIPE - 1);
    if (on) {
        vo_syscall4(SYS_rt_sigprocmask, SIG_BLOCK, (long)&pipe_sig, (long)&sw_old_mask, 8);
        return;
    }
    /* a SIGPIPE from writing to a worker that ended is pending: consume it before unblocking */
    int s = (int)vo_syscall4(SYS_signalfd4, -1, (long)&pipe_sig, 8, O_NONBLOCK | O_CLOEXEC);
    char info[128];
    while (s >= 0 && sys_read(s, info, sizeof info) > 0) {}
    if (s >= 0) sys_close(s);
    vo_syscall4(SYS_rt_sigprocmask, SIG_SETMASK, (long)&sw_old_mask, 0, 8);
}

/* The end of serving: workers stopped, connections finished, signals back; result err(failure) or ok(). */
static Variant *sw_finish(long listener, int kill, Str *failure)
{
    GC_ROOT(&failure);
    sw_stop_all(kill);
    if (rcd_mode == 1) sw_write_all_held();
    sv_end(listener);
    sw_pipe_signals(0);
    GC_UNROOT(1);
    return failure ? make_result(1, (long)failure) : make_result(0, 0);
}

/* A publish from w (its message at p): to the streams, and the count back on its pair. */
static void sw_published(Worker *w, char *p, long len)
{
    long alen, n = 0;
    mem_copy((char *)&alen, p, 8);
    if (!sw_stopping && alen >= 0 && alen <= len - 8) {
        Str *topic = str_new(p + 8, alen);
        GC_ROOT(&topic);
        n = held_publish(topic, str_new(p + 8 + alen, len - 8 - alen));
        GC_UNROOT(1);
    }
    char ans[9] = {7};
    mem_copy(ans + 1, (char *)&n, 8);
    vo_syscall6(SYS_sendto, w->pair, (long)ans, 9, 0x4000 | 0x40, 0, 0);
}

/* ---- spec 070 (research R7): the background process ---- */

static void sw_bg_close(void)
{
    Worker *w = sw_bg;
    sw_close(&w->req);
    sw_close(&w->ctl);
    sw_close(&w->out);
    sw_close(&w->err);
    sw_close(&w->pair);
    w->state = W_NONE;
}

/* The server stops, or its end is being handled: the process is ended without being waited for. */
static void sw_bg_end(void)
{
    Worker *w = sw_bg;
    sw_bg_again = 0;
    if (w->state == W_NONE) return;
    int st;
    sys_kill(w->pid);
    sys_wait(w->pid, &st);
    sw_bg_close();
}

static void sw_bg_start(long listener)
{
    sw_bg_again = 0;
    sw_bg_started = sys_clock_ms();
    if (sw_spawn(sw_bg, listener)) sw_bg->state = W_BACK;
    else sw_bg_again = sw_bg_started + 1000; /* no process now: tried again */
}

/* What it wrote, written through (it has no response to wait for). */
static void sw_bg_output(void)
{
    Worker *w = sw_bg;
    if (rcd_mode == 1) { /* research R10: a replay writes these bytes instead of running the function */
        SB *bufs[2] = {w->obuf, w->ebuf};
        for (int k = 0; k < 2; k++) {
            if (!bufs[k]->len) continue;
            Str *name = str_from_cstr(k ? "2" : "1");
            GC_ROOT(&name);
            rcd_event(EVK_BACKGROUND_OUTPUT, name, EVR_OK, str_new(bufs[k]->ptr, bufs[k]->len), 0);
            GC_UNROOT(1);
        }
    }
    sw_output(w);
}

/* Its messages and its end. When it ended (how: 0 returned ok, 1 an error value, 2 a runtime error, 3 its
 * process ended), one log record, and it is started again after a pause that grows from 1 s to 30 s (and
 * is 1 s again after a run of a minute). */
static void sw_bg_round(long listener, int stopping)
{
    Worker *w = sw_bg;
    if (w->state == W_NONE) {
        if (sw_bg_again && !stopping && sys_clock_ms() >= sw_bg_again) sw_bg_start(listener);
        return;
    }
    SB *m = w->msgs;
    long at = 0;
    int how = -1;
    Str *text = 0;
    GC_ROOT(&text);
    while (how < 0 && m->len - at >= 9) {
        int kind = (unsigned char)m->ptr[at];
        long len;
        mem_copy((char *)&len, m->ptr + at + 1, 8);
        if (m->len - at - 9 < len) break;
        char *p = m->ptr + at + 9;
        at += 9 + len;
        if (kind == TM_TRACE) {
            tr_take(p, len, 0);
        } else if (kind == TW_PUBLISH) {
            sw_published(w, p, len);
        } else if (kind == TW_HELD_OP) { /* spec 071: it may act on held conversations */
            sw_held_answer(w, p, len);
        } else if (kind == TW_HOLD || kind == TW_TAKE || kind == TW_HOLD_WS) { /* it has no request */
            char no = 4;
            vo_syscall6(SYS_sendto, w->pair, (long)&no, 1, 0x4000 | 0x40, 0, 0);
        } else if (kind == TW_TEARDOWN) { /* spec 072: its own setup's teardown */
            sw_torn(w, 0, p, len);
        } else if (kind == TW_BACK_END && len >= 1) {
            how = p[0];
            text = str_new(p + 1, len - 1);
        } else if (kind == TM_EXIT) { /* it called exit: its own end, not the server's */
            how = 1;
            text = str_from_cstr("the background function ended the process");
        }
    }
    mem_copy(m->ptr, m->ptr + at, m->len - at);
    m->len -= at;
    while (w->out >= 0 && sys_wait_fd(w->out, POLLIN, 0)) sw_read(&w->out, w->obuf);
    while (w->err >= 0 && sys_wait_fd(w->err, POLLIN, 0)) sw_read(&w->err, w->ebuf);
    if (w->obuf->len || w->ebuf->len) sw_bg_output();
    if (how < 0 && w->ctl < 0) {
        how = 3;
        text = str_from_cstr("the background process ended");
    }
    if (how >= 0) {
        if (!text) text = str_new("", 0);
        long now = sys_clock_ms(), ran = now - sw_bg_started;
        sw_bg_end();
        if (ran >= 60000) sw_bg_pause = 1;
        long pause = sw_bg_pause;
        sw_bg_pause = pause * 2 > 30 ? 30 : pause * 2;
        if (!stopping) sw_bg_again = now + pause * 1000;
        int quiet = 0;
        sw_bg_failed = how != 0; /* spec 072 */
        if (stopping && sw_counts.cleanup) { /* spec 072 (R7): its end at the stop is the stop record's */
            sw_counts.background = how ? "failed" : "returned";
            quiet = !how;
        }
        SB *sb = sb_new();
        GC_ROOT(&sb);
        sb_cstr(sb, "\"error\":");
        json_str_into(sb, text);
        sb_cstr(sb, ",\"ran_s\":");
        sb_str(sb, int_to_str(ran / 1000));
        sb_cstr(sb, ",\"again_s\":");
        sb_str(sb, int_to_str(pause));
        Str *fields = sb_finish(sb);
        GC_ROOT(&fields);
        if (!quiet) rt_log_write(how ? 2 : 1, str_from_cstr("\"background_ended\""), fields);
        out_flush();
        GC_UNROOT(2);
    }
    GC_UNROOT(1);
}

/* __serve_background(f): the next server of this program runs f beside its workers. */
void rt_serve_background(void *f)
{
    sw_back_next = f;
}

/* Spec 072: __serve_teardown(f): this process's teardown (a worker's or the background process's), run
 * when it ends in order; elsewhere nothing. */
void rt_serve_teardown(void *f)
{
    if (sw_in_worker() || rcd_mode == 2) sw_teardown = f; /* (a replay runs it at its end, research R9) */
}

/* Spec 072: net.c read the stop byte off this worker's pair (a taken connection's wait). */
void sw_stop_consumed(void)
{
    sw_stop_seen = 1;
}

/* In a worker or the background process: whether the stop byte came (read before, or waiting on the pair). */
static int sw_stop_noticed(void)
{
    if (!sw_stop_seen && sw_pair >= 0) {
        char b = 0;
        long n = vo_syscall6(SYS_recvfrom, sw_pair, (long)&b, 1, 0x40 | 0x2 /* MSG_DONTWAIT | MSG_PEEK */, 0, 0);
        if (n == 1 && b == 9) sw_stop_seen = 1;
    }
    return sw_stop_seen;
}

/* Spec 072: __serve_stopping(op): 0 whether the server this code runs in is stopping; 1 and 2 set what a
 * test is answered (research R6, R8). */
int rt_serve_stopping(long op)
{
    if (op == 1 || op == 2) {
        held_stopping_scripted = op == 1;
        return 0;
    }
    Str *name = str_from_cstr("stopping");
    GC_ROOT(&name);
    int yes;
    if (rcd_mode == 2 && !held_in_test) { /* research R9: an input, replayed */
        yes = str_eq_cstr(rp_take(EVK_SERVE_STOPPING, name)->value.s, "true");
    } else {
        yes = sw_in_worker()  ? sw_stop_noticed()
              : sv_drain_began ? 1
              : held_in_test   ? held_stopping_scripted
                               : stop_ask(); /* spec 120: a program outside a server */
        if (rcd_mode == 1 && !held_in_test && !sw_i_am_bg) /* (the background function is not replayed) */
            rcd_event(EVK_SERVE_STOPPING, name, EVR_OK, str_from_cstr(yes ? "true" : "false"), 0);
    }
    GC_UNROOT(1);
    return yes;
}

/* Spec 072 (R6): what a sleep also waits on: in the background process of a server given a teardown, its
 * pair; -2 when the stop byte came, for one sleep (the one it ends, or the next one): it ends at once, and
 * later sleeps wait as asked (a function that ignores the stop does not spin until it is ended); else -1. */
int sw_sleep_pair(void)
{
    if (!sw_i_am_bg || !sw_teardown || rcd_mode == 2 || sw_sleep_woken) return -1;
    if (!sw_stop_noticed()) return sw_pair;
    sw_sleep_woken = 1;
    return -2;
}

/* Spec 073: __serve_rooms(f, bytes, rooms): the next server hands room calls to f, with these limits. */
void rt_serve_rooms(void *f, long bytes, long rooms)
{
    sw_rooms_next = f;
    rm_set_limits(bytes, rooms);
}

/* __serve_held(f): the next server of this program hands held conversations' messages to f (spec 071). */
void rt_serve_held(void *f)
{
    sw_deliver_next = f;
}

/* Spec 071 (research R5): an operation on held conversations from a worker or the background process,
 * done here and answered on its socket pair (the status byte and the count). */
static void sw_held_answer(Worker *w, char *p, long len)
{
    long op, alen, n = 0;
    mem_copy((char *)&op, p, 8);
    mem_copy((char *)&alen, p + 8, 8);
    char what = 3; /* the server stops */
    if (!sw_stopping && alen >= 0 && alen <= len - 16) {
        Str *a = str_new(p + 16, alen);
        GC_ROOT(&a);
        Str *b = str_new(p + 16 + alen, len - 16 - alen);
        GC_ROOT(&b);
        what = (char)hw_op(op, a, b, &n);
        GC_UNROOT(2);
    }
    char ans[9] = {what};
    mem_copy(ans + 1, (char *)&n, 8);
    vo_syscall6(SYS_sendto, w->pair, (long)ans, 9, 0x4000 | 0x40, 0, 0);
}

/* The worker's complete messages. Returns 0, or what ended the server: 1 a setup failed (*failure),
 * 2 the program ended (*status). */
static int sw_messages(Worker *w, long index, Str **failure, long *status)
{
    SB *m = w->msgs;
    long at = 0;
    int stop = 0;
    while (m->len - at >= 9) {
        int kind = (unsigned char)m->ptr[at];
        long len;
        mem_copy((char *)&len, m->ptr + at + 1, 8);
        if (m->len - at - 9 < len) break;
        char *p = m->ptr + at + 9;
        at += 9 + len;
        switch (kind) {
        case TM_TRACE: tr_take(p, len, 0); break;
        case TM_RECORD: sb_bytes(w->events, p, len); break;
        case TM_COUNTS: break;
        case TM_EXIT: /* the recording gets what is finished, then this worker's events */
            if (w->state == W_TEARING) { /* spec 072: exit in a teardown ends that worker, not the program */
                sw_output(w);
                char failed[] = "\0the teardown ended the process";
                sw_torn(w, index + 1, failed, sizeof failed - 1);
                break;
            }
            mem_copy((char *)status, p, 8);
            sw_output(w);
            if (rcd_mode == 1) {
                if (w->state == W_STARTING) rcd_event(EVK_SETUP, 0, -1, 0, index);
                sw_write_all_held();
                rcd_take(w->events->ptr, w->events->len);
            }
            stop = 2;
            break;
        case TW_READY:
            sw_output(w);
            sw_setup_block(w, index, 1);
            w->state = W_READY;
            if (len >= 1 && p[0]) sw_cleanup = 1; /* spec 072 (R3) */
            break;
        case TW_TEARDOWN: /* spec 072 */
            sw_output(w);
            sw_torn(w, index + 1, p, len);
            break;
        case TW_SETUP_FAILED:
            sw_output(w);
            sw_setup_block(w, index, 1);
            *failure = str_new(p, len);
            stop = 1;
            break;
        case TW_TAKE: { /* spec 063: the handler asks for its connection (research R1, R3) */
            long ask[2];
            mem_copy((char *)ask, p, 16);
            long talking = 0;
            for (long i = 0; i < sw_n; i++) talking += sw[i].talking;
            long bound = ask[1] > 0 ? ask[1] : sw_n / 2;
            if (bound > sw_n - 1) bound = sw_n - 1; /* never the last free worker */
            char *why = 0;
            long fd = -1;
            if (w->state == W_BUSY && !w->talking && talking < bound) fd = sv_give(w->conn, &why);
            if (fd >= 0) {
                sw_send_fd(w->pair, 1, fd);
                sys_close((int)fd);
                w->conn = -1;
                w->talking = 1;
                sw_gauge();
            } else {
                sw_send_fd(w->pair, why && why[0] == 'b' ? 3 : why ? 4 : 2, -1);
            }
            break;
        }
        case TW_HOLD: { /* spec 070: the request's connection becomes a held stream */
            long alen;
            mem_copy((char *)&alen, p, 8);
            char *why = "no connection";
            int ok = 0;
            if (w->state == W_BUSY && !w->talking && !w->held && !sw_stopping && alen >= 0 && alen <= len - 8) {
                Str *spec = str_new(p + 8, alen);
                GC_ROOT(&spec);
                Str *first = str_new(p + 8 + alen, len - 8 - alen);
                GC_ROOT(&first);
                long fd = sv_give(w->conn, &why);
                if (fd >= 0) {
                    ok = sv_hold_fd(fd, spec, first, &why);
                    if (!ok) sv_take_back(w->conn, fd);
                    else w->held = 1, w->conn = -1; /* the response is not sent */
                }
                GC_UNROOT(2);
            } else if (sw_stopping) {
                why = "busy";
            }
            char ans = ok ? 1 : why[0] == 'b' && why[1] == 'u' ? 2 : why[0] == 'b' ? 3 : 4;
            vo_syscall6(SYS_sendto, w->pair, (long)&ans, 1, 0x4000 | 0x40, 0, 0);
            break;
        }
        case TW_HOLD_WS: { /* spec 071 (research R2): the request's connection becomes a held conversation */
            long alen, id = 0;
            mem_copy((char *)&alen, p, 8);
            char *why = "no connection";
            int ok = 0;
            if (w->state == W_BUSY && !w->talking && !w->held && w->delivering < 0 && !sw_stopping && sw_deliver && alen >= 0 && alen <= len - 8) {
                Str *spec = str_new(p + 8, alen);
                GC_ROOT(&spec);
                Str *first = str_new(p + 8 + alen, len - 8 - alen);
                GC_ROOT(&first);
                long fd = sv_give(w->conn, &why);
                if (fd >= 0) {
                    ok = hw_hold(fd, spec, first, &id, &why);
                    if (!ok) sv_take_back(w->conn, fd);
                    else w->held = 1, w->conn = -1; /* the response is not sent */
                }
                GC_UNROOT(2);
            } else if (sw_stopping) {
                why = "busy";
            }
            char ans[9] = {ok ? 1 : why[0] == 'b' && why[1] == 'u' ? 2 : why[0] == 'b' ? 3 : 4};
            mem_copy(ans + 1, (char *)&id, 8);
            vo_syscall6(SYS_sendto, w->pair, (long)ans, ok ? 9 : 1, 0x4000 | 0x40, 0, 0);
            break;
        }
        case TW_HELD_OP: /* spec 071 (research R5) */
            sw_held_answer(w, p, len);
            if (sw_stopping && w->talking) { /* the stop byte it may have read past, as TW_PUBLISH */
                char again = 9;
                vo_syscall6(SYS_sendto, w->pair, (long)&again, 1, 0x4000 | 0x40, 0, 0);
            }
            break;
        case TW_PUBLISH: { /* spec 070: an event for every stream on the topic */
            sw_published(w, p, len);
            if (sw_stopping && w->talking) { /* the stop byte it may have read past */
                char again = 9;
                vo_syscall6(SYS_sendto, w->pair, (long)&again, 1, 0x4000 | 0x40, 0, 0);
            }
            break;
        }
        case TW_RESPONSE: {
            sw_answered += w->delivering < 0 && w->rooming < 0; /* (requests: a delivery or a room call is not one, spec 072) */
            if (w->talking) {
                w->talking = 0;
                sw_gauge();
            }
            sw_output(w);
            Str *text = str_new(p + 1, len - 1);
            GC_ROOT(&text);
            if (rcd_mode == 1) sw_hold(w->number, w->events);
            if (w->rooming >= 0) { /* spec 073: a room call's answer: the next state, or the failure's text */
                long room = w->rooming;
                w->rooming = -1;
                if (rm_answered(room, w->room_gen, p[0] != 0, text) && sw_stopping) sw_counts.rooms++;
            } else if (w->delivering >= 0) { /* spec 071: a delivery's answer: ok, or the failure's text */
                if (sw_stopping && w->deliver_end) sw_counts.ends++; /* spec 072 */
                long id = w->delivering;
                w->delivering = -1;
                hw_delivered(id, w->deliver_end, p[0] != 0, text);
            } else if (!w->held) sv_reply_to(w->conn, text);
            w->held = 0;
            GC_UNROOT(1);
            w->conn = -1;
            w->state = W_READY;
            break;
        }
        default: break;
        }
        if (stop) break;
    }
    mem_copy(m->ptr, m->ptr + at, m->len - at);
    m->len -= at;
    return stop;
}

/* Replay (R9): in this process, one request at a time: the setup on the first `setup` block, each request
 * on its own block (the other setup blocks skipped), responses compared as serve's are. */
static Variant *sw_replay(void)
{
    rp_background(); /* spec 070 */
    rp_take(EVK_SETUP, 0);
    Variant *v = (Variant *)call_value(sw_setup, sw_call, 0);
    GC_ROOT(&v);
    rp_take(EVK_SETUP_END, 0);
    rp_background();
    if (!v->tag) {
        for (long number = 0; rp_skip_setups(); number++) {
            if (rp_next_kind() == EVK_TEARDOWN) break; /* spec 072: the stop's teardowns come last */
            if (rp_next_kind() == EVK_ROOM_CALL) { /* spec 073 (R12): a room call, its state in its text */
                Str *raw = rp_take(EVK_ROOM_CALL, 0)->value.s;
                GC_ROOT(&raw);
                if (!rp_block_ended()) {
                    rt_request_seed(number);
                    long rvals[2] = {v->pay.i, (long)raw};
                    rt_serve_call_n(sw_rooms, rvals, 2, sw_call);
                    rp_take(EVK_SERVE_RESPONSE, 0);
                }
                GC_UNROOT(1);
                continue;
            }
            if (rp_next_kind() == EVK_HELD_DELIVERY) { /* spec 071: a held conversation's message, in its turn */
                Str *raw = rp_take(EVK_HELD_DELIVERY, 0)->value.s;
                GC_ROOT(&raw);
                if (!rp_block_ended()) {
                    rt_request_seed(number);
                    long dvals[2] = {v->pay.i, (long)raw};
                    rt_serve_call_n(sw_deliver, dvals, 2, sw_call);
                    rp_take(EVK_SERVE_RESPONSE, 0);
                }
                GC_UNROOT(1);
                continue;
            }
            Variant *req = io_serve_next(0);
            if (rp_block_ended()) continue;
            rt_request_seed(number);
            long vals[2] = {v->pay.i, (long)req->pay.s};
            Variant *r = rt_serve_call_n(sw_answer, vals, 2, sw_call);
            io_serve_reply(r->tag ? sw_500() : r->pay.s);
        }
        if (rp_next_kind() == EVK_TEARDOWN) { /* spec 072 (R9): its teardown, on the first block; the others skipped */
            rp_take(EVK_TEARDOWN, 0);
            if (sw_teardown) rt_serve_call_n(sw_teardown, 0, 0, sw_call);
            rp_take(EVK_TEARDOWN_END, str_from_cstr("teardown"));
            rp_skip_teardowns();
        }
        serve_deadline(1);
        v = make_result(0, 0);
    }
    GC_UNROOT(1);
    return v;
}

/* A worker is ended at once (spec 072: at the stop's limits). */
static void sw_kill(Worker *w)
{
    int st;
    sys_kill(w->pid);
    sys_wait(w->pid, &st);
    sw_output(w);
    sw_close(&w->req);
    sw_close(&w->ctl);
    sw_close(&w->out);
    sw_close(&w->err);
    w->state = W_NONE;
    sw_close(&w->pair);
}

/* The drain's limit (spec 055): workers busy with a request (which 1), a delivery (2) or either (0) are
 * ended. A request is answered 503 (and recorded so); a delivery's conversation closes with 1011 (0), or is
 * left to hw_cut_ends (2, spec 072). How many. */
static long sw_cut_busy(int which)
{
    long n = 0;
    for (long i = 0; i < sw_n; i++) {
        Worker *w = &sw[i];
        int deliv = w->delivering >= 0 || w->rooming >= 0; /* (a room call counts as a delivery, spec 073) */
        if (w->state != W_BUSY || (which == 1 && deliv) || (which == 2 && !deliv)) continue;
        int st;
        sys_kill(w->pid);
        sys_wait(w->pid, &st);
        sw_output(w);
        char *line = "{\"v\":1,\"kind\":\"worker_ended\"}\n{\"v\":1,\"kind\":\"response\",\"value\":\"HTTP/1.1 503 Service Unavailable\\r\\n"
                     "Content-Length: 0\\r\\nConnection: close\\r\\n\\r\\n\"}\n";
        sb_cstr(w->events, line);
        if (rcd_mode == 1) sw_hold(w->number, w->events);
        if (w->rooming >= 0) { /* spec 073: a failed call (or, at the stop's window, left to rm_end_all) */
            if (!which) rm_lost(w->rooming, w->room_gen, "the drain's limit ended the worker");
            w->rooming = -1;
            n--; /* (not a request cut off) */
        } else if (w->delivering >= 0) { /* spec 071 (FR-020): its conversation closes with 1011 */
            if (!which) hw_delivered(w->delivering, w->deliver_end, 0, str_from_cstr("the drain's limit ended the worker"));
            w->delivering = -1;
        } else if (!w->held) sv_reply_to(w->conn, str_from_cstr("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"));
        sw_close(&w->req);
        sw_close(&w->ctl);
        sw_close(&w->out);
        sw_close(&w->err);
        w->state = W_NONE;
        sw_close(&w->pair);
        n++;
    }
    return n;
}

/* result[void]: serves on the listener the program opened last (__serve_listen) with `workers`
 * processes (R1-R6). */
Variant *rt_serve_workers(long workers, void *setup, void *answer, Node *call)
{
    long listener = sv_listener;
    if (opt_workers) workers = opt_workers;
    if (workers < 1 || workers > WORKER_MAX) {
        if (rcd_mode != 2) sv_end(listener);
        return make_result(1, (long)msg("workers must be 1 to 64, got $1", int_to_str(workers), 0, 0));
    }
    sw_setup = setup;
    sw_answer = answer;
    sw_call = call;
    sw_back = sw_back_next;
    sw_back_next = 0;
    sw_deliver = sw_deliver_next;
    sw_deliver_next = 0;
    sw_rooms = sw_rooms_next; /* spec 073 */
    sw_rooms_next = 0;
    rm_server_start(sw_rooms != 0);
    sw_bg->state = W_NONE;
    sw_bg->req = sw_bg->ctl = sw_bg->out = sw_bg->err = sw_bg->pair = -1;
    sw_bg_again = 0;
    sw_bg_pause = 1;
    rt_seed_mark();
    if (rcd_mode == 2) return sw_replay();
    listener = tls_front_listener(listener, workers); /* spec 083: TLS terminators, before any worker forks */
    rt_metrics_share(call); /* spec 055: workers forked from here on share one metrics registry */
    sw_n = workers;
    sw_written = 0;
    sw_stopping = 0;
    sw_cleanup = 0; /* spec 072 */
    sw_counts = (StopCounts){0};
    sw_teardown_blocks = sw_bg_failed = 0;
    sw_pipe_signals(1);
    for (long i = 0; i < sw_n; i++)
        if (!sw_spawn(&sw[i], listener)) {
            sw_n = i;
            return sw_finish(listener, 1, str_from_cstr("cannot start a worker (the system refused a process)"));
        }
    if (sw_back) sw_bg_start(listener);
    int starting = 1; /* until every first worker is ready */
    int stopping = 0, hard = 0, signalled = 0; /* hard: a second signal */
    long drain_end = 0, answered_before = 0, cut = 0; /* spec 055 */
    long ends_end = 0, stop_end = 0, cleanup_t0 = 0; /* spec 072: the end calls' and the stop's limits */
    int cleaning = 0, phase = 0; /* spec 072: the stop cleans up; 0 requests, 1 end calls, 2 teardowns */
    long number = 0; /* the next request's arrival number */
    Str *failure = 0;
    GC_ROOT(&failure);
    SvPoll ex[SV_EXTRA_MAX];
    SB **into[SV_EXTRA_MAX];
    int *fds[SV_EXTRA_MAX];
    for (;;) {
        if (starting) {
            starting = 0;
            for (long i = 0; i < sw_n; i++) starting |= sw[i].state == W_STARTING;
        }
        long busy = 0;
        if (sw_rooms) rm_tick_due(sys_clock_ms()); /* spec 073 (R6) */
        for (long i = 0; i < sw_n; i++) {
            Worker *w = &sw[i];
            if (w->state == W_READY && !starting) {
                long hstamp = 0, row = hw_ready_count() ? hw_ready_oldest(&hstamp) : -1;
                long mstamp = 0, room = rm_ready_oldest(&mstamp); /* spec 073 */
                long rstamp = row >= 0 || room >= 0 ? sv_oldest_seq() : 0;
                if (room >= 0 && (!rstamp || mstamp < rstamp) && (row < 0 || mstamp < hstamp)) { /* spec 073 (R5): a room's event waited longest */
                    long gen = 0;
                    Str *d = rm_take(room, &gen);
                    GC_ROOT(&d);
                    long head[3] = {number, d->len, 3};
                    w->rooming = room;
                    w->room_gen = gen;
                    w->number = number++;
                    w->conn = -1;
                    w->state = W_BUSY;
                    write_all(w->req, (char *)head, sizeof head);
                    write_all(w->req, d->data, d->len);
                    GC_UNROOT(1);
                    busy++;
                    continue;
                }
                if (row >= 0 && (!rstamp || hstamp < rstamp)) { /* spec 071 (R4): a held conversation's message waited longer */
                    int end = 0;
                    w->delivering = hw_id(row);
                    Str *d = hw_take(row, &end);
                    GC_ROOT(&d);
                    long head[3] = {number, d->len, 1};
                    w->deliver_end = end;
                    w->number = number++;
                    w->conn = -1;
                    w->state = W_BUSY;
                    write_all(w->req, (char *)head, sizeof head);
                    write_all(w->req, d->data, d->len);
                    GC_UNROOT(1);
                    busy++;
                    continue;
                }
                Str *req;
                long c = sv_take_ready(&req);
                if (c >= 0) {
                    GC_ROOT(&req);
                    long head[3] = {number, req->len, 0};
                    w->number = number++;
                    w->conn = c;
                    w->state = W_BUSY;
                    write_all(w->req, (char *)head, sizeof head);
                    write_all(w->req, req->data, req->len);
                    GC_UNROOT(1);
                }
            }
            busy += w->state == W_BUSY;
        }
        if (signalled && !drain_end) { /* spec 055: the drain is bounded by --drain seconds; spec 072 (R4): with a
                                            teardown, its last third (at most 10 s) is kept for the cleanup */
            long now = sys_clock_ms(), d = opt_drain * 1000;
            cleaning = sw_counts.cleanup;
            /* ponytail: fixed fractions of --drain (end calls get at most the first half of the share); limits per
             * step if operators need them */
            long share = cleaning ? (d / 3 < 10000 ? d / 3 : 10000) : 0;
            drain_end = now + d - share;
            ends_end = now + d - share / 2;
            stop_end = now + d;
            sv_wake_at = drain_end;
            answered_before = sw_answered;
        }
        if (!cleaning) {
            if (drain_end && sys_clock_ms() >= drain_end && (busy || sv_pending())) { /* the limit: cut off */
                cut += sw_cut_busy(0);
                cut += sv_refuse_ready();
                break;
            }
            if (stopping && !busy && !sv_pending()) break;
        } else { /* spec 072 (R4): requests and end calls, then end calls only, then the teardowns */
            long now = sys_clock_ms(), req_busy = 0, ends_busy = 0;
            for (long i = 0; i < sw_n; i++) {
                if (sw[i].state != W_BUSY) continue;
                if (sw[i].delivering >= 0 || sw[i].rooming >= 0) ends_busy++;
                else req_busy++;
            }
            if (phase == 0 && (now >= drain_end || (!req_busy && !sv_pending()))) {
                if (req_busy || sv_pending()) {
                    cut += sw_cut_busy(1);
                    cut += sv_refuse_ready();
                }
                phase = 1;
                cleanup_t0 = now;
            }
            if (phase == 1 && (now >= ends_end || (!ends_busy && !hw_ready_count() && !rm_outstanding()))) {
                if (ends_busy || hw_ready_count() || rm_outstanding()) {
                    sw_cut_busy(2);
                    sw_counts.ends_cut += hw_cut_ends();
                    sw_counts.rooms_cut += rm_end_all(1); /* spec 073: rooms whose closing call was not made */
                }
                phase = 2;
                for (long i = 0; i < sw_n; i++) {
                    Worker *w = &sw[i];
                    if (w->state == W_READY) { /* it is told: it runs its teardown and ends */
                        long head[3] = {0, 0, 2};
                        write_all(w->req, (char *)head, sizeof head);
                        sw_close(&w->req);
                        w->state = W_TEARING;
                        w->torn = 0;
                    } else if (w->state == W_STARTING) { /* its setup has not finished: no teardown */
                        sw_kill(w);
                    }
                }
            }
            if (phase == 2) {
                long tearing = 0;
                for (long i = 0; i < sw_n; i++) tearing += sw[i].state == W_TEARING;
                if (now >= stop_end) { /* the limit: what still runs is ended */
                    for (long i = 0; i < sw_n; i++)
                        if (sw[i].state == W_TEARING) {
                            sw_kill(&sw[i]);
                            sw_counts.torn_cut++;
                        }
                    if (sw_bg->state != W_NONE) { /* (its teardown, which a cleanup implies, does not run either) */
                        sw_bg_end();
                        sw_counts.background = "ended";
                        sw_counts.torn_cut++;
                    }
                    tearing = 0;
                }
                if (!tearing && sw_bg->state == W_NONE) break;
            }
            sv_wake_at = phase == 0 ? drain_end : phase == 1 ? ends_end : stop_end;
        }
        long n = 0;
        for (long i = 0; i < sw_n; i++) {
            Worker *w = &sw[i];
            int *f[3] = {&w->ctl, &w->out, &w->err};
            SB **b[3] = {&w->msgs, &w->obuf, &w->ebuf};
            for (int k = 0; k < 3; k++)
                if (*f[k] >= 0) {
                    ex[n].fd = *f[k];
                    ex[n].events = POLLIN;
                    into[n] = b[k];
                    fds[n++] = f[k];
                }
        }
        for (int k = 0; k < 3 && sw_bg->state != W_NONE; k++) { /* spec 070: the background process's descriptors */
            int *f[3] = {&sw_bg->ctl, &sw_bg->out, &sw_bg->err};
            SB **b[3] = {&sw_bg->msgs, &sw_bg->obuf, &sw_bg->ebuf};
            if (*f[k] < 0) continue;
            ex[n].fd = *f[k];
            ex[n].events = POLLIN;
            into[n] = b[k];
            fds[n++] = f[k];
        }
        if (sw_bg_again && !drain_end) sv_wake_at = sw_bg_again; /* (sv_round returns by then) */
        long tick_at = sw_rooms ? rm_next_deadline() : 0; /* spec 073: the next tick ends the wait */
        if (tick_at && (!sv_wake_at || tick_at < sv_wake_at)) sv_wake_at = tick_at;
        if (sv_round(listener, !stopping, ex, n)) {
            if (stopping) { /* a second signal: stop at once */
                hard = 1;
                for (long i = 0; i < sw_n; i++) cut += sw[i].state == W_BUSY;
                break;
            }
            stopping = signalled = 1;
            sw_stopping = 1;
            sv_drop_partial();
            sw_counts = (StopCounts){0}; /* spec 072 */
            sw_counts.cleanup = sw_cleanup;
            sw_counts.has_ends = sw_deliver != 0;
            sw_counts.background = !sw_cleanup || !sw_back ? 0 : sw_bg->state == W_NONE && sw_bg_failed ? "failed" : "returned";
            sw_counts.has_rooms = sw_cleanup && sw_rooms != 0;
            if (sw_cleanup) rm_stop_closing(); /* spec 073 (R9): each room's closing call; its members get none */
            else rm_end_all(0);               /* (without a teardown rooms end with no call) */
            sw_wake_talking(); /* spec 063; spec 072: every worker */
            held_close_all("stopping", sw_cleanup); /* spec 070: held streams are not drained; spec 072: conversations get their end */
            if (!sw_cleanup) sw_bg_end(); /* nor is the background process waited for, without a teardown */
            else if (sw_bg->state != W_NONE) { /* spec 072 (R6): it is told */
                char stop9 = 9;
                vo_syscall6(SYS_sendto, sw_bg->pair, (long)&stop9, 1, 0x4000 | 0x40, 0, 0);
            }
            sv_wake_at = 0;
        }
        for (long k = 0; k < n; k++)
            if (ex[k].revents) sw_read(fds[k], *into[k]);
        if (!drain_end) sv_wake_at = 0;
        if (sw_back) sw_bg_round(listener, stopping);
        for (long i = 0; i < sw_n; i++) {
            Worker *w = &sw[i];
            if (w->state == W_NONE) continue;
            long status = 0;
            int stop = sw_messages(w, i, &failure, &status);
            if (stop == 2) { /* the program ends (exit, or a runtime error outside a handler) */
                sw_stop_all(1);
                sv_end(listener);
                sw_pipe_signals(0);
                out_flush();
                vo_exit((int)status);
            }
            if (stop == 1) { /* a setup failed: the worker ends */
                int st;
                sys_wait(w->pid, &st);
                sw_close(&w->req);
                sw_close(&w->ctl);
                sw_close(&w->out);
                sw_close(&w->err);
                w->state = W_NONE;
                sw_close(&w->pair);
                if (starting) {
                    Variant *r = sw_finish(listener, 1, failure);
                    GC_UNROOT(1);
                    return r;
                }
                if (!stopping) sv_drop_partial();
                stopping = 1;
                continue;
            }
            if (w->ctl < 0 && w->state == W_TEARING) { /* spec 072: it ran its teardown and ended */
                int st;
                sys_wait(w->pid, &st);
                sw_output(w);
                if (!w->torn) {
                    char failed[] = "\0the worker ended in its teardown";
                    sw_torn(w, i + 1, failed, sizeof failed - 1);
                }
                sw_close(&w->req);
                sw_close(&w->out);
                sw_close(&w->err);
                w->state = W_NONE;
                sw_close(&w->pair);
                continue;
            }
            if (w->ctl < 0) { /* it ended without a word: its request answered 500, a new worker */
                int st;
                sys_kill(w->pid);
                sys_wait(w->pid, &st);
                sw_output(w);
                if (w->state == W_BUSY) { /* its block: the request (sent first), what else came, the marker, 500 */
                    char *line = "{\"v\":1,\"kind\":\"worker_ended\"}\n{\"v\":1,\"kind\":\"response\",\"value\":\"HTTP/1.1 500 Internal Server Error\\r\\n"
                                 "Content-Length: 0\\r\\nConnection: close\\r\\n\\r\\n\"}\n";
                    sb_cstr(w->events, line);
                    if (rcd_mode == 1) sw_hold(w->number, w->events);
                    if (w->rooming >= 0) { /* spec 073: its room's call failed; the room goes on */
                        if (rm_lost(w->rooming, w->room_gen, "the worker ended") && sw_stopping) sw_counts.rooms++;
                        w->rooming = -1;
                    } else if (w->delivering >= 0) { /* spec 071 (FR-020): its conversation closes with 1011 */
                        hw_delivered(w->delivering, w->deliver_end, 0, str_from_cstr("the worker ended"));
                        w->delivering = -1;
                    } else if (!w->held) sv_reply_to(w->conn, sw_500());
                }
                sw_close(&w->req);
                sw_close(&w->out);
                sw_close(&w->err);
                w->state = W_NONE;
                sw_close(&w->pair);
                sv_note(msg("worker $1 ended unexpectedly; it was replaced", int_to_str(i + 1), 0, 0));
                if (w->talking) { /* spec 063: its conversation ended with it */
                    w->talking = 0;
                    sw_gauge();
                }
                if (!sw_spawn(w, listener) && !stopping) {
                    if (!failure) failure = str_from_cstr("cannot start a worker (the system refused a process)");
                    stopping = 1;
                    sv_drop_partial();
                }
            }
        }
    }
    Variant *r = sw_finish(listener, hard || (cut && !cleaning), failure);
    GC_ROOT(&r); /* the `stopped` record allocates: the result was collected under it */
    if (cleaning) sw_counts.cleanup_ms = phase ? sys_clock_ms() - cleanup_t0 : 0;
    if (signalled) sv_stopped(sw_answered - answered_before, cut, cleaning ? &sw_counts : 0);
    sv_wake_at = 0;
    GC_UNROOT(2);
    return r;
}
