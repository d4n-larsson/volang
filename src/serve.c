/* HTTP serving for std.http.serve (spec 011 research R3-R6, R9): listening, reading one request
 * within the limits, replying, and calling the handler under a recovery point. The protocol itself
 * (request parsing, response text) is vo code in std/http.vo; recording and replay wrap these
 * functions (io_serve_*, src/replay.c).
 * ponytail: IPv4 only; many connections are read at once (spec 016) but the handler is called for one
 * request at a time; IPv6 when needed. A connection is kept for the next request (see conn_reply). */
#include "vo.h"

#define AF_INET 2
#define SOCK_STREAM 1
#define SOCK_NONBLOCK 0x800
#define SOCK_CLOEXEC 0x80000
#define SOL_SOCKET 1
#define SO_REUSEADDR 2
#define SIG_BLOCK 0
#define SIG_SETMASK 2
#define SIGINT 2
#define SIGTERM 15
#define POLLIN 1
#define POLLOUT 4
#define MSG_NOSIGNAL 0x4000
#define MSG_MORE 0x8000
#define E_AGAIN 11
#define E_ACCES 13
#define E_ADDRINUSE 98
#define HEAD_MAX (64L << 10) /* the request line and headers (431 above) */
#define HEADERS_MAX 100      /* header lines (431 above) */
#define BODY_MAX (16L << 20) /* the body (413 above), as the client's response cap */
#define READ_MS 10000        /* to receive a whole request (408 after) */

static long sv_sig = -1;          /* signalfd for SIGINT and SIGTERM while serving */
static long sv_conn = -1;         /* the index in sv_conns of the request being handled */
int sv_hard;                      /* a second signal came: the stop waits for nothing */
static unsigned long sv_old_mask; /* the signal mask before serving */
long serve_guard;                 /* 1 while a handler runs: rt_raise reports, then jumps here */
static long sv_no_keep;           /* the server is stopping: connections close after their response */
long sv_listener = -1;            /* the last listening socket (spec 028: serve_workers serves on it) */

static Variant *sv_err(char *tmpl, Str *a)
{
    return make_result(1, (long)msg(tmpl, a, 0, 0));
}

/* result[int]: the listening socket for address ("PORT" or "0.0.0.0:PORT"), or err with the reason.
 * SIGINT and SIGTERM are blocked from here on and read through a signalfd (no handlers, R6). The
 * address is checked against the grant by the caller (io_serve_listen). */
Variant *rt_serve_listen(Str *address)
{
    long all = 0;
    long port = serve_address_port(address, &all);
    if (!port) return sv_err("`$1` is not a serve address: write \"PORT\" or \"0.0.0.0:PORT\", or listen with tcp.listen(\"0\") and serve on tcp.serve_address(listener)", address);
    if (opt_port) { /* spec 145: the interface stays the declared one, which the grant was checked for */
        Str *declared = address;
        port = opt_port;
        address = msg(all ? "0.0.0.0:$1" : "$1", int_to_str(port), 0, 0);
        GC_ROOT(&address);
        if (!str_eq(address, declared)) sv_note(msg("serving on `$1` (--port) instead of `$2`", address, declared, 0));
        GC_UNROOT(1);
    }
    long fd = vo_syscall3(SYS_socket, AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return sv_err("cannot open a socket for `$1`", address);
    int one = 1;
    vo_syscall5(SYS_setsockopt, fd, SOL_SOCKET, SO_REUSEADDR, (long)&one, sizeof one);
    SockAddrIn sa = {AF_INET, {(uint8_t)(port >> 8), (uint8_t)port}, {127, 0, 0, 1}, {0}};
    if (all) sa.addr[0] = sa.addr[3] = 0; /* 0.0.0.0 */
    long r = vo_syscall3(SYS_bind, fd, (long)&sa, sizeof sa);
    if (r == 0) r = vo_syscall2(SYS_listen, fd, 64);
    if (r < 0) {
        sys_close((int)fd);
        if (r == -E_ADDRINUSE) return sv_err("`$1` is already in use", address);
        if (r == -E_ACCES) return sv_err("no permission to serve on `$1`", address);
        return sv_err("cannot serve on `$1`", address);
    }
    return rt_serve_on(fd);
}

/* ok(fd) once fd listens: SIGINT and SIGTERM blocked and read through a signalfd, no deadline. Spec 097:
 * also for a socket taken from a std.tcp listener (-1 in a replay, where nothing listens). */
Variant *rt_serve_on(long fd)
{
    out_flush(); /* what the program printed (its port) is seen before it serves */
    unsigned long mask = (1UL << (SIGINT - 1)) | (1UL << (SIGTERM - 1));
    vo_syscall4(SYS_rt_sigprocmask, SIG_BLOCK, (long)&mask, (long)&sv_old_mask, 8);
    sv_sig = vo_syscall4(SYS_signalfd4, -1, (long)&mask, 8, SOCK_NONBLOCK | SOCK_CLOEXEC);
    serve_deadline(0);
    sv_no_keep = 0;
    sv_listener = fd;
    return make_result(0, fd);
}

/* ---- spec 120: the stop of a program that serves without an HTTP server ----
 * The first stopping() call outside a server arms it (stop_ask): SIGINT and SIGTERM are blocked and read
 * through st_sig, which every wait also watches (net_wake_fd, sleep, the workers' waits). The first
 * signal begins the stop (stop_poll): stopping() is true from then on, the wait that saw it ends as at
 * its limit, the program's std.workers workers get SIGTERM, and the mask goes back, so a second signal
 * ends the program as signals do. --drain seconds later the deadline ends it with the first signal
 * (stop_end, from rt_timeout). A program that never asks is ended by the first signal, as before. */
static long st_sig = -1; /* the signalfd while armed and the stop has not begun */
static int st_began, st_signo;
static long st_drain_end;

int stop_wake_fd(void)
{
    return (int)st_sig;
}

/* Begins the stop if a signal came (or has begun): 1 then. */
int stop_poll(void)
{
    if (st_began) return 1;
    if (st_sig < 0 || !sys_wait_fd(st_sig, POLLIN, 0)) return 0;
    uint32_t info[32]; /* struct signalfd_siginfo: 128 bytes, the signal's number first */
    if (sys_read((int)st_sig, (char *)info, sizeof info) != (long)sizeof info) return 0;
    st_began = 1;
    st_signo = (int)info[0];
    if (net_wake_fd == st_sig) net_wake_set(-1, 0);
    sys_close((int)st_sig);
    st_sig = -1;
    unsigned long mask = (1UL << (SIGINT - 1)) | (1UL << (SIGTERM - 1));
    /* (a worker keeps them blocked: systemd and Ctrl-C signal every process, and the program then signals its workers
     * again below; a worker ends with the program, so nothing is left to end it by a second signal) */
    if (!worker_self) vo_syscall4(SYS_rt_sigprocmask, 1 /* SIG_UNBLOCK */, (long)&mask, 0, 8);
    st_drain_end = sys_clock_ms() + opt_drain * 1000;
    if (!deadline_ms || st_drain_end < deadline_ms) deadline_ms = st_drain_end;
    workers_signal(SIGTERM);
    return 1;
}

/* __serve_stopping outside a server and outside vo test: arms the stop on the first call. */
int stop_ask(void)
{
    if (sv_sig >= 0) return 0; /* (an HTTP server in this process: its own stop, sv_drain_began) */
    if (st_sig < 0 && !st_began && rcd_mode != 2) {
        unsigned long mask = (1UL << (SIGINT - 1)) | (1UL << (SIGTERM - 1));
        vo_syscall4(SYS_rt_sigprocmask, SIG_BLOCK, (long)&mask, 0, 8);
        st_sig = vo_syscall4(SYS_signalfd4, -1, (long)&mask, 8, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (st_sig >= 0 && net_wake_fd < 0) net_wake_set(st_sig, 0);
    }
    return stop_poll();
}

/* ---- spec 170: SIGINT and SIGTERM to a run that is recorded, traced or measured ----
 * The first one ends the run where its deadline would (rt_timeout), which every step and wait looks at: the handler
 * sets the deadline to long ago. Then the files are completed and the program ends by the signal. A second one ends it
 * at once. ponytail: a signal in the instant between looking at the deadline and an endless ppoll is not seen by that
 * wait; the second one is. A pipe to watch in every wait if that is ever met. */
static long cut_owner; /* the run's process; a child made by fork ends by the signal */
static volatile int cut_sig;
static int cut_ignored; /* bit s: signal s was ignored when the run began, as for a script's background job: it stays so */

static void on_cut(int sig)
{
    if (cut_note(sig)) return;
    term_action(sig, 0);
    vo_syscall2(SYS_kill, sys_getpid(), sig); /* (comes when the handler returns) */
}

/* Whether the run ends by itself after this signal. Only system calls and stores: called in handlers. */
int cut_note(int sig)
{
    if (!cut_owner || cut_sig || cut_owner != sys_getpid()) return 0;
    term_action(SIGINT, 0);
    term_action(SIGTERM, 0);
    cut_sig = sig;
    deadline_ms = 1;
    return 1;
}

/* When main is about to run (the deadline is set); and again when the terminal's key mode gives the signals back. */
void cut_arm(void)
{
    if (!cut_owner || cut_sig || cut_owner != sys_getpid()) return;
    term_action(SIGINT, cut_ignored & 1 << SIGINT ? (void (*)(int))1 : on_cut);
    term_action(SIGTERM, cut_ignored & 1 << SIGTERM ? (void (*)(int))1 : on_cut);
}

void cut_start(void)
{
    cut_owner = sys_getpid();
    if (term_action(SIGINT, on_cut) == 1) cut_ignored |= 1 << SIGINT;
    if (term_action(SIGTERM, on_cut) == 1) cut_ignored |= 1 << SIGTERM;
    if (cut_ignored) cut_arm();
}

/* A wait that a signal interrupted: whether it was this one. */
int cut_came(void)
{
    return cut_sig != 0;
}

/* From rt_timeout: completes what the run writes and ends it by the signal; returns when none came. */
void cut_end(void)
{
    if (!cut_sig || cut_owner != sys_getpid()) return;
    deadline_ms = 0;
    run_report();
    /* (first the files: what ending the workers and children gives is no input of the program) */
    vo_exit((int)exit_hooks(128 + cut_sig)); /* (cut_die, last) */
}

/* vo_exit's last step: by the signal when that is what ended the run. */
void cut_die(int code)
{
    if (cut_sig && code == 128 + cut_sig && cut_owner == sys_getpid()) vo_syscall2(SYS_kill, cut_owner, cut_sig);
}

/* Ends the program with the stop's first signal (status 128 + it). */
void stop_now(void)
{
    if (cut_owner && cut_owner == sys_getpid()) { /* spec 170 */
        term_action(SIGINT, 0);
        term_action(SIGTERM, 0);
        cut_sig = st_signo;
        cut_end();
    }
    out_flush();
    vo_syscall2(SYS_kill, sys_getpid(), st_signo); /* (unblocked: it ends the process here) */
    vo_syscall1(SYS_exit_group, 128 + st_signo);
}

/* From rt_timeout: past the drain's end the program ends with its first signal (status 128 + it). */
void stop_end(void)
{
    if (st_began && sys_clock_ms() >= st_drain_end) stop_now();
}

/* In a std.workers worker just started: the program's stop is not its own (it asks for its own). */
void stop_child_reset(void)
{
    if (st_sig < 0) return;
    if (net_wake_fd == st_sig) net_wake_set(-1, 0);
    sys_close((int)st_sig);
    st_sig = -1;
    unsigned long mask = (1UL << (SIGINT - 1)) | (1UL << (SIGTERM - 1));
    vo_syscall4(SYS_rt_sigprocmask, 1 /* SIG_UNBLOCK */, (long)&mask, 0, 8);
}

/* While serving there is no deadline (each handler call has one, R5); after it, the program's
 * deadline starts again (on: 1). */
void serve_deadline(long on)
{
    deadline_ms = on && opt_timeout ? sys_clock_ms() + opt_timeout * 1000 : 0;
}

/* After the server stops: the signal mask back, the deadline for the rest of the program. */
static void sv_stop(long listener)
{
    if (tls_front_is(listener)) { /* spec 083: the terminators end (the listener was theirs), the last responses
                                     sent: within the drain, and a second at least for what was cut there */
        long now = sys_clock_ms(), end = now + READ_MS;
        if (sv_wake_at && sv_wake_at < end) end = sv_wake_at > now + 1000 ? sv_wake_at : now + 1000;
        tls_front_stop(sv_hard ? 0 : end, sv_sig);
    }
    else sys_close((int)listener);
    sv_hard = 0;
    if (sv_sig >= 0) sys_close((int)sv_sig);
    sv_sig = -1;
    vo_syscall4(SYS_rt_sigprocmask, SIG_SETMASK, (long)&sv_old_mask, 0, 8);
    serve_deadline(1);
}

static int sv_lower_prefix(char *p, char *end, char *lower)
{
    for (; *lower; p++, lower++) {
        if (p >= end) return 0;
        int c = (unsigned char)*p;
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c != *lower) return 0;
    }
    return 1;
}

/* ---- spec 013 (R4): one framing for requests (server) and responses (client) ----
 * http_frame decides where a message ends and decodes its body, incrementally (called again as bytes
 * arrive, resuming where it stopped: L9). The head must be ASCII text in CRLF lines; the head and all
 * chunk framing (size lines, extensions, trailers) count against HEAD_MAX, the decoded body against
 * BODY_MAX (H9). A finished message is the head (with its blank line) followed by the decoded body;
 * __http_part splits it without UTF-8 boundary checks, so vo code slices only ASCII (H7, M2). */

/* Frames buf[0..n) with state f (zeroed before the first call): >0 when the message is complete (then
 * f->out holds it), 0 when more bytes are needed, or -400/-413/-431. eof: no more bytes will come;
 * response: a body without a length runs to the end. */
#define BAD(reason) return (f->why = (reason), -400)
long http_frame(HttpFrame *f, char *buf, long n, int eof, int response)
{
    if (!f->head) { /* the blank line ending the head, searched from where the last call stopped */
        long i = f->scanned > 3 ? f->scanned - 3 : 0;
        for (; i + 3 < n; i++)
            if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n') break;
        if (i + 3 >= n) {
            f->scanned = n;
            if (n > HEAD_MAX) return -431;
            if (eof) BAD("no end of headers");
            return 0;
        }
        f->head = i + 4;
        if (f->head > HEAD_MAX) return -431;
        long lines = 0; /* ASCII text in CRLF lines; header names and values are read by vo */
        for (long k = 0; k < f->head; k++) {
            int c = (unsigned char)buf[k];
            if (c == '\r') {
                if (buf[k + 1] != '\n') BAD("a CR without LF in the head");
            } else if (c == '\n') {
                if (!k || buf[k - 1] != '\r') BAD("an LF without CR in the head");
                lines++;
            } else if ((c < 0x20 && c != '\t') || c >= 0x7f) {
                BAD("a byte that is not ASCII text in the head");
            }
        }
        if (lines - 2 > HEADERS_MAX) return -431; /* the first line and the blank line are not headers */
        f->length = -1;
        for (char *p = buf; p < buf + f->head;) { /* Content-Length, Transfer-Encoding */
            char *le = p;
            while (le < buf + f->head && *le != '\n') le++;
            if (sv_lower_prefix(p, le, "content-length:")) {
                char *q = p + 15;
                while (q < le && (*q == ' ' || *q == '\t')) q++;
                if (q >= le || *q < '0' || *q > '9') BAD("bad Content-Length");
                long before = f->length, len = 0;
                for (; q < le && *q >= '0' && *q <= '9'; q++) {
                    len = len * 10 + (*q - '0');
                    if (len > BODY_MAX) return -413;
                }
                while (q < le && (*q == ' ' || *q == '\t' || *q == '\r')) q++;
                if (q < le) BAD("bad Content-Length");
                /* two different lengths: no telling where the message ends (RFC 9110 8.6; bug sweep 2,
                   finding 50: the last one was taken, and send_stream took the first) */
                if (before >= 0 && before != len) BAD("two different Content-Length headers");
                f->length = len;
            } else if (sv_lower_prefix(p, le, "transfer-encoding:")) {
                for (char *q = p + 18; q + 7 <= le; q++)
                    if (sv_lower_prefix(q, le, "chunked")) f->chunked = 1;
            }
            p = le + 1;
        }
        /* RFC 9110 6.3: a 1xx, 204 or 304 response has no body, whatever its headers say (a 304 may
           carry the Content-Length of the representation it stands for) */
        if (response && f->head >= 12 && mem_eq(buf, "HTTP/1.", 7) && buf[8] == ' ' &&
            (buf[9] == '1' || mem_eq(buf + 9, "204", 3) || mem_eq(buf + 9, "304", 3))) {
            f->length = 0;
            f->chunked = 0;
        }
        f->at = f->head;
        if (f->chunked) { /* the decoded message: the head, then each chunk's data */
            f->body = sb_new();
            sb_bytes(f->body, buf, f->head);
        }
    }
    SB *body = f->body;
    if (!f->chunked) { /* the message as received: no copy but the result */
        long have = n - f->head;
        if (f->length < 0 && !response) f->length = 0; /* a request without a length has no body */
        if (f->length >= 0) {
            if (have < f->length) {
                if (eof) BAD("body shorter than Content-Length");
                return 0;
            }
            have = f->length;
        } else {          /* a response without a length: up to the end */
            if (have > BODY_MAX) return -413;
            if (!eof) return 0;
        }
        f->out = str_new(buf, f->head + have);
        return 1;
    }
    while (!f->trailers) { /* chunks: HEX[;ext]CRLF DATA CRLF ... 0 CRLF [trailers] CRLF */
        long at = f->at, size = 0, digits = 0;
        while (at < n && buf[at] != '\r' && buf[at] != ';') {
            int c = (unsigned char)buf[at++];
            int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (v < 0) BAD("bad chunk");
            if (++digits > 8) return -413;
            size = size * 16 + v;
        }
        while (at < n && buf[at] != '\r') { /* an extension: counted as framing */
            if (buf[at] == '\n') BAD("bad chunk");
            if (f->head + f->overhead + (++at - f->at) > HEAD_MAX) return -431;
        }
        if (at + 1 >= n) goto more;
        if (!digits || buf[at + 1] != '\n') BAD("bad chunk");
        at += 2;
        long overhead = f->overhead + (at - f->at);
        if (f->head + overhead > HEAD_MAX) return -431;
        if (size == 0) { /* the last chunk: trailers follow */
            f->overhead = overhead;
            f->at = at;
            f->trailers = 1;
            break;
        }
        if (n - at < size + 2) goto more; /* (the size line is parsed again when more bytes come) */
        if (body->len - f->head + size > BODY_MAX) return -413;
        if (buf[at + size] != '\r' || buf[at + size + 1] != '\n') BAD("bad chunk");
        sb_bytes(body, buf + at, size);
        f->overhead = overhead;
        f->at = at + size + 2;
    }
    for (;;) { /* trailer lines (ignored), then the blank line */
        long at = f->at, le = at;
        while (le < n && buf[le] != '\n') le++;
        if (le >= n) {
            if (f->head + f->overhead + (n - at) > HEAD_MAX) return -431;
            goto more;
        }
        if (le == at || buf[le - 1] != '\r') BAD("bad chunk");
        f->overhead += le + 1 - at;
        if (f->head + f->overhead > HEAD_MAX) return -431;
        f->at = le + 1;
        if (le == at + 1) goto done;
    }
more:
    if (eof) BAD("chunk cut short");
    return 0;
done:
    f->out = sb_finish(body);
    return 1;
}

/* ---- connections (spec 016, research R14) ----
 * Up to CONN_MAX connections are read at the same time, each within its own READ_MS; the request that
 * became complete first goes to the handler, one call at a time (clarification Q2). Responses are
 * queued and written by the same loop, so a slow reader holds up no one.
 * ponytail: 64 connections; more wait in the accept backlog. */
#define CONN_MAX 64
enum { C_FREE, C_READING, C_READY, C_HANDLING, C_WRITING };

typedef struct Conn {
    long fd;
    long state;
    long deadline; /* reading: the whole request by then (408); writing: the whole response */
    long seq;      /* when it became ready: requests are handled in this order */
    SB *in;        /* what has been received */
    HttpFrame f;   /* its framing state (f.out: the framed request, when complete) */
    Str *out;      /* the response being written */
    long sent;
    long extra;    /* spec 063: bytes received after the request (a taken connection must have none) */
    long keep;     /* the request allows another on this connection (HTTP/1.1 without Connection: close) */
    long cut;      /* writing: where the response's `Connection: close` line is left out, or -1 */
    long idle;     /* a kept connection that has sent nothing of its next request yet */
    Str *peer;     /* spec 124: the client's "a.b.c.d:port" (0: unknown), the first line of each framed request */
} Conn;

static Conn sv_conns[CONN_MAX]; /* (globals are collector roots) */
static long sv_seq;
static const char sv_close_line[] = "Connection: close\r\n";
static void conn_read(Conn *c, int buffered);

static void conn_close(Conn *c)
{
    if (c->state != C_FREE) sys_close((int)c->fd);
    *c = (Conn){.fd = -1, .state = C_FREE};
}

/* Writes what the socket takes now. When all is sent the connection is closed, or kept for its next
 * request (within READ_MS, as a new connection's first); it is closed when the client left. */
static void conn_write(Conn *c)
{
    while (c->sent < c->out->len) {
        long end = c->sent < c->cut ? c->cut : c->out->len; /* (MSG_MORE: the two parts leave as one) */
        long w = vo_syscall6(SYS_sendto, c->fd, (long)c->out->data + c->sent, end - c->sent,
                             MSG_NOSIGNAL | (end < c->out->len ? MSG_MORE : 0), 0, 0);
        if (w == -E_AGAIN) return;
        if (w <= 0) { /* the client went away */
            conn_close(c);
            return;
        }
        c->sent += w;
        if (c->sent == c->cut) c->sent += sizeof sv_close_line - 1;
    }
    if (c->cut < 0 || sv_no_keep) {
        conn_close(c);
        return;
    }
    long deadline = c->deadline; /* (set when the response was queued: no second clock read) */
    SB *rest = c->in;            /* what came after the request answered */
    *c = (Conn){.fd = c->fd, .state = C_READING, .deadline = deadline, .idle = 1, .peer = c->peer}; /* (spec 124: the same client) */
    c->in = rest ? rest : sb_new();
    if (c->in->len) conn_read(c, 1);
}

/* Queues text on c (a response or a refusal). The text ends its head with `Connection: close`, and
 * that is what a recording holds; when the request allows another one on the connection, the line is
 * left out on the wire and the connection kept.
 * ponytail: not for HTTP/1.0 clients asking for keep-alive, nor after a chunked request. */
static long conns_buffered(void);
static long conns_budget(void);
static void conn_overload(Conn *c);

static void conn_reply(Conn *c, Str *text)
{
    /* Responses that clients do not read count in the same budget as unread requests: past it a large
       one is answered 503 and the connection closed, where they used to end the server with R0006 (bug
       sweep 2, finding 13). A response alone may still be as large as the limit allows. */
    if (text->len > 65536) {
        long others = conns_buffered() - (c->in ? c->in->cap : 0);
        if (others > 0 && others + text->len > conns_budget()) {
            conn_overload(c);
            return;
        }
    }
    c->state = C_WRITING;
    c->out = text;
    c->sent = 0;
    c->cut = -1;
    c->deadline = sys_clock_ms() + READ_MS;
    long n = sizeof sv_close_line - 1;
    for (long i = 2; c->keep && !sv_no_keep && i + 2 <= text->len; i++)
        if (mem_eq(text->data + i - 2, "\r\n\r\n", 4)) { /* the head's end */
            if (i >= n && mem_eq(text->data + i - n, (char *)sv_close_line, n)) c->cut = i - n;
            break;
        }
    conn_write(c);
}

/* A request the handler never sees (400, 408, 413, 431): answered, then closed. */
static void conn_refuse(Conn *c, long status)
{
    static const char *const lines[] = {"400 Bad Request", "408 Request Timeout", "413 Content Too Large",
                                        "431 Request Header Fields Too Large", "503 Service Unavailable"};
    const char *line = lines[status == 408 ? 1 : status == 413 ? 2 : status == 431 ? 3 : status == 503 ? 4 : 0];
    SB *sb = sb_new();
    sb_cstr(sb, "HTTP/1.1 ");
    sb_cstr(sb, (char *)line);
    sb_cstr(sb, "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    conn_reply(c, sb_finish(sb));
}

/* What the connections hold, in bytes: requests not yet handled and responses not yet written. */
static long conns_buffered(void)
{
    long n = 0;
    for (int i = 0; i < CONN_MAX; i++) {
        if (sv_conns[i].state == C_FREE) continue;
        if (sv_conns[i].in) n += sv_conns[i].in->cap;
        if (sv_conns[i].state == C_WRITING && sv_conns[i].out) n += sv_conns[i].out->len;
    }
    return n;
}

/* What all connections together may hold: a quarter of the memory limit, and never less than one
 * request of the largest size. */
static long conns_budget(void)
{
    return gc_limit / 4 > BODY_MAX + HEAD_MAX ? gc_limit / 4 : BODY_MAX + HEAD_MAX;
}

/* Refuses the request c is sending, or has sent: the server has no memory for it. */
static void conn_overload(Conn *c)
{
    c->in = 0;
    c->f = (HttpFrame){0};
    c->keep = 0; /* (a refusal closes) */
    conn_refuse(c, 503);
}

/* The most that conn_read may allocate for the next got bytes of c (0: only what it already holds). */
static long read_need(Conn *c, long got)
{
    HttpFrame *f = &c->f;
    long n = c->in->len + got, need = 4 * got; /* (a head, and the first pieces of a body) */
    if (n > c->in->cap) need += n > 2 * c->in->cap ? n : 2 * c->in->cap;
    if (f->body) { /* chunked: the decoded body, and the message made of it */
        long body = f->body->len + n - f->at;
        need += body > f->body->cap ? 3 * body : body;
    } else if (f->head && n >= f->head + f->length) { /* complete: the message */
        need += n;
    }
    return need;
}

/* Reads what c has (the limits of sv_read before spec 016, unchanged): it becomes ready, is refused, is
 * closed (the client left without sending anything: not a request), or keeps reading. */
static void conn_read(Conn *c, int buffered) /* buffered: only what a kept connection already holds */
{
    char buf[65536];
    long got = buffered ? c->in->len : vo_syscall6(SYS_recvfrom, c->fd, (long)buf, sizeof buf, 0, 0, 0);
    if (got == -E_AGAIN) return;
    if (got > 0 && c->idle) { /* a kept connection's next request starts: its time starts here */
        c->idle = 0;
        if (!buffered) c->deadline = sys_clock_ms() + READ_MS;
    }
    long r;
    if (got <= 0) { /* closed */
        if (!c->in->len) {
            conn_close(c);
            return;
        }
        r = http_frame(&c->f, c->in->ptr, c->in->len, 1, 0);
        if (r <= 0) {
            conn_refuse(c, r < 0 ? -r : 400);
            return;
        }
    } else {
        if (!gc_fits(read_need(c, buffered ? 0 : got))) {
            conn_overload(c);
            return;
        }
        if (!buffered) sb_bytes(c->in, buf, got);
        r = http_frame(&c->f, c->in->ptr, c->in->len, 0, 0);
        if (r < 0) {
            conn_refuse(c, -r);
            return;
        }
        long need = c->f.head + c->f.length; /* a known length: room for exactly the whole message */
        int grow = !r && c->f.head && !c->f.chunked && c->f.length >= 0 && c->in->cap < need;
        /* All unhandled requests together stay under a quarter of the memory limit (and one request of
         * the largest size always fits): clients announcing or sending large bodies on many connections
         * are answered 503, where they used to end the server with R0006. So is one that the program's own data
         * leaves no room for: twice, as it is received and as the handler gets it. */
        if (!r && (conns_buffered() + (grow ? need - c->in->cap : 0) > conns_budget() || (grow && !gc_fits(2 * need)))) {
            conn_overload(c);
            return;
        }
        if (grow) {
            char *p = alloc_bytes(need);
            mem_copy(p, c->in->ptr, c->in->len);
            c->in->ptr = p;
            c->in->cap = need;
        }
        if (!r) return;
    }
    c->state = C_READY;
    c->seq = ++sv_seq;
}

/* 1 when a head (a request's or a response's) has a `Connection` header with token (in lower case). */
int http_head_connection(char *head, long n, char *token)
{
    long tn = cstr_len(token);
    char *end = head + n, *le = head;
    for (char *p = head; p < end; p = le + 1) {
        for (le = p; le < end && *le != '\n'; le++) {}
        if (!sv_lower_prefix(p, le, "connection:")) continue;
        for (char *q = p + 11; q + tn <= le; q++)
            if (sv_lower_prefix(q, le, token)) return 1;
    }
    return 0;
}

/* 1 when the request head allows another request on its connection: HTTP/1.1 and no `Connection: close`. */
static int conn_keep(char *head, long n)
{
    char *le = head;
    while (le < head + n && *le != '\n') le++;
    return le - head >= 10 && mem_eq(le - 9, "HTTP/1.1\r", 9) && !http_head_connection(head, n, "close");
}

/* The stop signal: queued responses are finished (each within its time), the rest closed. */
static void conns_stop(void)
{
    for (int i = 0; i < CONN_MAX; i++) {
        Conn *c = &sv_conns[i];
        if (c->state == C_WRITING) conn_write(c); /* what the socket takes: the drain waited for the rest */
        if (c->state != C_FREE) conn_close(c);
    }
}

/* ---- the connection loop, shared by serve and serve_workers (spec 028) ---- */

/* Spec 071 (research R4): held conversations' messages take their stamps from the requests' counter, so
 * a free worker gets whichever waited longest. */
long sv_stamp(void)
{
    return ++sv_seq;
}

/* The stamp of the oldest complete request, or 0. */
long sv_oldest_seq(void)
{
    long best = 0;
    for (int i = 0; i < CONN_MAX; i++)
        if (sv_conns[i].state == C_READY && (!best || sv_conns[i].seq < best)) best = sv_conns[i].seq;
    return best;
}

/* The oldest complete request: its connection is handled from now on and *req gets the framed request;
 * the connection's index, or -1 when no request is complete. One there is no memory for is refused. */
long sv_take_ready(Str **req)
{
    Conn *best; /* the request that became complete first */
    for (;;) {
        best = 0;
        for (int i = 0; i < CONN_MAX; i++) {
            Conn *c = &sv_conns[i];
            if (c->state == C_READY && (!best || c->seq < best->seq)) best = c;
        }
        if (!best) return -1;
        if (gc_fits(best->in->len)) break; /* (what is copied below: the message, or what came after it) */
        conn_overload(best);
    }
    best->state = C_HANDLING;
    int whole = !best->f.chunked && best->f.length >= 0 && best->in; /* where the request ends is known */
    long used = best->f.head + best->f.length;
    best->extra = whole ? best->in->len - used : 0;
    SB *rest = 0; /* a kept connection holds on to what came after the request */
    GC_ROOT(&rest);
    if (whole && conn_keep(best->in->ptr, best->f.head)) {
        best->keep = 1;
        if (best->extra > 0) {
            rest = sb_new();
            sb_bytes(rest, best->in->ptr + used, best->extra);
        }
    }
    best->in = rest; /* the request is the handler's now (and its bytes need not be kept for the copy below) */
    *req = best->f.out;
    if (best->peer) { /* spec 124: `@a.b.c.d:port` first, a line no client can write (std/http.vo reads it) */
        SB *sb = sb_new();
        GC_ROOT(&sb);
        sb_byte(sb, '@');
        sb_str(sb, best->peer);
        sb_cstr(sb, "\r\n");
        Str *s = alloc_obj(OBJ_STR, sb->len + best->f.out->len + 9); /* as str_new; made in place: it may be 16 MiB */
        GC_UNROOT(1);
        s->len = sb->len + best->f.out->len;
        mem_copy(s->data, sb->ptr, sb->len);
        mem_copy(s->data + sb->len, best->f.out->data, best->f.out->len);
        *req = s;
    }
    GC_UNROOT(1);
    best->f.out = 0;
    best->f.body = 0;
    return best - sv_conns;
}

/* One round of waiting: accepts new connections (when accepting and there is room), reads requests,
 * writes responses, expires connections out of time; the extra file descriptors are polled too (their
 * revents filled in). 1 when a stop signal came (it is read), 0 otherwise. */
int sv_round(long listener, int accepting, SvPoll *extra, long nextra)
{
    struct {
        int fd;
        short events, revents;
    } p[CONN_MAX + 3 + SV_EXTRA_MAX];
    Conn *who[CONN_MAX + 3 + SV_EXTRA_MAX];
    long np = 0, now = sys_clock_ms(), wait = -1, open = 0;
    listener = tls_front_listener(listener, 1); /* spec 083: a TLS listener's connections come from its terminators */
    for (int i = 0; i < CONN_MAX; i++) open += sv_conns[i].state != C_FREE && !sv_conns[i].idle; /* (idle: gives way) */
    p[np].fd = (int)sv_sig;
    p[np].events = POLLIN;
    p[np].revents = 0;
    who[np++] = 0;
    long lst = -1; /* the listener's place in p */
    if (accepting && open < CONN_MAX) {
        lst = np;
        p[np].fd = (int)listener;
        p[np].events = POLLIN;
        p[np].revents = 0;
        who[np++] = 0;
    }
    for (int i = 0; i < CONN_MAX; i++) {
        Conn *c = &sv_conns[i];
        if (c->state != C_READING && c->state != C_WRITING) continue;
        if (c->deadline <= now) { /* out of time: 408 for a part of a request, else just closed */
            if (c->state == C_READING && c->in->len) conn_refuse(c, 408); /* (then written in time) */
            else conn_close(c);
            continue;
        }
        long left = c->deadline - now;
        if (wait < 0 || left < wait) wait = left;
        p[np].fd = (int)c->fd;
        p[np].events = c->state == C_READING ? POLLIN : POLLOUT;
        p[np].revents = 0;
        who[np++] = c;
    }
    long held = -1; /* spec 070: the held streams' place in p (one descriptor for them all) */
    if (held_poll_fd() >= 0) {
        held = np;
        p[np].fd = (int)held_poll_fd();
        p[np].events = POLLIN;
        p[np].revents = 0;
        who[np++] = 0;
        if (wait < 0 || wait > 1000) wait = 1000; /* their once-a-second pass */
    }
    long first_extra = np;
    for (long k = 0; k < nextra; k++) {
        extra[k].revents = 0;
        p[np].fd = extra[k].fd;
        p[np].events = extra[k].events;
        p[np].revents = 0;
        who[np++] = 0;
    }
    if (sv_wake_at) { /* spec 055: the drain's end */
        long left = sv_wake_at > now ? sv_wake_at - now : 0;
        if (wait < 0 || left < wait) wait = left;
    }
    long ts[2] = {wait / 1000, wait % 1000 * 1000000};
    long n = vo_syscall5(SYS_ppoll, (long)p, np, wait < 0 ? 0 : (long)ts, 0, 8);
    if (held >= 0) {
        if (n > 0 && p[held].revents) held_service();
        held_tick(sys_clock_ms());
    }
    if (n <= 0) return 0;
    if (p[0].revents) { /* a stop signal */
        char info[128]; /* struct signalfd_siginfo */
        vo_syscall3(SYS_read, sv_sig, (long)info, sizeof info);
        return 1;
    }
    for (long k = 0; k < nextra; k++) extra[k].revents = p[first_extra + k].revents;
    for (long i = 1; i < first_extra; i++) {
        if (!p[i].revents) continue;
        Conn *c = who[i];
        if (i == held) continue;
        if (i == lst) { /* the listener: every waiting connection, while there is room */
            for (;;) {
                Conn *f = 0, *kept = 0; /* a free place, else the kept connection that waited longest */
                for (int k = 0; k < CONN_MAX && !f; k++) {
                    Conn *x = &sv_conns[k];
                    if (x->state == C_FREE) f = x;
                    else if (x->idle && x->state == C_READING && (!kept || x->deadline < kept->deadline)) kept = x;
                }
                if (!f) f = kept;
                if (!f) break;
                char addr[16] = {0};
                int alen = sizeof addr;
                long fd = tls_front_is(listener) ? fd_receive((int)listener, addr) /* spec 083: a terminator's plain end */
                                                 : vo_syscall4(SYS_accept4, listener, (long)addr, (long)&alen, SOCK_NONBLOCK | SOCK_CLOEXEC);
                if (fd < 0) break;
                conn_close(f); /* (a kept one makes room) */
                f->fd = fd;
                f->peer = addr[0] == 2 /* AF_INET */ ? peer_text(addr) : 0;
                f->state = C_READING;
                f->deadline = sys_clock_ms() + READ_MS;
                f->in = sb_new();
            }
        } else if (c && c->state == C_READING) {
            conn_read(c, 0);
        } else if (c && c->state == C_WRITING) {
            conn_write(c);
        }
    }
    return 0;
}

/* Queues text as the response on connection conn (being handled). */
void sv_reply_to(long conn, Str *text)
{
    if (conn >= 0 && conn < CONN_MAX && sv_conns[conn].state == C_HANDLING) conn_reply(&sv_conns[conn], text);
}

/* Spec 055: the drain. sv_wake_at: when sv_round must return at the latest (0: no limit). */
long sv_wake_at;

/* Requests read but not yet handled are answered 503 (the drain's limit passed); how many. */
long sv_refuse_ready(void)
{
    long n = 0;
    for (int i = 0; i < CONN_MAX; i++)
        if (sv_conns[i].state == C_READY) {
            conn_refuse(&sv_conns[i], 503);
            n++;
        }
    return n;
}

static void sv_field(SB *sb, char *name, long n)
{
    sb_cstr(sb, ",\"");
    sb_cstr(sb, name);
    sb_cstr(sb, "\":");
    int_to_dec(sb, n);
}

/* The record a stopped server writes (research R11): the limit in force, requests answered while draining,
 * requests cut off at the limit (level warn when any). Spec 072: with a teardown (c->cleanup), what the
 * stop's cleanup did, warn when anything failed or was cut off. */
void sv_stopped(long drained, long cut, StopCounts *c)
{
    sv_wake_at = 0;
    int warn = cut != 0;
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_cstr(sb, "\"drain_s\":");
    int_to_dec(sb, opt_drain);
    sv_field(sb, "drained", drained);
    sv_field(sb, "cut_off", cut);
    if (c && c->cleanup) {
        sv_field(sb, "teardowns", c->torn);
        sv_field(sb, "teardowns_failed", c->torn_failed);
        sv_field(sb, "teardowns_cut_off", c->torn_cut);
        warn |= c->torn_failed || c->torn_cut;
        if (c->has_ends) {
            sv_field(sb, "ends", c->ends);
            sv_field(sb, "ends_cut_off", c->ends_cut);
            warn |= c->ends_cut != 0;
        }
        if (c->has_rooms) { /* spec 073 */
            sv_field(sb, "rooms", c->rooms);
            sv_field(sb, "rooms_cut_off", c->rooms_cut);
            warn |= c->rooms_cut != 0;
        }
        if (c->background) {
            sb_cstr(sb, ",\"background\":\"");
            sb_cstr(sb, c->background);
            sb_cstr(sb, "\"");
            warn |= c->background[0] != 'r';
        }
        sv_field(sb, "cleanup_ms", c->cleanup_ms);
    }
    Str *fields = sb_finish(sb);
    GC_ROOT(&fields);
    rt_log_write(warn ? 2 : 1, str_from_cstr("\"stopped\""), fields);
    GC_UNROOT(2);
}

int sv_drain_began;

/* Requests still to answer: complete, being handled, or being written. */
long sv_pending(void)
{
    long n = 0;
    for (int i = 0; i < CONN_MAX; i++) {
        long s = sv_conns[i].state;
        n += s == C_READY || s == C_HANDLING || s == C_WRITING;
    }
    return n;
}

/* Shutting down: connections whose request is not complete yet are closed (only requests already read
 * are answered). */
void sv_drop_partial(void)
{
    sv_no_keep = 1;
    for (int i = 0; i < CONN_MAX; i++)
        if (sv_conns[i].state == C_READING) conn_close(&sv_conns[i]);
}

/* The end of serving: queued responses finished, the rest closed, the listener and the signals back. */
void sv_end(long listener)
{
    held_close_all("stopping", 0); /* spec 070 */
    conns_stop();
    sv_stop(listener);
}

/* In a forked worker: its copies of the listener, the signal descriptor and the connections are closed
 * (the parent owns them), without touching the parent's. */
void sv_child_close(long listener)
{
    if (tls_front_is(listener)) tls_front_forget(); /* spec 083: its copy of the terminators' socket */
    else sys_close((int)listener);
    if (sv_sig >= 0) sys_close((int)sv_sig);
    for (int i = 0; i < CONN_MAX; i++)
        if (sv_conns[i].state != C_FREE) sys_close((int)sv_conns[i].fd);
    held_child_close(); /* spec 070 */
}

/* A note on stderr (with --json, a `note` record), spec 028. */
void sv_note(Str *m)
{
    GC_ROOT(&m);
    SB *sb = sb_new();
    GC_ROOT(&sb);
    if (opt_json) {
        sb_cstr(sb, "{\"v\":1,\"kind\":\"note\",\"message\":");
        json_str_into(sb, m);
        sb_cstr(sb, "}\n");
    } else {
        sb_cstr(sb, "note: ");
        sb_str(sb, m);
        sb_byte(sb, '\n');
    }
    out_bytes(2, sb->ptr, sb->len);
    GC_UNROOT(2);
}

/* result[str]: the next request (framed: head and decoded body), or ok("") when a stop signal came
 * (the server is then stopped). Requests refused here never reach the program. */
Variant *rt_serve_next(long listener)
{
    static int noted;
    if (opt_workers && !noted) { /* spec 028: --workers is serve_workers' */
        noted = 1;
        sv_note(str_from_cstr("--workers has no effect: this program serves one request at a time (serve_workers runs several)"));
    }
    static long drain_end, drained; /* spec 055: after the first signal, requests already read are answered
                                       until --drain seconds pass (checked between requests) */
    long cut = 0;
    for (;;) {
        if (!drain_end && sys_wait_fd(sv_sig, POLLIN, 0) > 0) { /* a stop signal during the last handler */
            char info[128]; /* struct signalfd_siginfo */
            vo_syscall3(SYS_read, sv_sig, (long)info, sizeof info);
            drain_end = sys_clock_ms() + opt_drain * 1000;
            sv_wake_at = drain_end;
            sv_drain_began = 1; /* spec 072 */
            sv_drop_partial();
            held_close_all("stopping", 0); /* spec 070: held streams are not drained */
            continue;
        }
        if (drain_end && sys_clock_ms() >= drain_end) {
            cut = sv_refuse_ready();
            break;
        }
        Str *req;
        long i = sv_take_ready(&req);
        if (i >= 0) {
            sv_conn = i;
            drained += drain_end != 0;
            return make_result(0, (long)req);
        }
        if (drain_end && !sv_pending()) break;
        if (sv_round(listener, !drain_end, 0, 0)) {
            if (drain_end) { /* a second signal: stop at once */
                sv_hard = 1;
                break;
            }
            drain_end = sys_clock_ms() + opt_drain * 1000;
            sv_wake_at = drain_end;
            sv_drain_began = 1; /* spec 072 */
            sv_drop_partial();
            held_close_all("stopping", 0);
        }
    }
    held_close_all("stopping", 0);
    conns_stop();
    sv_stop(listener);
    sv_stopped(drained, cut, 0);
    drain_end = drained = 0;
    sv_drain_began = 0;
    return make_result(0, (long)str_from_cstr(""));
}

/* __http_part(message, 0|1): the head (without its blank line) or the body of a framed message, cut
 * without UTF-8 boundary checks (spec 013: the body may hold any bytes). */
Str *rt_http_part(Str *m, long which)
{
    long head = -1;
    for (long i = 0; i + 3 < m->len; i++)
        if (m->data[i] == '\r' && m->data[i + 1] == '\n' && m->data[i + 2] == '\r' && m->data[i + 3] == '\n') {
            head = i;
            break;
        }
    if (head < 0) return which ? str_new("", 0) : m;
    return which ? str_new(m->data + head + 4, m->len - head - 4) : str_new(m->data, head);
}

/* Queues the response text on the connection being handled; rt_serve_next writes it and closes it. */
void rt_serve_reply(Str *text)
{
    sv_take_end(); /* spec 063: a connection the handler took is not answered here */
    if (sv_conn < 0) return;
    conn_reply(&sv_conns[sv_conn], text);
    sv_conn = -1;
}

/* result[Response]: the handler's response, or err(code) after a runtime error in it, whose report
 * went to stderr (R4). The handler runs with the --timeout deadline (R5); the interpreter state is
 * put back where this call started. */
Variant *rt_serve_call(void *fn, long request, Node *call)
{
    return rt_serve_call_n(fn, &request, 1, call);
}

/* The same with n argument values (spec 028: a worker's handler takes the setup's result too). */
Variant *rt_serve_call_n(void *fn, long *vals, long n, Node *call)
{
    long jb[JB_SIZE / 8];
    GC_ROOT(&fn);
    for (long k = 0; k < n; k++) GC_ROOT(&vals[k]);
    long saved_vsp = vsp, saved_frame = cur_frame, outer = recover_point, depth = tr_depth_get();
    long saved_gc_on = gc_on, saved_oom = oom_hook; /* spec 013 (H10): R0006 switches them off */
    long saved_guard = serve_guard; /* spec 029: std.web's call inside a server's handler call nests */
    volatile long result = 0;
    long tcp_at = tcp_mark(); /* what the call opens of std.tcp is closed if it fails, */
    long tx_at = sql_tx_mark(); /* and the transactions it begins rolled back */
    long proc_at = proc_mark(); /* and the programs it follows ended */
    recover_point = (long)jb;
    serve_guard = 1;
    if (!saved_guard) deadline_ms = opt_timeout ? sys_clock_ms() + opt_timeout * 1000 : 0; /* (nested: the outer one goes on) */
    long status = jmp_save(jb); /* 0 ran through, 1 an expect failed (in a test), 2 runtime error */
    if (!status) {
        long r = call_value(fn, call, vals);
        result = (long)make_result(0, r);
    }
    serve_guard = saved_guard;
    recover_point = outer;
    if (!saved_guard) deadline_ms = 0; /* (nested: the outer call's deadline goes on) */
    if (status) {
        sv_handler_failed = status == 2; /* spec 063: a taken WebSocket is closed with 1011 */
        if (status == 2) {
            tcp_release_since(tcp_at);
            sql_rollback_since(tx_at);
            proc_sweep_since(proc_at);
        }
        vsp = saved_vsp;
        cur_frame = saved_frame;
        tr_depth_set(depth);
        rt_reporting = 0;
        gc_on = saved_gc_on; /* spec 013 (H10, L11): the server goes on as before the request */
        oom_hook = saved_oom;
        rt_err_extra = 0;
        if (status == 1 && outer) rt_recover(1); /* the enclosing test's failure (recover_point is outer again) */
        result = (long)make_result(1, (long)str_from_cstr((char *)rt_err_code));
    }
    GC_UNROOT(n + 1);
    return (Variant *)result;
}

/* ---- spec 063 (research R1): a handler takes its request's connection ---- */

static long sv_taken = -1; /* the std.tcp id of the connection the running handler took, or -1 */
static long sv_taken_kind; /* 1 an event stream, 2 a WebSocket */
long sv_handler_failed;    /* set when a handler call stops with a runtime error (rt_serve_call_n) */

/* In this process (serve): the descriptor of the request being handled, its slot freed without closing
 * it; -1 with *why when there is none or it cannot be taken. */
static long sv_take_here(char **why)
{
    if (sv_conn < 0 || sv_conns[sv_conn].state != C_HANDLING || sv_taken >= 0) {
        *why = "no connection";
        return -1;
    }
    Conn *c = &sv_conns[sv_conn];
    if (c->extra > 0) {
        *why = "bytes after the request";
        return -1;
    }
    long fd = c->fd;
    *c = (Conn){.fd = -1, .state = C_FREE};
    sv_conn = -1;
    return fd;
}

/* Server side of serve_workers: the descriptor of connection conn for a worker, its slot freed (the
 * parent's copy is closed by the caller once sent); -1 with *why. */
long sv_give(long conn, char **why)
{
    if (conn < 0 || conn >= CONN_MAX || sv_conns[conn].state != C_HANDLING) {
        *why = "no connection";
        return -1;
    }
    Conn *c = &sv_conns[conn];
    if (c->extra > 0) {
        *why = "bytes after the request";
        return -1;
    }
    long fd = c->fd;
    *c = (Conn){.fd = -1, .state = C_FREE};
    return fd;
}

/* A descriptor sv_give handed out goes back into its slot (the table refused to hold it). */
void sv_take_back(long conn, long fd)
{
    sv_conns[conn] = (Conn){.fd = fd, .state = C_HANDLING};
}

/* result[int]: the connection of the request being handled, moved into this process's std.tcp table
 * (kind 1 an event stream, 2 a WebSocket; max_open the route's bound, 0: half the workers). Errors:
 * "busy" (the bound is reached), "no connection" (outside a serving handler, or taken already), "bytes
 * after the request", "too many connections". Recorded as a serve_take event; a replay takes no
 * descriptor. */
/* R0007 in a concurrent_map task: the request's connection and the server's streams are the handler's
 * process's. A task asked the server through a pipe that was not the server's, and waited for good
 * (serve_workers), or published to nothing (serve) (bug sweep 2, finding 33). */
static void sv_not_in_task(void)
{
    if (task_depth > task_top_depth)
        rt_raise_c("R0007", "Taking the request's connection, holding it as a stream and publishing are the handler's "
                            "own: do them outside concurrent_map.", (Node *)cur_node);
}

Variant *rt_serve_take(long kind, long max_open)
{
    sv_not_in_task();
    Str *name = str_from_cstr("request");
    GC_ROOT(&name);
    Variant *r;
    if (rcd_mode == 2) {
        Event *ev = rp_take(EVK_SERVE_TAKE, name);
        if (ev->result != EVR_OK) {
            r = make_result(1, (long)ev->value.s);
        } else {
            long id = tcp_adopt(-1, "request");
            sv_taken = id;
            sv_taken_kind = kind;
            r = id < 0 ? make_result(1, (long)str_from_cstr("too many connections")) : make_result(0, id);
        }
        GC_UNROOT(1);
        return r;
    }
    char *why = 0;
    long fd = sw_in_worker() ? sw_take(kind, max_open, &why) : sv_take_here(&why);
    long id = -1;
    if (fd >= 0) {
        id = tcp_adopt(fd, "request");
        if (id < 0) {
            sys_close((int)fd);
            why = "too many connections";
        }
    }
    if (id >= 0) {
        sv_taken = id;
        sv_taken_kind = kind;
        deadline_ms = 0; /* --timeout limits answering the request; a conversation is limited by its own time
                            limits, the client leaving, the route's bound and the server's stop */
        if (sw_in_worker()) {
            net_wake_set(sw_pair_fd(), 1); /* spec 063: the server's stop wakes the handler */
        } else {
            net_wake_set(sv_sig, 0);
            sv_gauge_set();
        }
        r = make_result(0, id);
    } else {
        r = make_result(1, (long)str_from_cstr(why));
    }
    if (rcd_mode == 1) {
        GC_ROOT(&r);
        rcd_event(EVK_SERVE_TAKE, name, id >= 0 ? EVR_OK : EVR_ERR, id >= 0 ? str_from_cstr("") : r->pay.s, 0);
        GC_UNROOT(1);
    }
    GC_UNROOT(1);
    return r;
}

/* Spec 063 (FR-015): the gauge http_conversations_open, set whenever the number held changes. */
void sv_gauge(long n)
{
    static const char key[] = "2\037http_conversations_open\037Conversations (event streams and WebSockets) being held open.\037\037\037";
    Str *k = str_new((char *)key, sizeof key - 1);
    double x = (double)n;
    long bits;
    mem_copy((char *)&bits, (char *)&x, 8);
    rt_metric(2, k, bits, (Node *)cur_node);
}

/* The gauge from what this process holds now: the conversation its handler took (serve), the workers
 * holding one (serve_workers' parent), and the held streams (spec 070). */
void sv_gauge_set(void)
{
    sv_gauge((sv_taken >= 0) + sw_talking() + held_count());
}

/* ---- spec 070: streams the server holds (src/held.c) ---- */

/* The first line of s from *at as a number (digits only); *at moves past its line end. */
static long hold_number(Str *s, long *at)
{
    long n = 0;
    while (*at < s->len && s->data[*at] != '\n') n = n * 10 + s->data[(*at)++] - '0';
    (*at)++;
    return n;
}

/* The topics of a subscribe's spec (what follows its three lines). */
static Str *hold_topics(Str *spec)
{
    long at = 0;
    for (int k = 0; k < 3; k++) {
        while (at < spec->len && spec->data[at] != '\n') at++;
        at++;
    }
    return at <= spec->len ? str_new(spec->data + at, spec->len - at) : str_new("", 0);
}

/* Subscribe in this process (research R8): the connection of the request `serve` is handling becomes a
 * held stream. spec: "bound\nevents\nlabel\n" and then the topics, each followed by "\n".
 * ponytail: under `serve` the streams are written to only between requests and by the handler's own
 * publishes; serve_workers looks after them all the time. */
static char *hold_here(Str *spec, Str *first)
{
    char *why = 0;
    if (sv_conn < 0 || sv_conns[sv_conn].state != C_HANDLING || sv_taken >= 0) return "no connection";
    Conn *c = &sv_conns[sv_conn];
    if (c->extra > 0) return "bytes after the request";
    if (sv_no_keep) return "busy"; /* the server is stopping */
    if (!sv_hold_fd(c->fd, spec, first, &why)) return why;
    *c = (Conn){.fd = -1, .state = C_FREE};
    sv_conn = -1;
    return 0;
}

/* fd becomes a held stream as spec says (see hold_here); 0 with *why when the table refuses it. */
int sv_hold_fd(long fd, Str *spec, Str *first, char **why)
{
    long at = 0;
    long bound = hold_number(spec, &at), events = hold_number(spec, &at), start = at;
    while (at < spec->len && spec->data[at] != '\n') at++;
    if (at >= spec->len) {
        *why = "no connection";
        return 0;
    }
    GC_ROOT(&spec);
    GC_ROOT(&first);
    Str *label = str_new(spec->data + start, at - start);
    GC_ROOT(&label);
    Str *topics = str_new(spec->data + at + 1, spec->len - at - 1);
    int ok = held_add(fd, 1, bound, label, topics, first, events, why) >= 0;
    GC_UNROOT(3);
    return ok;
}

/* result[str], __serve_hold(op, a, b). 1: subscribe the request being handled (a: see hold_here; b: the
 * head and the first events); ok("") or err: "busy", "bytes after the request", "no connection".
 * 2: publish b (one event's text) to topic a; ok(the count as text). 3, 4: under `vo test`, what the
 * test subscribed, and what it published to topic a (research R9). Subscribe and publish are recorded;
 * a replay holds nothing and gives the recorded answers. */
/* Spec 071: __serve_hold ops 5 to 15 (held conversations): under `vo test` with no server the registry;
 * outside a server nothing is held (5: no connection; 6, 8 to 10: gone; 7: 0; 11 to 15: nothing). */
static Variant *held_ws_op_now(long op, Str *a, Str *b, int testing);

/* Recorded and replayed as research R10 says: a hold's id or refusal (held_accept), an operation's answer
 * (held_op); a replay holds nothing and gives the recorded answers. */
static Variant *held_ws_op(long op, Str *a, Str *b, int testing)
{
    static const char *const names[] = {"hold", "send", "publish", "join", "leave", "close"};
    static const char *const room_names[] = {"open", "join_room", "leave_room", "close_room", "tick"}; /* spec 073 */
    if (testing || (op > 10 && op < 16) || op > 20) return held_ws_op_now(op, a, b, testing);
    long kind = op == 5 ? EVK_HELD_ACCEPT : EVK_HELD_OP;
    Str *name = str_from_cstr(op == 5 ? "request" : op >= 16 ? (char *)room_names[op - 16] : (char *)names[op - 5]);
    GC_ROOT(&name);
    Variant *r;
    if (rcd_mode == 2) {
        Event *ev = rp_take(kind, name);
        r = make_result(ev->result != EVR_OK, (long)ev->value.s);
    } else {
        r = held_ws_op_now(op, a, b, testing);
        if (rcd_mode == 1) rcd_event(kind, name, r->tag ? EVR_ERR : EVR_OK, r->pay.s, 0);
    }
    GC_UNROOT(1);
    return r;
}

static Variant *held_ws_op_now(long op, Str *a, Str *b, int testing)
{
    if (testing) {
        int bad = 0;
        Str *r = held_ws_test_op(op, a, b, &bad);
        return make_result(bad, (long)r);
    }
    if (sw_in_worker() && (op <= 10 || (op >= 16 && op <= 20))) { /* a worker or the background process asks the server */
        if (op == 5) {
            char *why = 0;
            long id = 0;
            if (!sw_hold_ws_ask(a, b, &id, &why)) return make_result(1, (long)str_from_cstr(why));
            return make_result(0, (long)int_to_str(id));
        }
        int bad = 0;
        Str *r = sw_held_op(op, a, b, &bad);
        return make_result(bad, (long)r);
    }
    if (op == 5) return make_result(1, (long)str_from_cstr("no connection"));
    if (op == 7) return make_result(0, (long)str_from_cstr("0"));
    return make_result(0, (long)(op <= 10 || (op >= 16 && op <= 20) ? str_from_cstr("gone") : str_new("", 0)));
}

Variant *rt_serve_hold(long op, Str *a, Str *b)
{
    if ((op >= 1 && op <= 2) || (op >= 5 && op <= 10) || (op >= 16 && op <= 20)) sv_not_in_task();
    GC_ROOT(&a);
    GC_ROOT(&b);
    Variant *r = 0;
    GC_ROOT(&r);
    int testing = held_in_test && sv_sig < 0 && !sw_in_worker(); /* a test's own process, no server */
    if (op >= 5) { /* spec 071: held conversations */
        r = held_ws_op(op, a, b, testing);
        GC_UNROOT(3);
        return r;
    }
    if (op == 3 || op == 4) {
        r = make_result(0, (long)(!testing ? str_new("", 0) : op == 3 ? held_test_subscribed() : held_test_published(a)));
    } else if (rcd_mode == 2 && !testing) {
        Event *ev = rp_take(op == 1 ? EVK_SERVE_HOLD : EVK_SERVE_PUBLISH, op == 1 ? str_from_cstr("request") : a);
        r = make_result(ev->result != EVR_OK, (long)ev->value.s);
    } else {
        if (op == 1) {
            char *why = 0;
            if (sw_in_worker()) {
                sw_hold_ask(a, b, &why);
            } else if (testing) {
                Str *topics = hold_topics(a);
                GC_ROOT(&topics);
                held_test_add(topics, rt_http_part(b, 1));
                GC_UNROOT(1);
            } else {
                why = hold_here(a, b);
            }
            r = make_result(why != 0, (long)str_from_cstr(why ? why : ""));
        } else {
            long n = sw_in_worker() ? sw_publish(a, b) : testing ? held_test_publish(a, b) : sv_sig >= 0 && !sv_no_keep ? held_publish(a, b) : 0;
            r = make_result(0, (long)int_to_str(n));
        }
        if (rcd_mode == 1 && !testing) rcd_event(op == 1 ? EVK_SERVE_HOLD : EVK_SERVE_PUBLISH, op == 1 ? str_from_cstr("request") : a, r->tag ? EVR_ERR : EVR_OK, r->pay.s, 0);
    }
    GC_UNROOT(3);
    return r;
}

/* The handler returned (or failed): a connection it took and left open is closed (research R1). */
void sv_take_end(void)
{
    long taken = sv_taken;
    if (taken >= 0) tcp_finish(taken, sv_taken_kind, (int)sv_handler_failed);
    sv_taken = -1;
    if (taken >= 0 && !sw_in_worker() && rcd_mode != 2) sv_gauge_set();
    net_wake_set(-1, 0);
    sv_handler_failed = 0;
}
