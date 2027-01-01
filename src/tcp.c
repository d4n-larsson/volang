/* std.tcp (spec 039): connections and listeners behind the two primitives `__tcp` and `__tcp_io`.
 * A vo value holds only an id into the table here (slot + 256 * generation), so a value kept after
 * close never reaches the connection that reuses its slot. The table and every read buffer are
 * mapped, not static and not in the collected heap: the collector never scans or moves them, and a
 * task (a fork) gets its copy with everything else. Sockets, name lookup and waiting are std.http's
 * (net.c), TLS sessions are tls.c's. An error is the text `KIND: reason`; std/tcp.vo turns the kind
 * into its variant.
 * Recording (research R6) happens where the program waits for the outside: how a connection opened,
 * each piece received, each failed write. In a replay an entry has no socket and its buffer is
 * filled from the recorded pieces, so the three reads are the same code in both modes.
 * ponytail: IPv4 and the first address of a name, as net.c; one accepted connection per call. */
#include "vo.h"

#define TCP_MAX 256
#define READ_MAX (16L << 20)
#define PIECE 65536L
#define HELD 65536L /* spec 130: what a write before the handshake finished may leave to be sent */
#define MS_MAX 600000L
#define POLLIN 1
#define POLLOUT 4
#define E_AGAIN 11
#define E_PIPE 32
#define E_ADDRINUSE 98
#define E_CONNRESET 104
#define E_ACCES 13
#define MSG_NOSIGNAL 0x4000
#define SOCK_FLAGS 0x80800 /* SOCK_NONBLOCK | SOCK_CLOEXEC */

enum { K_FREE, K_CONN, K_LISTEN, K_UDP /* spec 132 */ };
enum { OP_CONNECT = 1, OP_CONNECT_TLS, OP_LISTEN, OP_ACCEPT, OP_START_TLS, OP_CLOSE, OP_PORT, OP_CLOSE_LISTENER, OP_CONNECT_PINNED,
       OP_UDP_OPEN, OP_UDP_LOCAL, OP_UDP_CLOSE, OP_UDP_NET /* spec 132 */, OP_START_PINNED, OP_SERVE_TLS /* spec 133 */,
       OP_FETCH, OP_UNTIL, OP_MONOTONIC, OP_SECRET_NAME /* spec 153 */ };
enum { IO_READ = 1, IO_EXACT, IO_UNTIL, IO_WRITE, IO_PEER, IO_SEND_LIVE, IO_SOME /* spec 164 */ };

typedef struct Entry {
    int kind;
    int gen;      /* part of the id; incremented at close */
    long fd;      /* -1 in a replay */
    long effect;  /* EF_NET or EF_SERVE: what it was opened under, checked on every use */
    int accepted; /* from accept: no start_tls */
    long tls_pair; /* spec 083: a listener on a tls() address: its pair's number + 1 (0: plain) */
    int is_tls;
    int taken;    /* spec 063: a connection a serving handler took: every send's outcome is recorded */
    int eof;      /* the peer closed; buffered bytes may remain */
    long until;   /* spec 153: the time when every wait and read ends (0: none), beside each call's limit */
    int starved;  /* spec 121: a read failed with these unread bytes, and none came since: wait waits for more */
    int tls_server;  /* accepted on a TLS listener, or serve_tls (spec 133): the server side */
    int handshaking; /* spec 129: accepted on a TLS listener, its handshake not finished yet; spec 130: or dialed pinned */
    char *held;      /* spec 130: mapped (HELD bytes); what was written before the handshake finished */
    long held_len;
    long port;    /* a listener's port; the port a connection was made to */
    void *tls;    /* the session (0 in a replay) */
    char *buf;    /* mapped; unread bytes are buf[pos..len) */
    long pos, len, cap;
    char label[280]; /* "host:port" of the peer, or the listener's address: the name in recordings */
    long serial;     /* tcp_serial when it was opened (tcp_release_since) */
    Redact out_red, in_red; /* under vo test: what a recording keeps of its heads */
} Entry;

static long tcp_serial; /* entries opened so far */

typedef struct SockAddr {
    uint16_t family;
    uint8_t port[2];
    uint8_t addr[4];
    uint8_t zero[8];
} SockAddr;

static Entry *tab;

/* Spec 124: "a.b.c.d:port" of a sockaddr_in (as tcp_accept's peer; the server's request peer too). */
Str *peer_text(const char *addr)
{
    const SockAddr *sa = (const SockAddr *)addr;
    SB *sb = sb_new();
    for (int i = 0; i < 4; i++) {
        if (i) sb_byte(sb, '.');
        int_to_dec(sb, sa->addr[i]);
    }
    sb_byte(sb, ':');
    int_to_dec(sb, (long)sa->port[0] << 8 | sa->port[1]);
    return sb_finish(sb);
}

/* `KIND: reason` as an err result. */
static Variant *fail_s(char *kind, Str *reason)
{
    GC_ROOT(&reason);
    SB *sb = sb_new();
    sb_cstr(sb, kind);
    sb_cstr(sb, ": ");
    sb_str(sb, reason);
    GC_UNROOT(1);
    return make_result(1, (long)sb_finish(sb));
}

static Variant *fail(char *kind, char *reason)
{
    return fail_s(kind, str_from_cstr(reason));
}

static Variant *closed(void)
{
    return fail("closed", "the connection is closed");
}

static Entry *entry_of(long id, int kind)
{
    if (!tab || id < 0) return 0;
    Entry *e = &tab[id % TCP_MAX];
    return e->kind == kind && e->gen == id / TCP_MAX ? e : 0;
}

static long id_of(Entry *e)
{
    return (e - tab) + (long)e->gen * TCP_MAX;
}

/* A free entry made into one of kind, or 0 when all 256 are in use (or there is no memory). */
static Entry *entry_new(int kind, long fd, long effect, char *label, long n)
{
    if (!tab) {
        tab = (Entry *)map_private(TCP_MAX * (long)sizeof(Entry));
        if (!tab) return 0;
    }
    for (long i = 0; i < TCP_MAX; i++) {
        Entry *e = &tab[i];
        if (e->kind != K_FREE) continue;
        int gen = e->gen + 1;
        *e = (Entry){0};
        e->kind = kind;
        e->gen = gen;
        e->fd = fd;
        e->effect = effect;
        e->serial = ++tcp_serial;
        if (n > (long)sizeof e->label - 1) n = sizeof e->label - 1;
        mem_copy(e->label, label, n);
        return e;
    }
    return 0;
}

static void entry_free(Entry *e)
{
    if (e->tls) tls_close(e->tls, !e->eof);
    if (e->fd >= 0) sys_close((int)e->fd);
    if (e->buf) vo_syscall2(SYS_munmap, (long)e->buf, e->cap);
    if (e->held) vo_syscall2(SYS_munmap, (long)e->held, HELD);
    e->tls = 0;
    e->buf = 0;
    e->held = 0;
    e->held_len = 0;
    e->kind = K_FREE;
}

/* Spec 063 (research R1): a connection a serving handler took (fd -1 in a replay) as a std.tcp entry
 * opened under serve; its id, or -1 when all entries are in use. */
long tcp_adopt(long fd, char *label)
{
    Entry *e = entry_new(K_CONN, fd, EF_SERVE, label, cstr_len(label));
    if (!e) return -1;
    e->accepted = 1;
    e->taken = 1;
    return id_of(e);
}

/* The handler that took connection id returned (failed: it stopped with a runtime error): the entry is
 * closed if the program left it open, a WebSocket (kind 2) first getting a close with code 1011. */
void tcp_finish(long id, long kind, int failed)
{
    Entry *e = entry_of(id, K_CONN);
    if (!e) return;
    if (failed && kind == 2 && e->fd >= 0 && !e->eof) {
        static const char close_1011[4] = {(char)0x88, 2, 3, (char)0xF3};
        vo_syscall6(SYS_sendto, e->fd, (long)close_1011, 4, MSG_NOSIGNAL | 0x40 /* MSG_DONTWAIT */, 0, 0);
    }
    entry_free(e);
}

/* Spec 063: every connection and listener a test left open is closed when the test ends, as a
 * program's are closed by the system when it ends. */
void tcp_sweep(void)
{
    if (!tab) return;
    for (long i = 0; i < TCP_MAX; i++) {
        if (tab[i].kind != K_FREE) entry_free(&tab[i]);
        tab[i].gen = 0; /* a test's ids, which a UDP socket's name in its recording holds, start again */
    }
}

/* Where entries opened from now on start (tcp_release_since). */
long tcp_mark(void)
{
    return tcp_serial;
}

/* A serving handler's call ended with a runtime error: the connections and listeners it opened after
 * mark are closed, as nothing can close them later; one it took is tcp_finish's. Each used to keep a
 * socket and one of the 256 entries for the server's life (bug sweep 2, finding 15). */
void tcp_release_since(long mark)
{
    for (long i = 0; tab && i < TCP_MAX; i++)
        if (tab[i].kind != K_FREE && tab[i].serial > mark && !tab[i].taken) entry_free(&tab[i]);
}

static Str *label_of(Entry *e)
{
    return str_from_cstr(e->label);
}

/* Spec 097: the address the listener id was opened with (what the serve grant is checked against), or
 * 0 when id names no open listener; *tls: whether it listens on a tls() address. */
Str *tcp_listener_label(long id, int *tls)
{
    Entry *e = entry_of(id, K_LISTEN);
    if (!e) return 0;
    *tls = e->tls_pair != 0;
    return label_of(e);
}

/* Spec 097: the listener's socket for a server (-1 in a replay, or when id names none). The entry is
 * freed without closing it: to std.tcp the listener is closed from now on, and the server owns it. */
long tcp_listener_take(long id)
{
    Entry *e = entry_of(id, K_LISTEN);
    if (!e) return -1;
    long fd = e->fd;
    e->fd = -1;
    entry_free(e);
    return fd;
}

static long tcp_ms; /* the call's time limit: what std/tcp.vo set with `__http_timeout` just before
                       (builtins take three arguments), taken when the primitive is entered */

/* Starts the call's own time limit; 0 when it is out of range. Called after everything that can stop
 * the program (R0010), so a stopped call leaves no limit behind for the next test. */
static int limit_start(void)
{
    if (tcp_ms < 1 || tcp_ms > MS_MAX) return 0;
    net_capped = 0;
    net_cap_ms = rcd_mode == 2 ? 0 : sys_clock_ms() + tcp_ms;
    net_cap_len = tcp_ms;
    return 1;
}

static Variant *bad_limit(void)
{
    return fail("invalid", "the time limit must be 0 to 600000 ms");
}

/* Records an outcome under the entry's label (ok: the value; err: the error text), and returns r. */
static Variant *note(long kind, Str *name, Variant *r, Str *ok_value)
{
    if (rcd_mode != 1) return r;
    GC_ROOT(&r);
    GC_ROOT(&name);
    GC_ROOT(&ok_value);
    if (!ok_value) ok_value = str_from_cstr("");
    rcd_event(kind, name, r && r->tag ? EVR_ERR : EVR_OK, r && r->tag ? r->pay.s : ok_value, 0);
    GC_UNROOT(3);
    return r;
}

/* ---- receiving ---- */

/* Room for one more piece after the unread bytes; 0 when memory cannot be mapped. */
static int room(Entry *e, long need)
{
    if (e->cap - e->len >= need) return 1;
    long have = e->len - e->pos;
    if (e->pos && e->cap - have >= need) { /* slide the unread bytes to the start */
        for (long i = 0; i < have; i++) e->buf[i] = e->buf[e->pos + i];
        e->pos = 0;
        e->len = have;
        return 1;
    }
    long cap = e->cap ? e->cap * 2 : PIECE;
    while (cap - have < need) cap *= 2;
    char *b = map_private(cap);
    if (!b) return 0;
    mem_copy(b, e->buf + e->pos, have);
    if (e->buf) vo_syscall2(SYS_munmap, (long)e->buf, e->cap);
    e->buf = b;
    e->cap = cap;
    e->pos = 0;
    e->len = have;
    return 1;
}

/* Spec 129: a connection accepted on a TLS listener finishes its handshake in its first reads and writes,
 * within their limits, so a client that connects and sends nothing holds up no one else; spec 130: so does
 * a dialed pinned one. Without wait, it goes only as far as it can at once. 0 when it is done (or, without
 * wait, not done yet: handshaking says which); else the err (timed out; the handshake failed: then the
 * connection is closed, the stop). When it is done, what was written meanwhile is sent. */
static Variant *finish_handshake(Entry *e, int wait)
{
    for (;;) {
        Variant *err = 0;
        int ok = e->tls_server ? tls_server_step(e->tls) : tls_client_step(e->tls, &err);
        if (ok == 1) {
            tls_server_blocking(e->tls);
            e->handshaking = 0;
            if (!e->held) return 0;
            long w = tls_write(e->tls, e->held, e->held_len);
            vo_syscall2(SYS_munmap, (long)e->held, HELD);
            e->held = 0;
            e->held_len = 0;
            if (w == TLS_DEADLINE) rt_timeout((Node *)cur_node);
            if (!w) return 0;
            /* ponytail: the kept bytes may be partly sent, so the connection ends; HELD is small enough
               for a new connection's socket buffer that it never happens short of a broken peer */
            tls_close(e->tls, 0);
            e->tls = 0;
            e->eof = 1;
            return fail("closed", "the bytes written during the TLS handshake could not be sent");
        }
        if (ok < 0) {
            GC_ROOT(&err);
            tls_close(e->tls, 0);
            e->tls = 0;
            e->eof = 1;
            Variant *r = err ? fail_s("tls", err->pay.s) : fail("tls", "the TLS handshake with the client failed");
            GC_UNROOT(1);
            return r;
        }
        if (!wait) return 0;
        if (!net_wait(e->fd, tls_server_wants_write(e->tls) ? POLLOUT : POLLIN, -1) && net_capped)
            return net_stop_seen() ? fail("other", "the server is stopping")
                                   : fail("timed_out", "the TLS handshake did not finish within the time limit");
    }
}

/* Spec 130: keeps data, written before the handshake finished, to be sent when it does: 0, or the err. */
static Variant *hold(Entry *e, Str *data)
{
    if (!e->held && !(e->held = map_private(HELD))) return fail("other", "out of memory for the connection's buffer");
    mem_copy(e->held + e->held_len, data->data, data->len);
    e->held_len += data->len;
    return 0;
}

/* Waits for the peer once and appends what came to the buffer: 0, or the err result (timed out,
 * closed, other). The call's time limit is running. */
static Variant *receive(Entry *e)
{
    if (e->eof) return closed();
    Str *name = label_of(e);
    GC_ROOT(&name);
    Variant *r = 0;
    if (rcd_mode == 2) {
        Event *ev = rp_take(EVK_TCP_RECV, name);
        Str *v = ev->value.s;
        if (ev->result != EVR_OK) {
            if (v->len >= 6 && mem_eq(v->data, "closed", 6)) e->eof = 1;
            r = make_result(1, (long)v);
        } else if (!room(e, v->len)) {
            r = fail("other", "out of memory for the connection's buffer");
        } else {
            mem_copy(e->buf + e->len, v->data, v->len);
            e->len += v->len;
            e->starved = 0;
        }
        GC_UNROOT(1);
        return r;
    }
    if (!room(e, PIECE)) {
        GC_UNROOT(1);
        return fail("other", "out of memory for the connection's buffer");
    }
    if (e->until && sys_clock_ms() >= e->until) { /* spec 153: also of a peer that never makes us wait */
        r = note(EVK_TCP_RECV, name, fail("timed_out", "nothing arrived within the time limit"), 0);
        GC_UNROOT(1);
        return r;
    }
    long got;
    if (e->handshaking && (r = finish_handshake(e, 1))) {
        r = note(EVK_TCP_RECV, name, r, 0);
        GC_UNROOT(1);
        return r;
    }
    for (;;) {
        if (e->tls) {
            got = tls_read(e->tls, e->buf + e->len, PIECE);
            if (got == TLS_DEADLINE) rt_timeout((Node *)cur_node);
            break;
        }
        got = vo_syscall6(SYS_recvfrom, e->fd, (long)(e->buf + e->len), PIECE, 0, 0, 0);
        if (got != -E_AGAIN) break;
        if (!net_wait(e->fd, POLLIN, -1) && net_capped) break;
    }
    Str *piece = 0;
    GC_ROOT(&piece);
    if (net_capped && got <= 0) {
        r = net_stop_seen() ? fail("other", "the server is stopping") : fail("timed_out", "nothing arrived within the time limit");
    } else if (got == 0 || got == -E_CONNRESET || got == -E_PIPE) {
        e->eof = 1;
        r = fail("closed", "the peer closed the connection");
    } else if (got == TLS_TAMPERED) {
        r = fail("tls", "the connection was tampered with");
    } else if (got < 0) {
        r = fail("other", "the connection failed while reading");
    } else {
        if (rcd_mode == 1) piece = rt_redact_received(&e->in_red, str_new(e->buf + e->len, got)); /* (bug sweep 2, finding 20) */
        e->len += got;
        e->starved = 0;
    }
    r = note(EVK_TCP_RECV, name, r, piece);
    GC_UNROOT(2);
    return r;
}

/* Takes the first n unread bytes as the ok result. */
static Variant *take(Entry *e, long n)
{
    Str *out = str_new(e->buf + e->pos, n);
    e->pos += n;
    if (e->pos == e->len) e->pos = e->len = 0;
    return make_result(0, (long)out);
}

static Variant *read_some(Entry *e, long max)
{
    if (max < 1 || max > READ_MAX) return fail("invalid", "the size must be 1 to 16777216 bytes");
    if (e->len == e->pos) {
        Variant *r = receive(e);
        if (r) return r;
    }
    long have = e->len - e->pos;
    return take(e, have < max ? have : max);
}

static Variant *read_exact(Entry *e, long n)
{
    if (n < 1 || n > READ_MAX) return fail("invalid", "the size must be 1 to 16777216 bytes");
    while (e->len - e->pos < n) {
        Variant *r = receive(e);
        if (r) return r;
    }
    return take(e, n);
}

/* The bytes through the first delimiter d; too_large when max bytes (16 MiB when 0) hold none, or when
 * the delimiter ends past max (issue 1: std.http's head and framing lines are refused while they grow). */
static Variant *read_until(Entry *e, Str *d, long max)
{
    if (d->len < 1) return fail("invalid", "the delimiter is empty");
    if (max < 1 || max > READ_MAX) max = READ_MAX;
    GC_ROOT(&d);
    long looked = 0; /* unread bytes already known to hold no delimiter start */
    Variant *r = 0;
    for (;;) {
        long have = e->len - e->pos;
        char *p = e->buf + e->pos;
        for (; looked + d->len <= have; looked++)
            if (p[looked] == d->data[0] && mem_eq(p + looked, d->data, d->len)) break;
        if (looked + d->len <= have && looked + d->len <= max) {
            r = take(e, looked + d->len);
            break;
        }
        if (have >= max) {
            r = max == READ_MAX ? fail("too_large", "16 MiB arrived without the delimiter")
                                : fail("too_large", "the limit arrived without the delimiter");
            break;
        }
        r = receive(e);
        if (r) break;
    }
    GC_UNROOT(1);
    return r;
}

/* ---- sending ---- */

/* The err of a tls_write that answered w, or 0. */
static Variant *tls_sent(Entry *e, long w)
{
    if (w == TLS_DEADLINE) rt_timeout((Node *)cur_node);
    if (w == TLS_CAPPED) return fail("timed_out", "the peer did not take the bytes within the time limit");
    if (w == TLS_TAMPERED) return fail("tls", "the connection was tampered with");
    if (w != TLS_FAILED) return 0;
    e->eof = 1;
    return fail("closed", "the peer closed the connection");
}

static Variant *send_all(Entry *e, Str *data)
{
    Str *name = label_of(e);
    GC_ROOT(&name); /* (the replay's redaction allocates: bug sweep 2, finding 28) */
    GC_ROOT(&data);
    Variant *r = 0;
    if (rcd_mode == 2) {
        if (rt_testing()) { /* spec 054: a test's recording holds every send, compared with what is sent now */
            Event *ev = rp_take(EVK_TCP_SEND, name);
            if (ev->result != EVR_OK) {
                r = make_result(1, (long)ev->value.s);
            } else {
                if (!str_eq(ev->value.s, rt_redact_sent(&e->out_red, data))) rp_mismatch_sent(name, 0);
                r = make_result(0, (long)str_new("", 0));
            }
        } else if (e->taken) { /* spec 063: a handler's sends are all recorded (a stream only sends), taken in order */
            Event *ev = rp_take(EVK_TCP_SEND, name);
            r = ev->result != EVR_OK ? make_result(1, (long)ev->value.s) : make_result(0, (long)str_new("", 0));
        } else {
            Event *ev = rp_peek(EVK_TCP_SEND, name);
            r = ev ? make_result(1, (long)ev->value.s) : make_result(0, (long)str_new("", 0));
        }
        GC_UNROOT(2);
        return r;
    }
    out_flush(); /* spec 163: what was printed before is out before the peer can act on this */
    if (net_wake_check()) { /* spec 063: the server is stopping (only while a handler holds a conversation) */
        r = fail("other", "the server is stopping");
    } else if (e->eof) {
        r = fail("closed", "the peer closed the connection");
    } else if (e->handshaking && (r = finish_handshake(e, e->held_len + data->len > HELD))) {
        /* (the err is the send's) */
    } else if (e->handshaking) { /* spec 130: not done yet, and the bytes fit: kept, the write doesn't wait */
        r = hold(e, data);
    } else if (e->tls) {
        long w = tls_write(e->tls, data->data, data->len);
        r = tls_sent(e, w);
    } else {
        for (long sent = 0; sent < data->len && !r;) {
            long w = vo_syscall6(SYS_sendto, e->fd, (long)data->data + sent, data->len - sent, MSG_NOSIGNAL, 0, 0);
            if (w == -E_AGAIN) {
                if (!net_wait(e->fd, POLLOUT, -1) && net_capped)
                    r = net_stop_seen() ? fail("other", "the server is stopping")
                                        : fail("timed_out", "the peer did not take the bytes within the time limit");
            } else if (w == -E_PIPE || w == -E_CONNRESET) {
                e->eof = 1;
                r = fail("closed", "the peer closed the connection");
            } else if (w <= 0) {
                r = fail("other", "the connection failed while writing");
            } else {
                sent += w;
            }
        }
    }
    if (r) note(EVK_TCP_SEND, name, r, 0);
    else if (rt_testing()) note(EVK_TCP_SEND, name, 0, rt_redact_sent(&e->out_red, data)); /* spec 054: the bytes, for review and replay (063: redacted) */
    else if (e->taken) note(EVK_TCP_SEND, name, 0, 0); /* spec 063: that it went (not the bytes: a recording stays small) */
    GC_UNROOT(2);
    return r ? r : make_result(0, (long)str_new("", 0));
}

#define TLS_RECORD 16384L

/* Spec 164: sends what the connection takes now, or waits within the limit until it takes something: ok with
 * the count as digits, "0" when the limit passed first. Over TLS a record at most, begun only when the socket has
 * room; one that still gets stuck halfway ends the connection, as nothing else may be sent then. */
static Variant *send_some(Entry *e, Str *data)
{
    Str *name = label_of(e), *count = 0;
    Variant *r = 0;
    long n = 0;
    GC_ROOT(&name);
    GC_ROOT(&data);
    GC_ROOT(&count);
    if (rcd_mode == 2) {
        Event *ev = rp_take(EVK_TCP_SOME, name);
        Str *v = ev->value.s;
        if (ev->result != EVR_OK) {
            GC_UNROOT(3);
            return make_result(1, (long)v);
        }
        long end = 0;
        while (end < v->len && v->data[end] != '\n') end++;
        n = rp_number(v->data, end, data->len);
        count = str_new(v->data, end);
        if (end < v->len) { /* a test's recording: compared with what is sent now */
            Str *now = rt_redact_sent(&e->out_red, str_new(data->data, n));
            v = ev->value.s;
            if (now->len != v->len - end - 1 || !mem_eq(now->data, v->data + end + 1, now->len)) rp_mismatch_sent(name, 0);
        }
        GC_UNROOT(3);
        return make_result(0, (long)count);
    }
    out_flush(); /* as send_all */
    if (net_wake_check()) {
        r = fail("other", "the server is stopping");
    } else if (e->eof) {
        r = fail("closed", "the peer closed the connection");
    } else if (e->handshaking && (r = finish_handshake(e, e->held_len + data->len > HELD))) {
        /* (the err is the send's) */
    } else if (e->handshaking) {
        r = hold(e, data);
        n = data->len;
    }
    while (data->len && !n && !r) {
        long w = e->tls ? -E_AGAIN
                        : vo_syscall6(SYS_sendto, e->fd, (long)data->data, data->len, MSG_NOSIGNAL, 0, 0);
        if (w > 0) {
            n = w;
        } else if (w == -E_PIPE || w == -E_CONNRESET) {
            e->eof = 1;
            r = fail("closed", "the peer closed the connection");
        } else if (w != -E_AGAIN) {
            r = fail("other", "the connection failed while writing");
        } else if (!net_wait(e->fd, POLLOUT, -1)) {
            if (!net_capped) continue;
            if (net_stop_seen()) r = fail("other", "the server is stopping");
            break;
        } else if (e->tls) {
            n = data->len < TLS_RECORD ? data->len : TLS_RECORD;
            r = tls_sent(e, tls_write(e->tls, data->data, n));
            if (r) e->eof = 1;
        }
    }
    if (r) {
        note(EVK_TCP_SOME, name, r, 0);
    } else {
        count = int_to_str(n);
        Str *kept = count;
        GC_ROOT(&kept);
        if (rcd_mode && rt_testing()) kept = msg("$1\n$2", count, rt_redact_sent(&e->out_red, str_new(data->data, n)), 0);
        note(EVK_TCP_SOME, name, 0, kept);
        GC_UNROOT(1);
    }
    GC_UNROOT(3);
    return r ? r : make_result(0, (long)count);
}

/* Spec 063 (research R5): a send to a client that sends nothing (an event stream's): any byte or the end
 * of the connection waiting to be read means the client has gone, and nothing is sent. Recorded as a
 * failed send, so a replay gives the same answer. */
static Variant *send_live(Entry *e, Str *data)
{
    if (rcd_mode != 2 && e->fd >= 0 && !e->tls) {
        char b;
        long got = vo_syscall6(SYS_recvfrom, e->fd, (long)&b, 1, 0x2 | 0x40 /* MSG_PEEK | MSG_DONTWAIT */, 0, 0);
        if (got >= 0 || got == -E_CONNRESET) {
            e->eof = 1;
            Str *name = label_of(e);
            GC_ROOT(&name);
            Variant *r = fail("closed", "the client has gone");
            GC_ROOT(&r);
            note(EVK_TCP_SEND, name, r, 0);
            GC_UNROOT(2);
            return r;
        }
    }
    return send_all(e, data);
}

/* ---- opening ---- */

static Str *host_port(Str *host, long port, int tls)
{
    GC_ROOT(&host);
    SB *sb = sb_new();
    sb_str(sb, host);
    sb_byte(sb, ':');
    int_to_dec(sb, port);
    if (tls) sb_cstr(sb, " (TLS)");
    GC_UNROOT(1);
    return sb_finish(sb);
}

/* The kind of a handshake failure: tls, unless the limit passed or the arena is full. */
static Variant *tls_fail(Variant *err, int full)
{
    return fail_s(net_capped ? "timed_out" : full ? "too_many" : "tls", err->pay.s);
}

static int hex_digit(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* spec 128: pin, when given, is the SHA-256 (32 bytes) the server's certificate must have, instead of the
 * trust store's verification. spec 153: fetch: a host outside the net scope is an err, not R0010; public_only:
 * so is one whose address is not public. */
static Variant *tcp_connect(Str *host, long port, int tls, const char *pin, int fetch, int public_only)
{
    if (host->len < 1 || host->len > 253) return fail("invalid", "the host is empty or longer than 253 bytes");
    for (long i = 0; i < host->len; i++)
        if ((unsigned char)host->data[i] <= ' ' || host->data[i] == '/' || host->data[i] == ':')
            return fail("invalid", "the host is a name or an IPv4 address, without a scheme, port or path");
    if (port < 1 || port > 65535) return fail("invalid", "the port must be 1 to 65535");
    if (tcp_ms < 1 || tcp_ms > MS_MAX) return bad_limit();
    GC_ROOT(&host);
    rt_check_effect(EF_NET);
    if (!fetch) rt_check_net(host, port);
    else if (!rt_net_covered(host, port)) {
        GC_UNROOT(1);
        return fail("not_allowed", "the host is outside the program's `net` scope");
    }
    limit_start();
    Str *name = host_port(host, port, tls);
    GC_ROOT(&name);
    Variant *r = 0;
    GC_ROOT(&r);
    long fd = -1;
    void *session = 0;
    if (rcd_mode == 2) {
        Event *ev = rp_take(EVK_TCP_OPEN, name);
        if (ev->result != EVR_OK) r = make_result(1, (long)ev->value.s);
    } else {
        fd = net_open(host, port, public_only, &r);
        if (fd < 0) {
            static char *const kinds[] = {"other", "not_found", "refused", "timed_out", "unreachable", "other", "not_public"};
            r = fail_s(kinds[net_kind], r->pay.s);
        } else if (tls) {
            int full = 0;
            session = tls_open(fd, host, port, 0, pin, &r, &full);
            if (!session) {
                r = tls_fail(r, full);
                sys_close((int)fd);
                fd = -1;
            }
        } else {
            int one = 1;
            vo_syscall6(SYS_setsockopt, fd, 6 /* IPPROTO_TCP */, 1 /* TCP_NODELAY */, (long)&one, sizeof one, 0);
        }
    }
    net_cap_ms = 0;
    if (!r) {
        Entry *e = entry_new(K_CONN, fd, EF_NET, name->data, name->len - (tls ? 6 : 0));
        if (e) {
            e->tls = session;
            e->is_tls = tls;
            e->handshaking = session && pin; /* spec 130 */
            e->port = port;
            note(EVK_TCP_OPEN, name, 0, 0);
            r = make_result(0, id_of(e));
            GC_UNROOT(3);
            return r;
        }
        if (session) tls_close(session, 1);
        if (fd >= 0) sys_close((int)fd);
        r = fail("too_many", "256 connections and listeners are open");
    }
    note(EVK_TCP_OPEN, name, r, 0);
    GC_UNROOT(3);
    return r;
}

/* start_tls: verified for host; spec 133: start_tls_pinned (pin, the handshake in the first reads and writes
 * as connect_pinned's) and serve_tls (pair >= 0, the server side, as an accepted connection's). */
static Variant *tcp_start_tls(long id, Str *host, const char *pin, long pair)
{
    Entry *e = entry_of(id, K_CONN);
    if (!e) return closed();
    rt_check_effect(e->effect);
    if (e->accepted) return fail("invalid", "an accepted connection cannot start TLS");
    if (e->is_tls) return fail("invalid", "the connection is already TLS");
    if (e->len != e->pos) return fail("invalid", "bytes received before TLS are waiting to be read");
    if (host->len < 1 || host->len > 253) return fail("invalid", "the host is empty or longer than 253 bytes");
    if (!limit_start()) return bad_limit();
    GC_ROOT(&host);
    Str *name = label_of(e);
    GC_ROOT(&name);
    Variant *r = 0;
    GC_ROOT(&r);
    if (rcd_mode == 2) {
        Event *ev = rp_take(EVK_TCP_TLS, name);
        if (ev->result != EVR_OK) r = make_result(1, (long)ev->value.s);
    } else if (pair >= 0) {
        void *p = tls_pair_of(pair);
        e->tls = p ? tls_server_open(e->fd, p, 0, 1) : 0;
        if (!e->tls)
            r = p ? fail("too_many", "too many TLS connections are open")
                  : fail("invalid", "the HTTPS server on this address holds its key: load the pair again with http.tls");
    } else {
        int full = 0;
        long fd = e->fd; /* tls_open closes it when --timeout passes (R0009): the entry must not keep */
        e->fd = -1;      /* the number, or a later close would close whatever took it */
        e->tls = tls_open(fd, host, e->port, 0, pin, &r, &full);
        e->fd = fd;
        if (!e->tls) r = tls_fail(r, full);
    }
    net_cap_ms = 0;
    if (!r) {
        e->is_tls = 1;
        e->tls_server = pair >= 0;
        e->handshaking = e->tls && (pin || pair >= 0);
    }
    /* A failed handshake leaves no connection: what the program writes next must not go out in plain text.
     * (too_many and invalid come before a byte is sent.) */
    if (r) {
        Str *why = r->pay.s;
        e->eof = !(why->len > 8 && (mem_eq(why->data, "too_many", 8) || mem_eq(why->data, "invalid:", 8)));
    }
    note(EVK_TCP_TLS, name, r, 0);
    if (!r) r = make_result(0, 0);
    GC_UNROOT(3);
    return r;
}

static Variant *tcp_listen(Str *address)
{
    long all = 0, pn = -1;
    Str *named = address, *plain = 0; /* spec 083: "tls:N:ADDRESS" listens on ADDRESS with pair N */
    int tls = tls_address(address, &pn, &plain);
    if (tls < 0) return fail("invalid", "not a TLS address from tls()");
    if (tls) address = plain;
    long port = serve_address_parse(address, &all);
    if (port < 0 || address->len > 200) return fail("invalid", "the address is \"PORT\" or \"0.0.0.0:PORT\"");
    GC_ROOT(&address);
    rt_check_effect(EF_SERVE);
    rt_check_name(EF_SERVE, address);
    Variant *r = 0;
    GC_ROOT(&r);
    long fd = -1;
    if (rcd_mode == 2) {
        Event *ev = rp_take(EVK_TCP_LISTEN, address);
        Str *v = ev->value.s;
        if (ev->result != EVR_OK) {
            r = make_result(1, (long)v);
        } else {
            port = rp_number(v->data, v->len, 65535);
        }
    } else if (tls && !tls_pair_of(pn)) {
        r = fail("invalid", "the HTTPS server on this address holds its key: load the pair again with http.tls");
    } else {
        fd = vo_syscall3(SYS_socket, 2 /* AF_INET */, 1 /* SOCK_STREAM */ | SOCK_FLAGS, 0);
        int one = 1;
        SockAddr sa = {2, {(uint8_t)(port >> 8), (uint8_t)port}, {127, 0, 0, 1}, {0}};
        if (all) sa.addr[0] = sa.addr[3] = 0;
        int len = sizeof sa;
        long rc = fd;
        if (rc >= 0) vo_syscall5(SYS_setsockopt, fd, 1 /* SOL_SOCKET */, 2 /* SO_REUSEADDR */, (long)&one, sizeof one);
        if (rc >= 0) rc = vo_syscall3(SYS_bind, fd, (long)&sa, sizeof sa);
        if (rc >= 0) rc = vo_syscall2(SYS_listen, fd, 64);
        if (rc >= 0) rc = vo_syscall3(SYS_getsockname, fd, (long)&sa, (long)&len);
        if (rc < 0) {
            if (fd >= 0) sys_close((int)fd);
            fd = -1;
            r = rc == -E_ADDRINUSE ? fail("in_use", "the port is already in use")
                : rc == -E_ACCES   ? fail("other", "no permission to listen on that port")
                                   : fail("other", "cannot listen on that address");
        } else {
            port = (long)sa.port[0] << 8 | sa.port[1];
        }
    }
    Str *value = 0;
    GC_ROOT(&value);
    if (!r) {
        Entry *e = entry_new(K_LISTEN, fd, EF_SERVE, named->data, named->len);
        if (e) {
            e->port = port;
            e->tls_pair = tls ? pn + 1 : 0;
            value = int_to_str(port);
            note(EVK_TCP_LISTEN, address, 0, value);
            r = make_result(0, id_of(e));
            GC_UNROOT(3);
            return r;
        }
        if (fd >= 0) sys_close((int)fd);
        r = fail("too_many", "256 connections and listeners are open");
    }
    note(EVK_TCP_LISTEN, address, r, 0);
    GC_UNROOT(3);
    return r;
}


static Variant *tcp_accept(long id)
{
    Entry *l = entry_of(id, K_LISTEN);
    if (!l) return fail("closed", "the listener is closed");
    rt_check_effect(l->effect);
    if (!limit_start()) return bad_limit();
    Str *name = label_of(l);
    GC_ROOT(&name);
    Variant *r = 0;
    GC_ROOT(&r);
    Str *peer = 0;
    GC_ROOT(&peer);
    long fd = -1;
    void *accepted_tls = 0; /* spec 083: the connection's session */
    if (rcd_mode == 2) {
        Event *ev = rp_take(EVK_TCP_ACCEPT, name);
        if (ev->result != EVR_OK)
            r = make_result(1, (long)ev->value.s);
        else
            peer = ev->value.s;
    } else {
        SockAddr sa = {0};
        int len = sizeof sa;
        for (;;) {
            fd = vo_syscall4(SYS_accept4, l->fd, (long)&sa, (long)&len, SOCK_FLAGS);
            if (fd != -E_AGAIN) break;
            if (!net_wait(l->fd, POLLIN, -1) && net_capped) break;
        }
        if (fd < 0) {
            r = net_capped ? fail("timed_out", "no connection arrived within the time limit")
                           : fail("other", "cannot accept a connection");
        } else {
            int one = 1;
            vo_syscall6(SYS_setsockopt, fd, 6 /* IPPROTO_TCP */, 1 /* TCP_NODELAY */, (long)&one, sizeof one, 0);
            if (l->tls_pair) { /* spec 083; spec 129: the handshake is the connection's first reads' and writes' */
                accepted_tls = tls_server_open(fd, tls_pair_of(l->tls_pair - 1), 0, 1);
                if (!accepted_tls) {
                    sys_close((int)fd);
                    fd = -1;
                    r = fail("too_many", "too many TLS connections are open");
                }
            }
        }
        if (fd >= 0) peer = peer_text((char *)&sa);
    }
    net_cap_ms = 0;
    if (!r) {
        Entry *e = entry_new(K_CONN, fd, EF_SERVE, peer->data, peer->len);
        if (e) {
            e->accepted = 1;
            e->tls = accepted_tls;
            e->is_tls = accepted_tls != 0;
            e->handshaking = accepted_tls != 0;
            e->tls_server = accepted_tls != 0;
            note(EVK_TCP_ACCEPT, name, 0, peer);
            r = make_result(0, id_of(e));
            GC_UNROOT(3);
            return r;
        }
        if (accepted_tls) tls_close(accepted_tls, 0);
        if (fd >= 0) sys_close((int)fd);
        r = fail("too_many", "256 connections and listeners are open");
    }
    note(EVK_TCP_ACCEPT, name, r, 0);
    GC_UNROOT(3);
    return r;
}

/* ---- spec 132: UDP sockets (std.udp), entries of kind K_UDP under net ----
 * open binds 0.0.0.0 on a port the system chooses; send resolves its host as std.tcp does and checks it
 * against the net scopes; receive gives the sender's address and port (6 bytes) before the datagram.
 * Each outcome is recorded under the socket's name, "udp:ID", and replayed from it. */
#define UDP_MAX 65507L /* the most an IPv4 datagram carries */
#define UDP_IN 65536L  /* the most a receive takes; a longer datagram is too_large, and dropped */

static long dec_of(Str *s)
{
    long v = 0;
    for (long i = 0; i < s->len && s->data[i] >= '0' && s->data[i] <= '9'; i++) v = v * 10 + (s->data[i] - '0');
    return v;
}

/* host is a name or an IPv4 address, without a scheme, port or path (as tcp_connect checks it). */
static Variant *udp_host_bad(Str *host)
{
    if (host->len < 1 || host->len > 253) return fail("invalid", "the host is empty or longer than 253 bytes");
    for (long i = 0; i < host->len; i++)
        if ((unsigned char)host->data[i] <= ' ' || host->data[i] == '/' || host->data[i] == ':')
            return fail("invalid", "the host is a name or an IPv4 address, without a scheme, port or path");
    return 0;
}

/* The err for a failed lookup (net_lookup's *err). */
static Variant *udp_lookup_fail(Variant *err)
{
    return fail_s(net_kind == NET_TIMED_OUT ? "timed_out" : "not_found", err->pay.s);
}

static Variant *udp_open(void)
{
    rt_check_effect(EF_NET);
    Entry *e = entry_new(K_UDP, -1, EF_NET, "udp", 3);
    if (!e) return fail("too_many", "256 sockets, connections and listeners are open");
    long id = id_of(e);
    SB *sb = sb_new();
    sb_cstr(sb, "udp:");
    int_to_dec(sb, id);
    Str *name = sb_finish(sb);
    GC_ROOT(&name);
    mem_copy(e->label, name->data, name->len);
    e->label[name->len] = 0;
    Variant *r = 0;
    GC_ROOT(&r);
    if (rcd_mode == 2) {
        Event *ev = rp_take(EVK_UDP_OPEN, name);
        if (ev->result != EVR_OK) r = make_result(1, (long)ev->value.s);
        else e->port = rp_number(ev->value.s->data, ev->value.s->len, 65535);
    } else {
        long fd = net_udp_socket();
        SockAddr sa = {2 /* AF_INET */, {0, 0}, {0, 0, 0, 0}, {0}};
        int len = sizeof sa;
        long rc = fd < 0 ? fd : vo_syscall3(SYS_bind, fd, (long)&sa, sizeof sa);
        if (rc >= 0) rc = vo_syscall3(SYS_getsockname, fd, (long)&sa, (long)&len);
        if (rc < 0) {
            if (fd >= 0) sys_close((int)fd);
            r = fail("other", "cannot open a UDP socket");
        } else {
            e->fd = fd;
            e->port = (long)sa.port[0] << 8 | sa.port[1];
        }
        note(EVK_UDP_OPEN, name, r, r ? 0 : int_to_str(e->port));
    }
    if (r) entry_free(e);
    else r = make_result(0, id);
    GC_UNROOT(2);
    return r;
}

/* data: "HOST PORT\n", then the datagram. */
static Variant *udp_send(Entry *e, Str *data)
{
    long nl = 0;
    while (nl < data->len && data->data[nl] != '\n') nl++;
    long sp = nl;
    while (sp > 0 && data->data[sp - 1] != ' ') sp--;
    if (nl == data->len || sp < 2) return fail("invalid", "the destination");
    Str *host = str_new(data->data, sp - 1);
    GC_ROOT(&host);
    long port = dec_of(str_new(data->data + sp, nl - sp));
    long n = data->len - nl - 1;
    Variant *r = udp_host_bad(host);
    if (!r && n > UDP_MAX) r = fail("too_large", "the datagram is over 65,507 bytes");
    if (r) {
        GC_UNROOT(1);
        return r;
    }
    rt_check_net(host, port);
    Str *name = label_of(e);
    GC_ROOT(&name);
    GC_ROOT(&r);
    if (rcd_mode == 2) {
        Event *ev = rp_take(EVK_UDP_SEND, name);
        if (ev->result != EVR_OK) r = make_result(1, (long)ev->value.s);
    } else {
        uint8_t addr[4];
        Variant *err = 0;
        if (!net_lookup(host, port, addr, &err)) {
            r = udp_lookup_fail(err);
        } else {
            SockAddr sa = {2, {(uint8_t)(port >> 8), (uint8_t)port}, {addr[0], addr[1], addr[2], addr[3]}, {0}};
            out_flush(); /* spec 163: as send_all */
            for (;;) {
                long w = vo_syscall6(SYS_sendto, e->fd, (long)data->data + nl + 1, n, MSG_NOSIGNAL, (long)&sa, sizeof sa);
                if (w >= 0) break;
                if (w == -E_AGAIN) {
                    if (!net_wait(e->fd, POLLOUT, -1) && net_capped) {
                        r = fail("timed_out", "the datagram could not be sent within the time limit");
                        break;
                    }
                    continue;
                }
                r = w == -101 || w == -113 ? fail("unreachable", "no route to the host")      /* ENETUNREACH, EHOSTUNREACH */
                    : w == -90 ? fail("too_large", "the datagram is too large for the network") /* EMSGSIZE */
                               : fail("other", "the send failed");
                break;
            }
        }
        note(EVK_UDP_SEND, name, r, 0);
    }
    GC_UNROOT(3);
    return r ? r : make_result(0, (long)str_new("", 0));
}

/* The next datagram: the sender's address (4 bytes) and port (2), then its bytes. */
static Variant *udp_receive(Entry *e)
{
    Str *name = label_of(e);
    GC_ROOT(&name);
    Variant *r = 0;
    GC_ROOT(&r);
    if (rcd_mode == 2) {
        Event *ev = rp_take(EVK_UDP_RECV, name);
        if (ev->result == EVR_OK && ev->value.s->len < 6) rp_bad(); /* (the sender comes first) */
        r = make_result(ev->result != EVR_OK, (long)ev->value.s);
    } else if (!room(e, UDP_IN + 8)) {
        r = fail("other", "out of memory for the socket's buffer");
    } else {
        for (;;) {
            SockAddr from = {0};
            int flen = sizeof from;
            long got = vo_syscall6(SYS_recvfrom, e->fd, (long)e->buf + 6, UDP_IN, 0x20 /* MSG_TRUNC */, (long)&from, (long)&flen);
            if (got == -E_AGAIN) {
                if (!net_wait(e->fd, POLLIN, -1) && net_capped) {
                    r = net_stop_seen() ? fail("other", "the server is stopping")
                                        : fail("timed_out", "no datagram came within the time limit");
                    break;
                }
                continue;
            }
            if (got < 0) {
                r = fail("other", "the receive failed");
            } else if (got > UDP_IN) {
                r = fail("too_large", "a datagram over 65,536 bytes came, and was dropped");
            } else {
                mem_copy(e->buf, (char *)from.addr, 4);
                mem_copy(e->buf + 4, (char *)from.port, 2);
                r = make_result(0, (long)str_new(e->buf, got + 6));
            }
            break;
        }
        note(EVK_UDP_RECV, name, r->tag ? r : 0, r->tag ? 0 : r->pay.s);
    }
    GC_UNROOT(2);
    return r;
}

/* This machine's address on the way to host:port, as an int (a << 24 | b << 16 | c << 8 | d): a UDP
 * socket connected there (which sends nothing), asked its own address. */
static Variant *udp_local(Str *host, long port)
{
    Variant *r = udp_host_bad(host);
    if (r) return r;
    if (port < 1 || port > 65535) return fail("invalid", "the port must be 1 to 65535");
    if (tcp_ms < 1 || tcp_ms > MS_MAX) return bad_limit();
    GC_ROOT(&host);
    rt_check_effect(EF_NET);
    rt_check_net(host, port);
    limit_start();
    Str *name = host_port(host, port, 0);
    GC_ROOT(&name);
    GC_ROOT(&r);
    if (rcd_mode == 2) {
        Event *ev = rp_take(EVK_UDP_LOCAL, name);
        r = ev->result != EVR_OK ? make_result(1, (long)ev->value.s) : make_result(0, rp_number(ev->value.s->data, ev->value.s->len, 0xFFFFFFFFL));
    } else {
        uint8_t addr[4];
        Variant *err = 0;
        long a = -1;
        if (!net_lookup(host, port, addr, &err)) {
            r = udp_lookup_fail(err);
        } else {
            long fd = net_udp_socket();
            SockAddr sa = {2, {(uint8_t)(port >> 8), (uint8_t)port}, {addr[0], addr[1], addr[2], addr[3]}, {0}};
            int len = sizeof sa;
            long rc = fd < 0 ? fd : vo_syscall3(SYS_connect, fd, (long)&sa, sizeof sa);
            if (rc >= 0) rc = vo_syscall3(SYS_getsockname, fd, (long)&sa, (long)&len);
            if (fd >= 0) sys_close((int)fd);
            if (rc == -101 || rc == -113) r = fail("unreachable", "no route to the host");
            else if (rc < 0) r = fail("other", "cannot find the local address");
            else a = (long)sa.addr[0] << 24 | (long)sa.addr[1] << 16 | (long)sa.addr[2] << 8 | sa.addr[3];
        }
        if (!r) r = make_result(0, a);
        note(EVK_UDP_LOCAL, name, r->tag ? r : 0, r->tag ? 0 : int_to_str(a));
    }
    net_cap_ms = 0;
    GC_UNROOT(3);
    return r;
}

static Variant *udp_io(long op, Entry *e, Str *data)
{
    rt_check_effect(e->effect);
    if (!limit_start()) return bad_limit();
    GC_ROOT(&data);
    Variant *r = op == IO_READ ? udp_receive(e) : op == IO_WRITE ? udp_send(e, data) : fail("invalid", "an unknown operation");
    net_cap_ms = 0;
    GC_UNROOT(1);
    return r;
}

/* ---- the primitives ---- */

/* __tcp(op, a, text) -> result[int] */
Variant *rt_tcp(long op, long a, Str *text)
{
    tcp_ms = net_timeout_next ? net_timeout_next : MS_MAX; /* spec 056: 0 is the longest limit, as everywhere */
    net_timeout_next = 0;
    switch (op) {
    case OP_CONNECT: return tcp_connect(text, a, 0, 0, 0, 0);
    case OP_CONNECT_TLS: return tcp_connect(text, a, 1, 0, 0, 0);
    case OP_CONNECT_PINNED: { /* spec 128: "HOST HEX", the 64 hex digits checked by std/tcp.vo */
        char pin[32];
        if (text->len < 66 || text->data[text->len - 65] != ' ') return fail("invalid", "the fingerprint is 64 hex digits");
        for (int i = 0; i < 32; i++) {
            int hi = hex_digit(text->data[text->len - 64 + 2 * i]), lo = hex_digit(text->data[text->len - 63 + 2 * i]);
            if (hi < 0 || lo < 0) return fail("invalid", "the fingerprint is 64 hex digits");
            pin[i] = (char)(hi << 4 | lo);
        }
        return tcp_connect(str_new(text->data, text->len - 65), a, 1, pin, 0, 0);
    }
    case OP_FETCH: /* spec 153: a is the port, + 65536 for TLS, + 131072 for public addresses only */
        return tcp_connect(text, a & 65535, a >> 16 & 1, 0, 1, a >> 17 & 1);
    case OP_UNTIL: { /* the connection's reads and writes end tcp_ms from now, all together */
        Entry *e = entry_of(a, K_CONN);
        if (e) e->until = sys_clock_ms() + tcp_ms;
        return make_result(0, 0);
    }
    case OP_MONOTONIC: /* only for a time limit: a recording does not hold it */
        return make_result(0, sys_clock_ms());
    case OP_SECRET_NAME: return make_result(0, secret_like(text->data, text->len, 1));
    case OP_LISTEN: return tcp_listen(text);
    case OP_ACCEPT: return tcp_accept(a);
    case OP_START_TLS: return tcp_start_tls(a, text, 0, -1);
    case OP_START_PINNED: { /* spec 133: the 64 hex digits checked by std/tcp.vo; the host in the errs is the peer's */
        char pin[32];
        if (text->len != 64) return fail("invalid", "the fingerprint is 64 hex digits");
        for (int i = 0; i < 32; i++) {
            int hi = hex_digit(text->data[2 * i]), lo = hex_digit(text->data[2 * i + 1]);
            if (hi < 0 || lo < 0) return fail("invalid", "the fingerprint is 64 hex digits");
            pin[i] = (char)(hi << 4 | lo);
        }
        Entry *e = entry_of(a, K_CONN);
        if (!e) return closed();
        long n = cstr_len(e->label);
        while (n > 0 && e->label[n - 1] != ':') n--;
        return tcp_start_tls(a, str_new(e->label, n > 1 ? n - 1 : cstr_len(e->label)), pin, -1);
    }
    case OP_SERVE_TLS: { /* spec 133: text is a tls() address; its pair serves */
        long pn = -1;
        Str *plain = 0;
        if (tls_address(text, &pn, &plain) != 1) return fail("invalid", "not a TLS pair from std.http.tls");
        return tcp_start_tls(a, str_from_cstr("-"), 0, pn);
    }
    case OP_CLOSE:
    case OP_CLOSE_LISTENER: { /* harmless on a closed one */
        Entry *e = entry_of(a, op == OP_CLOSE ? K_CONN : K_LISTEN);
        if (e) entry_free(e); /* spec 056: closing needs no effect (std/tcp.vo declares none) */
        return make_result(0, 0);
    }
    case OP_PORT: {
        Entry *e = entry_of(a, K_LISTEN);
        if (!e) e = entry_of(a, K_UDP); /* spec 132 */
        return e ? make_result(0, e->port) : fail("closed", "the listener is closed");
    }
    case OP_UDP_OPEN: return udp_open();
    case OP_UDP_NET: /* spec 132: send and receive need net (the checker counts it by this call) */
        rt_check_effect(EF_NET);
        return make_result(0, 0);
    case OP_UDP_LOCAL: return udp_local(text, a);
    case OP_UDP_CLOSE: { /* harmless on a closed one; needs no effect */
        Entry *e = entry_of(a, K_UDP);
        if (e) entry_free(e);
        return make_result(0, 0);
    }
    }
    return fail("invalid", "an unknown operation");
}

static long kept_cap; /* the deadline the last call with a time limit of its own started */

/* __tcp_io(op + 8 * n, id, data) -> result[bytes]: n is the size of a sized read. For a read until a
 * delimiter (issue 1, std.http's client only), n is 2 * max + keep: max bytes at most (0: 16 MiB), and
 * with keep the previous call's deadline goes on instead of a new one starting, so several reads share
 * one time limit. */
Variant *rt_tcp_io(long op, long id, Str *data)
{
    long n = op >> 3;
    op &= 7;
    int keep = op == IO_UNTIL && (n & 1);
    if (op == IO_UNTIL) n >>= 1;
    tcp_ms = net_timeout_next ? net_timeout_next : MS_MAX; /* spec 056: 0 is the longest limit, as everywhere */
    net_timeout_next = 0;
    Entry *e = entry_of(id, K_CONN);
    if (!e) {
        Entry *u = entry_of(id, K_UDP); /* spec 132 */
        return u ? udp_io(op, u, data) : closed();
    }
    rt_check_effect(e->effect);
    if (op == IO_PEER) return make_result(0, (long)label_of(e));
    if (!limit_start()) return bad_limit();
    if (keep && kept_cap)
        net_cap_ms = rcd_mode == 2 ? 0 : kept_cap;
    else
        kept_cap = net_cap_ms;
    if (e->until && net_cap_ms > e->until) net_cap_ms = e->until; /* spec 153 */
    GC_ROOT(&data);
    Variant *r = op == IO_READ    ? read_some(e, n)
                 : op == IO_EXACT ? read_exact(e, n)
                 : op == IO_UNTIL ? read_until(e, data, n)
                 : op == IO_WRITE ? send_all(e, data)
                 : op == IO_SEND_LIVE ? send_live(e, data)
                 : op == IO_SOME ? send_some(e, data)
                                  : fail("invalid", "an unknown operation");
    if (op <= IO_UNTIL) e->starved = r && r->tag && e->pos < e->len; /* (a partial frame stays unready) */
    net_cap_ms = 0;
    GC_UNROOT(1);
    return r;
}

/* ---- waiting on several (spec 121) ---- */

/* Ready without waiting: bytes in the buffer or decrypted in the TLS session, the peer gone, or no such
 * connection (a read returns err(closed) at once). Bytes a failed read left (part of a frame) are not:
 * the socket is waited on for more, so a peer that stops halfway cannot keep wait spinning. */
static int ready_now(Entry *e)
{
    return !e || e->eof || (e->pos < e->len && !e->starved) || (e->tls && tls_pending(e->tls) > 0);
}

/* Adds "i," for each set flag of ready[from..from + n) to sb. */
static void ready_text(SB *sb, const char *ready, long from, long n)
{
    for (long i = 0; i < n; i++)
        if (ready[from + i]) {
            int_to_dec(sb, i);
            sb_byte(sb, ',');
        }
}

/* __tcp_wait(conn ids, listener ids, writer ids) -> list[int]: the indexes of the connections a read would not
 * wait on, then -1, then those of the listeners an accept would not wait on, then -1, then (spec 164) those of
 * the connections in writers that take bytes now, or are closed. Waits for the first within the
 * call's limit (std/tcp.vo checked it and the count): one ppoll, with the wake (the stop ends it with
 * nothing ready). Each connection's effect is checked, as a read does; listeners need none to be looked
 * at. Recorded as the text "0,2,;1," (with writers "0,2,;1,;0,") and replayed from it. */
List *rt_tcp_wait(List *conns, List *listeners, List *writers)
{
    long ms = net_timeout_next ? net_timeout_next : MS_MAX;
    net_timeout_next = 0;
    long n = conns->len, m = listeners->len, w = writers->len;
    if (n + m + w > TCP_MAX) n = m = w = 0; /* (std/tcp.vo refused more) */
    long all = n + m + w;
    char ready[TCP_MAX] = {0};
    for (long i = 0; i < n + w; i++) {
        Entry *e = entry_of(i < n ? conns->data[i].i : writers->data[i - n].i, K_CONN);
        if (e) rt_check_effect(e->effect);
    }
    GC_ROOT(&conns);
    GC_ROOT(&listeners);
    GC_ROOT(&writers);
    Str *text = str_from_cstr("");
    GC_ROOT(&text);
    if (rcd_mode == 2) {
        Event *ev = rp_take(EVK_TCP_WAIT, text);
        text = ev->value.s;
        long from = 0, part = 0, parts = 0;
        for (long i = 0; i < text->len; i++) {
            char c = text->data[i];
            if (c == ';') part = parts++ ? n + m : n, from = i + 1;
            if (c != ',') continue;
            long at = part + rp_number(text->data + from, i - from, TCP_MAX);
            if (at >= TCP_MAX) rp_bad();
            ready[at] = 1;
            from = i + 1;
        }
    } else {
        int any = 0;
        for (long i = 0; i < n; i++)
            if (ready_now(entry_of(conns->data[i].i, K_CONN))) ready[i] = any = 1;
        for (long i = 0; i < m; i++)
            if (!entry_of(listeners->data[i].i, K_LISTEN)) ready[n + i] = any = 1;
        for (long i = 0; i < w; i++) {
            Entry *e = entry_of(writers->data[i].i, K_CONN);
            if (!e || e->eof) ready[n + m + i] = any = 1;
        }
        if (!any) {
            NetPoll p[TCP_MAX + 1];
            long at[TCP_MAX], k = 0;
            for (long i = 0; i < all; i++) {
                int write = i >= n + m;
                Entry *e = i < n   ? entry_of(conns->data[i].i, K_CONN)
                           : write ? entry_of(writers->data[i - n - m].i, K_CONN)
                                   : entry_of(listeners->data[i - n].i, K_LISTEN);
                if (!e || e->fd < 0) continue;
                p[k] = (NetPoll){(int)e->fd, write ? POLLOUT : POLLIN, 0};
                at[k++] = i;
            }
            out_flush(); /* what the program printed is seen before it waits (as accept) */
            if (net_wait_many(p, k, ms) > 0)
                for (long j = 0; j < k; j++)
                    if (p[j].revents) ready[at[j]] = 1;
        }
        if (rcd_mode == 1) {
            SB *sb = sb_new();
            ready_text(sb, ready, 0, n);
            sb_byte(sb, ';');
            ready_text(sb, ready, n, m);
            if (w) {
                sb_byte(sb, ';');
                ready_text(sb, ready, n + m, w);
            }
            text = sb_finish(sb);
            rcd_event(EVK_TCP_WAIT, str_from_cstr(""), EVR_OK, text, 0);
        }
    }
    List *out = list_new(4);
    GC_ROOT(&out);
    for (long i = 0; i <= all; i++) {
        if (i == n) list_push(out, -1);
        if (i == n + m) list_push(out, -1);
        if (i < all && ready[i]) list_push(out, i < n ? i : i < n + m ? i - n : i - n - m);
    }
    GC_UNROOT(5);
    return out;
}
