/* Held event streams (spec 070): connections the serving process keeps after a handler subscribed them
 * to topics. A publish appends the event to every stream that has the topic. Used by serve and by
 * serve_workers' parent through the same functions; sv_round (serve.c) calls held_service and held_tick.
 *
 * The table is parallel static arrays (research R4: no static buffer over 64 KiB; pointers in arrays of
 * their own, which the collector scans as globals). A row is free when its descriptor is -1.
 * ponytail: HELD_MAX streams per server; a table that grows when one process must hold more.
 * ponytail: a publish scans every row and compares names; an index by topic when a server holds more
 * streams or publishes more than about 10,000 times a second. */
#include "vo.h"

#define HELD_QUEUE (1L << 20) /* bytes waiting for one stream: over it, the stream is dropped */
#define COMMENT_MS 25000      /* a stream sent nothing for this long gets a comment line */
#define WAIT_MS 30000         /* a client that took nothing for this long is dropped */
#define MSG_DONTWAIT 0x40
#define MSG_NOSIGNAL 0x4000
#define E_INTR 4
#define E_AGAIN 11
#define EPOLL_CLOEXEC 0x80000
#define EPOLL_CTL_ADD 1
#define EPOLL_CTL_DEL 2
#define EPOLL_CTL_MOD 3
#define EPOLLIN 1
#define EPOLLOUT 4
#define EPOLLERR 8
#define EPOLLHUP 16
#define EPOLLRDHUP 0x2000

typedef struct EpollEvent {
    unsigned int events;
    unsigned long data;
}
#ifdef __x86_64__
__attribute__((packed))
#endif
EpollEvent;

/* Shared with held_ws.c (spec 071), whose rows are conversations (kind 2). A row is free while its kind
 * is 0; a conversation's row stays taken after its descriptor is closed (-1) until the program heard of
 * its end (held_ws.c, research R6). */
int h_fd[HELD_MAX];
char h_kind[HELD_MAX];    /* 0 free, 1 a stream, 2 a conversation */
char h_reading[HELD_MAX]; /* a conversation whose client is read (EPOLLIN asked for) */
Str *h_topics[HELD_MAX];  /* the names, each followed by "\n" */
Str *h_label[HELD_MAX];   /* the subscribing (or accepting) request's id */
static SB *h_out[HELD_MAX]; /* what waits to be written, or 0 */
static long h_off[HELD_MAX]; /* how much of h_out is written */
long h_started[HELD_MAX], h_written[HELD_MAX];
static long h_events[HELD_MAX];
long h_waiting[HELD_MAX]; /* since when h_out waits (EPOLLOUT is asked for), or 0 */
static long h_kinds[3];    /* rows in use of each kind */
static long h_bytes;             /* what all h_out hold (their capacity): at most a quarter of the memory limit */
static long h_hi;                /* rows 0 .. h_hi-1 may be in use */
static long h_n;                 /* rows in use */
static long h_limit = HELD_MAX;  /* what the descriptor limit allows (held_init) */
static int h_ep = -1;
static int h_ready; /* the table was initialised */
static long h_ticked;

/* Row i's buffer becomes o (or 0), and h_bytes follows. */
static void held_set_out(long i, SB *o)
{
    h_bytes += (o ? o->cap : 0) - (h_out[i] ? h_out[i]->cap : 0);
    h_out[i] = o;
}

/* Before the first stream is held. Research R6: held streams need descriptors, so this process's soft
 * limit goes up to the hard one (the workers, forked before, and what they start keep theirs), and the
 * table holds no more than that leaves for everything else. */
static void held_init(void)
{
    if (h_ready) return;
    h_ready = 1;
    for (long i = 0; i < HELD_MAX; i++) h_fd[i] = -1;
    unsigned long lim[2] = {0, 0};
    if (vo_syscall4(SYS_prlimit64, 0, 7 /* RLIMIT_NOFILE */, 0, (long)lim) == 0) {
        if (lim[0] < lim[1]) {
            lim[0] = lim[1];
            vo_syscall4(SYS_prlimit64, 0, 7, (long)lim, 0);
        }
        long n = lim[0] > 1UL << 20 ? 1L << 20 : (long)lim[0];
        h_limit = n - 512 < 16 ? 16 : n - 512 > HELD_MAX ? HELD_MAX : n - 512;
    }
}

long held_count(void)
{
    return h_n;
}

/* The descriptor sv_round polls for the held streams, or -1 while none is held. */
long held_poll_fd(void)
{
    return h_n ? h_ep : -1;
}

void held_ctl(long op, long i, int out)
{
    /* (a conversation not read is not asked for its hang-up either: nothing would clear it, so epoll
     * would answer at once forever; the hang-up is read once reading resumes) */
    long hup = h_kind[i] == 2 && !h_reading[i] ? 0 : EPOLLRDHUP;
    EpollEvent e = {hup | (h_reading[i] ? EPOLLIN : 0) | (out ? EPOLLOUT : 0), (unsigned long)i};
    vo_syscall4(SYS_epoll_ctl, h_ep, op, h_fd[i], (long)&e);
}

/* Row i's descriptor is closed and what waits for it let go; the row stays taken. */
void held_close_row(long i)
{
    if (h_fd[i] < 0) return;
    vo_syscall4(SYS_epoll_ctl, h_ep, EPOLL_CTL_DEL, h_fd[i], 0);
    sys_close(h_fd[i]);
    h_fd[i] = -1;
    held_set_out(i, 0);
    h_off[i] = h_waiting[i] = 0;
    h_reading[i] = 0;
}

/* Row i is free (its descriptor closed before). */
void held_free_row(long i)
{
    held_close_row(i);
    h_kinds[(int)h_kind[i]]--;
    h_kind[i] = 0;
    h_topics[i] = h_label[i] = 0;
    h_n--;
    while (h_hi > 0 && !h_kind[h_hi - 1]) h_hi--;
    sv_gauge_set();
}

/* The row ends: a stream with one log record (R12), its descriptor closed and its row free; a
 * conversation as held_ws.c ends it. */
void held_drop(long i, char *why)
{
    if (h_kind[i] == 2) {
        hw_drop(i, why);
        return;
    }
    long now = sys_clock_ms();
    Str *label = h_label[i];
    GC_ROOT(&label);
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_cstr(sb, "\"request_id\":");
    json_str_into(sb, label);
    sb_cstr(sb, ",\"ms\":");
    int_to_dec(sb, now - h_started[i]);
    sb_cstr(sb, ",\"events\":");
    int_to_dec(sb, h_events[i]);
    sb_cstr(sb, ",\"end\":\"");
    sb_cstr(sb, why);
    sb_byte(sb, '"');
    Str *fields = sb_finish(sb);
    GC_ROOT(&fields);
    held_free_row(i);
    rt_log_no_request = 1; /* (under `serve` a handler's publish may be running: the id is the stream's) */
    rt_log_write(1, str_from_cstr("\"stream_ended\""), fields);
    rt_log_no_request = 0;
    GC_UNROOT(3);
}

/* Writes what waits for row i as far as the socket takes it; 0 when the row was dropped. */
int held_flush(long i)
{
    SB *o = h_out[i];
    while (o && h_off[i] < o->len) {
        long w = vo_syscall6(SYS_sendto, h_fd[i], (long)(o->ptr + h_off[i]), o->len - h_off[i], MSG_NOSIGNAL | MSG_DONTWAIT, 0, 0);
        if (w == -E_INTR) continue;
        if (w == -E_AGAIN) {
            if (!h_waiting[i]) {
                h_waiting[i] = sys_clock_ms();
                held_ctl(EPOLL_CTL_MOD, i, 1);
            }
            return 1;
        }
        if (w <= 0) {
            held_drop(i, "client_gone");
            return 0;
        }
        h_off[i] += w;
        h_written[i] = sys_clock_ms();
        h_waiting[i] = h_waiting[i] ? h_written[i] : 0; /* it reads: the 30 s start again */
    }
    if (o) {
        held_set_out(i, 0);
        h_off[i] = 0;
        if (h_waiting[i]) held_ctl(EPOLL_CTL_MOD, i, 0);
        h_waiting[i] = 0;
    }
    return 1;
}

/* text[at..] goes to row i: written at once when nothing waits and the socket takes it, else queued.
 * 0 when the row was dropped (the client has gone, or more than HELD_QUEUE waits). */
int held_send(long i, Str *text, long at)
{
    if (h_fd[i] < 0) return 0;
    long n = text->len - at;
    if (!h_out[i]) {
        while (n > 0) {
            long w = vo_syscall6(SYS_sendto, h_fd[i], (long)(text->data + at), n, MSG_NOSIGNAL | MSG_DONTWAIT, 0, 0);
            if (w == -E_INTR) continue;
            if (w == -E_AGAIN) break;
            if (w <= 0) {
                held_drop(i, "client_gone");
                return 0;
            }
            at += w;
            n -= w;
            h_written[i] = sys_clock_ms();
        }
        if (!n) return 1;
    }
    long waits = h_out[i] ? h_out[i]->len - h_off[i] : 0;
    /* One stream may queue HELD_QUEUE; all of them together a quarter of the memory limit, so clients
       that do not read are dropped where they used to end the server with R0006 (bug sweep 2,
       finding 13). */
    if (waits + n > HELD_QUEUE || h_bytes + n > gc_limit / 4) {
        held_drop(i, "not_reading");
        return 0;
    }
    GC_ROOT(&text);
    SB *o = h_out[i];
    if (!o || h_off[i] > o->len / 2) { /* a new buffer with what still waits: the written part is let go */
        o = sb_new();
        GC_ROOT(&o);
        if (waits) sb_bytes(o, h_out[i]->ptr + h_off[i], waits);
        held_set_out(i, o);
        h_off[i] = 0;
        GC_UNROOT(1);
    }
    long cap = o->cap;
    sb_bytes(o, text->data + at, n); /* appended in place: a publish no longer copies the whole queue */
    h_bytes += o->cap - cap;
    GC_UNROOT(1);
    return held_flush(i);
}

/* Holds fd as a row of kind 1 (a stream) or 2 (a conversation): topics is the names, each followed by
 * "\n"; first (a stream's head and first events, `events` of them; a conversation's 101 answer and first
 * frames) is sent or queued. The row, or -1 with *why ("busy") when the kind's bound or the table is full;
 * then fd is the caller's still. */
long held_add(long fd, int kind, long bound, Str *label, Str *topics, Str *first, long events, char **why)
{
    GC_ROOT(&label); /* (the tables are made at the first call: a collection there freed what is sent below) */
    GC_ROOT(&topics);
    GC_ROOT(&first);
    held_init();
    GC_UNROOT(3);
    if (bound > h_limit) bound = h_limit;
    if (h_kinds[kind] >= bound || h_n >= h_limit) {
        *why = "busy";
        return -1;
    }
    if (h_ep < 0) h_ep = (int)vo_syscall1(SYS_epoll_create1, EPOLL_CLOEXEC);
    long i = 0;
    while (i < HELD_MAX && h_kind[i]) i++;
    if (h_ep < 0 || i == HELD_MAX) {
        *why = "busy";
        return -1;
    }
    h_fd[i] = (int)fd;
    h_reading[i] = kind == 2;
    EpollEvent e = {EPOLLRDHUP | (kind == 2 ? EPOLLIN : 0), (unsigned long)i};
    if (vo_syscall4(SYS_epoll_ctl, h_ep, EPOLL_CTL_ADD, fd, (long)&e) < 0) {
        h_fd[i] = -1;
        h_reading[i] = 0;
        *why = "busy";
        return -1;
    }
    h_kind[i] = (char)kind;
    h_kinds[kind]++;
    h_topics[i] = topics;
    h_label[i] = label;
    h_out[i] = 0;
    h_off[i] = h_waiting[i] = 0;
    h_started[i] = h_written[i] = sys_clock_ms();
    h_events[i] = events;
    if (i >= h_hi) h_hi = i + 1;
    h_n++;
    GC_ROOT(&first); /* (the gauge allocates too) */
    sv_gauge_set();
    held_send(i, first, 0);
    GC_UNROOT(1);
    return i;
}

/* 1 when topics (names each followed by "\n") has the name t. */
static int held_has(Str *topics, Str *t)
{
    for (long at = 0; at < topics->len;) {
        long end = at;
        while (topics->data[end] != '\n') end++;
        if (end - at == t->len && mem_eq(topics->data + at, t->data, t->len)) return 1;
        at = end + 1;
    }
    return 0;
}

/* text (one event as the stream carries it) to every stream that holds topic; how many that was. */
long held_publish(Str *topic, Str *text)
{
    long n = 0;
    GC_ROOT(&topic);
    GC_ROOT(&text);
    for (long i = 0; i < h_hi; i++) {
        if (h_kind[i] != 1 || h_fd[i] < 0 || !held_has(h_topics[i], topic)) continue;
        n++;
        h_events[i]++;
        held_send(i, text, 0);
    }
    GC_UNROOT(2);
    return n;
}

/* The epoll descriptor is readable: clients that left are dropped, queues are written on. A few batches a
 * round: rows that stay readable (a flood of pongs) must not keep the server from everything else, and
 * what is left is reported again. */
void held_service(void)
{
    EpollEvent ev[64];
    for (int pass = 0; pass < 4; pass++) {
        long n = vo_syscall6(SYS_epoll_pwait, h_ep, (long)ev, 64, 0, 0, 8);
        if (n <= 0) return;
        for (long k = 0; k < n; k++) {
            long i = (long)ev[k].data;
            if (i < 0 || i >= HELD_MAX || h_fd[i] < 0) continue;
            if (h_kind[i] == 2) { /* spec 071: a conversation is read too */
                if (ev[k].events & (EPOLLIN | EPOLLRDHUP | EPOLLHUP | EPOLLERR)) hw_readable(i, ev[k].events & (EPOLLHUP | EPOLLERR));
                if (h_fd[i] >= 0 && (ev[k].events & EPOLLOUT)) held_flush(i);
                continue;
            }
            if (ev[k].events & (EPOLLRDHUP | EPOLLHUP | EPOLLERR)) held_drop(i, "client_gone");
            else if (ev[k].events & EPOLLOUT) held_flush(i);
        }
        if (n < 64) return;
    }
}

/* Once a second (R5): a comment for a stream sent nothing for 25 s; a client that took nothing for
 * 30 s is dropped. */
void held_tick(long now)
{
    if (!h_n || now - h_ticked < 1000) return;
    h_ticked = now;
    Str *comment = 0;
    GC_ROOT(&comment);
    for (long i = 0; i < h_hi; i++) {
        if (h_fd[i] < 0) continue;
        if (h_waiting[i] && now - h_waiting[i] >= WAIT_MS) {
            held_drop(i, "not_reading");
        } else if (h_kind[i] == 2) {
            hw_tick(i, now); /* spec 071: pings, silence, the closing exchange (also while output waits) */
        } else if (!h_waiting[i] && now - h_written[i] >= COMMENT_MS) {
            if (!comment) comment = str_from_cstr(":\n");
            held_send(i, comment, 0);
        }
    }
    GC_UNROOT(1);
}

/* Every stream ends (the server stops). Conversations are closed with 1001: with cleanup (spec 072, a
 * teardown was given) each gets its end call (stopping), else none (spec 071). */
void held_close_all(char *why, int cleanup)
{
    for (long i = 0; i < h_hi; i++) {
        if (h_kind[i] == 2) {
            if (cleanup && !hw_in_room[i]) hw_stop_ending(i);
            else hw_stop(i); /* (spec 073: a room's members get no end call: the room's closing stands for them) */
        } else if (h_kind[i]) {
            held_drop(i, why);
        }
    }
}

/* In a forked child: its copies of the held descriptors are closed, the parent's untouched (R6). */
void held_child_close(void)
{
    for (long i = 0; i < h_hi; i++) {
        if (h_fd[i] >= 0) sys_close(h_fd[i]);
        h_fd[i] = -1;
        h_kind[i] = 0;
    }
    if (h_ep >= 0) sys_close(h_ep);
    h_ep = -1;
    h_n = h_hi = 0;
    h_kinds[1] = h_kinds[2] = 0;
    h_ready = 0;
}

/* ---- the test registry (R9): under `vo test`, outside a server ---- */

static SB *ht_subs; /* per subscribe: the number of topics, the topics, the length of the first text, the text */
static SB *ht_pubs; /* per publish: the topic, the length of the text (each a line), the text */
int held_in_test;   /* 1 from the first test's start on */
int held_stopping_scripted; /* spec 072: what stopping() answers in this test */

void held_test_reset(void)
{
    held_in_test = 1;
    held_stopping_scripted = 0;
    ht_subs = ht_pubs = 0;
    held_ws_test_reset(); /* spec 071 */
}

void held_line(SB *sb, long n)
{
    int_to_dec(sb, n);
    sb_byte(sb, '\n');
}

void held_test_add(Str *topics, Str *first)
{
    GC_ROOT(&topics);
    GC_ROOT(&first);
    if (!ht_subs) ht_subs = sb_new();
    long count = 0;
    for (long i = 0; i < topics->len; i++) count += topics->data[i] == '\n';
    held_line(ht_subs, count);
    sb_str(ht_subs, topics);
    held_line(ht_subs, first->len);
    sb_str(ht_subs, first);
    GC_UNROOT(2);
}

/* Remembers the publish; how many of the test's subscribes name the topic. */
long held_test_publish(Str *topic, Str *text)
{
    GC_ROOT(&topic);
    GC_ROOT(&text);
    if (!ht_pubs) ht_pubs = sb_new();
    sb_str(ht_pubs, topic);
    sb_byte(ht_pubs, '\n');
    held_line(ht_pubs, text->len);
    sb_str(ht_pubs, text);
    long n = 0, at = 0;
    SB *s = ht_subs;
    while (s && at < s->len) { /* each subscribe's topic lines */
        long count = 0, hit = 0, len = 0;
        for (; s->ptr[at] != '\n'; at++) count = count * 10 + s->ptr[at] - '0';
        at++;
        for (long k = 0; k < count; k++) {
            long end = at;
            while (s->ptr[end] != '\n') end++;
            hit |= end - at == topic->len && mem_eq(s->ptr + at, topic->data, topic->len);
            at = end + 1;
        }
        for (; s->ptr[at] != '\n'; at++) len = len * 10 + s->ptr[at] - '0';
        at += 1 + len;
        n += hit;
    }
    GC_UNROOT(2);
    return n;
}

Str *held_test_subscribed(void)
{
    return ht_subs ? str_new(ht_subs->ptr, ht_subs->len) : str_new("", 0);
}

/* The texts published to topic, one after the other. */
Str *held_test_published(Str *topic)
{
    GC_ROOT(&topic);
    SB *out = sb_new();
    GC_ROOT(&out);
    SB *p = ht_pubs;
    for (long at = 0; p && at < p->len;) {
        long end = at, len = 0;
        while (p->ptr[end] != '\n') end++;
        int hit = end - at == topic->len && mem_eq(p->ptr + at, topic->data, topic->len);
        for (at = end + 1; p->ptr[at] != '\n'; at++) len = len * 10 + p->ptr[at] - '0';
        at++;
        if (hit) sb_bytes(out, p->ptr + at, len);
        at += len;
    }
    Str *r = sb_finish(out);
    GC_UNROOT(2);
    return r;
}
