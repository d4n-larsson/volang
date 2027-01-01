/* Serving TLS (spec 083): http.tls() loads a certificate pair and names it in an address; a server on
 * such an address forks terminators (research R2) that accept the TCP connections, run the handshakes
 * and give the server a plain socket per connection (one end of a socket pair, passed with SCM_RIGHTS),
 * then copy bytes between the TLS session and that socket. The server's accept site takes those sockets
 * (tls_front_is, fd_receive), so everything after it is unchanged. The parent frees its copy of the
 * pair once the terminators run: the key lives in them only. Every call into Mbed TLS is in tls.c. */
#include "vo.h"

#define AF_UNIX 1
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOCK_NONBLOCK 0x800
#define SOCK_CLOEXEC 0x80000
#define POLLIN 1
#define POLLOUT 4
#define POLLHUP 0x10
#define SHUT_WR 1
#define MSG_DONTWAIT 0x40
#define MSG_NOSIGNAL 0x4000
#define PR_SET_NAME 15
#define AT_FDCWD (-100)
#define READ_MS 10000 /* a handshake's time limit, as serve's for a whole request */
#define PIECE 16384
#define CHECK_MS 10000 /* research R4: how often a terminator looks at its files */

/* ponytail: 16 pairs per program (research R1); a growable table if a program needs more. */
#define PAIRS 16
/* ponytail: 128 connections per terminator, handshaking or open, and at most 4 terminators: the TLS
 * memory each inherits is the 8 MiB region of src/tls.c (TLS_ARENA, about 50 KiB a connection); a larger
 * region (and research R2's 256) or smaller records (MBEDTLS_SSL_IN_CONTENT_LEN) if a server needs more. */
#define CONNS 128
#define FRONTS 4

typedef struct Pair {
    void *pair;              /* the parsed pair (tls.c), 0 in a replay and once a server's terminators hold it */
    int used;                /* std.tcp's sessions point at it: it stays in this process */
    char cert[1024], key[1024]; /* absolute paths, for renewal */
    long id[2][3];           /* inode, size, mtime of both files at the last load */
} Pair;

static Pair pairs[PAIRS];
static long npairs;

/* Every test, and every case of a property, starts with no pairs, as a program does: the count is part of
 * a tls() address, and there is a limit to it. */
void tls_pairs_reset(void)
{
    while (npairs > 0) {
        Pair *p = &pairs[--npairs];
        if (p->pair) tls_pair_free(p->pair);
        p->pair = 0;
        p->used = 0;
    }
}

static void wipe(char *p, long n)
{
    volatile char *v = p;
    for (long i = 0; i < n; i++) v[i] = 0;
}

typedef struct PollFd {
    int fd;
    short events, revents;
} PollFd;

/* ---- loading (http.tls) ---- */

static void file_id(char *path, long out[3])
{
    long stx[32]; /* struct statx */
    out[0] = out[1] = out[2] = -1;
    if (vo_syscall5(SYS_statx, AT_FDCWD, (long)path, 0, 0x7ff /* STATX_BASIC_STATS */, (long)stx) < 0) return;
    out[0] = *(long *)((char *)stx + 32);  /* stx_ino */
    out[1] = *(long *)((char *)stx + 40);  /* stx_size */
    out[2] = *(long *)((char *)stx + 112); /* stx_mtime.tv_sec */
}

static void absolute(char *out, Str *path)
{
    long at = 0;
    if (path->len == 0 || path->data[0] != '/') {
        long r = vo_syscall2(SYS_getcwd, (long)out, 900);
        at = r > 0 ? r - 1 : 0; /* (getcwd's length counts the NUL) */
        if (at > 0) out[at++] = '/';
    }
    long n = path->len < 1023 - at ? path->len : 1023 - at;
    mem_copy(out + at, path->data, n);
    out[at + n] = 0;
}

/* A log record with one or two fields (values JSON-escaped). level: 1 info, 2 warn. */
static void tls_log(long level, char *message, char *k1, Str *v1, char *k2, Str *v2)
{
    GC_ROOT(&v1); /* (callers pass fresh strings) */
    GC_ROOT(&v2);
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_cstr(sb, "\"");
    sb_cstr(sb, k1);
    sb_cstr(sb, "\":\"");
    json_escape_into(sb, v1->data, v1->len);
    sb_cstr(sb, "\"");
    if (k2) {
        sb_cstr(sb, ",\"");
        sb_cstr(sb, k2);
        sb_cstr(sb, "\":\"");
        json_escape_into(sb, v2->data, v2->len);
        sb_cstr(sb, "\"");
    }
    Str *fields = sb_finish(sb);
    GC_ROOT(&fields);
    SB *m = sb_new();
    GC_ROOT(&m);
    sb_cstr(m, "\"");
    sb_cstr(m, message);
    sb_cstr(m, "\"");
    rt_log_write(level, sb_finish(m), fields);
    GC_UNROOT(5);
}

static void warn_expiry(void *pair, Str *cert)
{
    Str *day = 0;
    GC_ROOT(&cert);
    long left = tls_pair_days_left(pair, &day);
    GC_ROOT(&day);
    if (left <= 7) tls_log(2, "tls_expiring", "file", cert, "not_after", day);
    GC_UNROOT(2);
}

/* Reads a file under the grant (R0010 outside it): its length, or -1. */
static long read_granted(Str *path, char **text)
{
    long fd = rt_open_file(EF_FREAD, path, O_RDONLY);
    if (fd < 0) return -1;
    return read_whole_fd(fd, text);
}

/* __tls_load(address, cert, key): result[str], "tls:N:ADDRESS" or the err of research R3. */
/* The recording's name of a load: "CERT KEY". */
static Str *load_name(Str *cert, Str *key)
{
    return msg("$1 $2", cert, key, 0);
}

Variant *rt_tls_load(Str *address, Str *cert, Str *key, Node *call)
{
    (void)call;
    GC_ROOT(&address);
    GC_ROOT(&cert);
    GC_ROOT(&key);
    Variant *r = 0;
    if (rcd_mode == 2) { /* research R7: the recorded answer; no file is read, no pair parsed */
        Str *v = rp_take(EVK_TLS, load_name(cert, key))->value.s;
        GC_ROOT(&v);
        if (v && v->len >= 3 && mem_eq(v->data, "ok ", 3)) {
            if (npairs < PAIRS) pairs[npairs++].pair = 0;
            r = make_result(0, (long)str_new(v->data + 3, v->len - 3));
        } else {
            r = make_result(1, (long)(v && v->len >= 4 ? str_new(v->data + 4, v->len - 4) : str_from_cstr("")));
        }
        GC_UNROOT(4);
        return r;
    }
    char *ctext = 0, *ktext = 0;
    perm_begin(); /* the texts are plain pointers the collector cannot see: kept outside it (a few KiB per
                     tls(), the key's wiped after parsing) */
    long clen = read_granted(cert, &ctext);
    long klen = clen < 0 ? -1 : read_granted(key, &ktext);
    perm_end();
    if (clen < 0 || klen < 0) {
        r = make_result(1, (long)msg("cannot read $1", clen < 0 ? cert : key, 0, 0));
    } else if (npairs >= PAIRS) {
        wipe(ktext, klen);
        r = make_err("at most 16 TLS pairs per program");
    } else {
        void *pair = 0;
        Str *e = tls_pair_load(&pair, ctext, clen, ktext, klen, cert, key);
        if (e) {
            r = make_result(1, (long)e);
        } else {
            Pair *p = &pairs[npairs++];
            p->pair = pair;
            absolute(p->cert, cert);
            absolute(p->key, key);
            file_id(p->cert, p->id[0]);
            file_id(p->key, p->id[1]);
            long stx[32];
            if (vo_syscall5(SYS_statx, AT_FDCWD, (long)p->key, 0, 0x7ff, (long)stx) >= 0) {
                long mode = *(uint16_t *)((char *)stx + 28) & 0777;
                if (mode & 077) {
                    char m[5] = {'0', (char)('0' + (mode >> 6)), (char)('0' + ((mode >> 3) & 7)), (char)('0' + (mode & 7)), 0};
                    tls_log(2, "tls_key_readable", "file", key, "mode", str_from_cstr(m));
                }
            }
            warn_expiry(pair, cert);
            r = make_result(0, (long)msg("tls:$1:$2", int_to_str(npairs), address, 0));
        }
    }
    if (rcd_mode == 1) {
        GC_ROOT(&r);
        Str *v = msg(r->tag == 0 ? "ok $1" : "err $1", r->pay.s, 0, 0);
        GC_ROOT(&v);
        rcd_event(EVK_TLS, load_name(cert, key), -1, v, 0);
        GC_UNROOT(2);
    }
    GC_UNROOT(3);
    return r;
}

/* Pair n's parsed pair (std.tcp handshakes in the program's own process, so it is kept there from now on);
 * 0 when an HTTPS server took it. */
void *tls_pair_of(long n)
{
    if (n < 0 || n >= npairs) return 0;
    pairs[n].used = 1;
    return pairs[n].pair;
}

/* 1 when address is "tls:N:ADDRESS" with a loaded N (*n its index, *plain ADDRESS), -1 when it starts
 * "tls:" but names no loaded pair, 0 otherwise. */
int tls_address(Str *address, long *n, Str **plain)
{
    if (address->len < 4 || !mem_eq(address->data, "tls:", 4)) return 0;
    long i = 4, v = 0;
    while (i < address->len && address->data[i] >= '0' && address->data[i] <= '9' && v < 1000)
        v = v * 10 + (address->data[i++] - '0');
    if (i == 4 || i >= address->len || address->data[i] != ':' || v < 1 || v > npairs) return -1;
    *n = v - 1;
    *plain = str_new(address->data + i + 1, address->len - i - 1);
    return 1;
}

/* ---- terminators ---- */

static long front_listener = -1; /* the TCP listener terminators serve (the server keeps none) */
static long front_pair = -1;     /* the pair a listener was opened for: set by the server's listen */
static long front_tcp = -1;      /* that listener */
static int front_fd = -1;        /* the server's end: plain sockets arrive here */
static long front_pid[FRONTS];
static long nfront;

/* The server's listen opened tcp for pair n: remembered until the server starts serving on it. */
void tls_front_note(long tcp, long n)
{
    front_tcp = tcp;
    front_pair = n;
}

typedef struct Conn {
    int tcp, plain; /* -1: free */
    void *s;
    void *pair;     /* the pair its session uses */
    int open;       /* the handshake is done */
    int tls_eof, plain_eof;
    int hup;        /* the server closed its end: what it wrote has until deadline to leave */
    int want_tcp;   /* POLLIN / POLLOUT the TLS session waits for */
    long deadline;
    long tp_off, tp_len, pt_off, pt_len;
    char *tp, *pt;  /* TLS-to-plain and plain-to-TLS pieces */
    char addr[16];  /* spec 124: the client's sockaddr_in, sent with the plain end */
} Conn;

static Conn conns[CONNS];
static void *cur_pair;
static long pair_users;  /* sessions of an older pair still open (it is freed when none are) */
static void *old_pair;

static void conn_end(Conn *c, int notify)
{
    if (c->s) {
        void *p = c->pair;
        if (notify && c->open) tls_close(c->s, 1);
        else tls_close(c->s, 0);
        if (p == old_pair && --pair_users == 0) {
            tls_pair_free(old_pair);
            old_pair = 0;
        }
    }
    if (c->tcp >= 0) sys_close(c->tcp);
    if (c->plain >= 0) sys_close(c->plain);
    c->tcp = c->plain = -1;
    c->s = 0;
}

/* Moves bytes both ways as far as the sockets let; 0 when the connection is over. */
static int conn_pump(Conn *c)
{
    for (int progress = 1; progress;) {
        progress = 0;
        c->want_tcp = 0;
        if (!c->tp_len && !c->tls_eof) {
            long r = tls_read_some(c->s, c->tp, PIECE);
            if (r > 0) {
                c->tp_off = 0;
                c->tp_len = r;
                progress = 1;
            } else if (r == 0) {
                c->tls_eof = 1;
                vo_syscall2(SYS_shutdown, c->plain, SHUT_WR);
                progress = 1;
            } else if (r == TLS_AGAIN) {
                c->want_tcp |= tls_server_wants_write(c->s) ? POLLOUT : POLLIN;
            } else {
                return 0;
            }
        }
        if (c->tp_len) {
            long w = vo_syscall6(SYS_sendto, c->plain, (long)(c->tp + c->tp_off), c->tp_len, MSG_DONTWAIT | MSG_NOSIGNAL, 0, 0);
            if (w > 0) {
                c->tp_off += w;
                c->tp_len -= w;
                progress = 1;
            } else if (w != -11) { /* the server reads no more (a 413, say): its answer still goes out */
                c->tp_len = 0;
                c->tls_eof = 1;
            }
        }
        if (!c->pt_len && !c->plain_eof) {
            long r = vo_syscall6(SYS_recvfrom, c->plain, (long)c->pt, PIECE, MSG_DONTWAIT, 0, 0);
            if (r > 0) {
                c->pt_off = 0;
                c->pt_len = r;
                progress = 1;
            } else if (r != -11) { /* closed (ECONNRESET: with bytes of the client's unread) */
                c->plain_eof = 1;
                progress = 1;
            }
        }
        if (c->pt_len) {
            long w = tls_write_some(c->s, c->pt + c->pt_off, c->pt_len);
            if (w > 0) {
                c->pt_off += w;
                c->pt_len -= w;
                progress = 1;
                if (c->hup) c->deadline = sys_clock_ms() + READ_MS;
            } else if (w == TLS_AGAIN) {
                c->want_tcp |= tls_server_wants_write(c->s) ? POLLOUT : POLLIN;
            } else {
                return 0;
            }
        }
        if (c->plain_eof && !c->pt_len) return 0; /* the server closed: close_notify, then close */
    }
    return 1;
}

/* The handshake as far as it goes; when done, the server gets the plain end. 0 when it failed. */
static int conn_shake(Conn *c, int dgram)
{
    int r = tls_server_step(c->s);
    if (r < 0) return 0;
    if (r == 0) {
        c->want_tcp = tls_server_wants_write(c->s) ? POLLOUT : POLLIN;
        return 1;
    }
    int sv[2];
    if (vo_syscall4(SYS_socketpair, AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, (long)sv) < 0) return 0;
    fd_send(dgram, sv[1], c->addr);
    sys_close(sv[1]);
    c->plain = sv[0];
    c->open = 1;
    return conn_pump(c);
}

static void check_files(Pair *p, int first)
{
    long a[3], b[3];
    file_id(p->cert, a);
    file_id(p->key, b);
    if (mem_eq((char *)a, (char *)p->id[0], sizeof a) && mem_eq((char *)b, (char *)p->id[1], sizeof b)) return;
    mem_copy((char *)p->id[0], (char *)a, sizeof a);
    mem_copy((char *)p->id[1], (char *)b, sizeof b);
    char *ct = 0, *kt = 0;
    perm_begin(); /* (as in rt_tls_load: outside the collector) */
    long cl = read_whole_file(p->cert, &ct), kl = cl < 0 ? -1 : read_whole_file(p->key, &kt);
    perm_end();
    Str *cert = str_from_cstr(p->cert), *key = str_from_cstr(p->key);
    GC_ROOT(&cert);
    GC_ROOT(&key);
    void *np = 0;
    Str *e = cl < 0 || kl < 0 ? msg("cannot read $1", cl < 0 ? cert : key, 0, 0) : tls_pair_load(&np, ct, cl, kt, kl, cert, key);
    if (kl > 0) wipe(kt, kl);
    if (e) {
        if (first) tls_log(2, "tls_reload_refused", "file", cert, "reason", e);
    } else {
        if (old_pair && pair_users == 0) tls_pair_free(old_pair);
        pair_users = 0;
        for (int i = 0; i < CONNS; i++)
            if (conns[i].s && conns[i].pair == cur_pair) pair_users++;
        old_pair = pair_users ? cur_pair : 0;
        if (!pair_users) tls_pair_free(cur_pair);
        cur_pair = np;
        if (first) {
            Str *day = 0;
            GC_ROOT(&day);
            tls_pair_days_left(np, &day);
            tls_log(1, "tls_reloaded", "file", cert, "not_after", day);
            warn_expiry(np, cert);
            GC_UNROOT(1);
        }
    }
    GC_UNROOT(2);
}

static void front_main(long tcp, int dgram, Pair *p, int first) NORETURN;
static void front_main(long tcp, int dgram, Pair *p, int first)
{
    vo_syscall5(SYS_prctl, PR_SET_NAME, (long)"vo-tls", 0, 0, 0);
    cur_pair = p->pair;
    char *buf = (char *)vo_syscall6(SYS_mmap, 0, (long)CONNS * 2 * PIECE, 3, 0x4022, -1, 0);
    for (int i = 0; i < CONNS; i++) {
        conns[i].tcp = conns[i].plain = -1;
        conns[i].tp = buf + (long)i * 2 * PIECE;
        conns[i].pt = conns[i].tp + PIECE;
    }
    int stopping = 0; /* the server sent its stop: no new connections, the open ones to their end */
    long next_check = sys_clock_ms() + CHECK_MS, last_warn_day = sys_clock_real_ms() / 86400000;
    PollFd fds[2 * CONNS + 2];
    Conn *owner[2 * CONNS + 2];
    for (;;) {
        long n = 0, used = 0, now = sys_clock_ms(), wait = next_check - now;
        for (int i = 0; i < CONNS; i++) {
            Conn *c = &conns[i];
            if (c->tcp < 0) continue;
            used++;
            if (((!c->open || c->hup) && now >= c->deadline) || (stopping && !c->open)) {
                conn_end(c, 0);
                used--;
                continue;
            }
            if ((!c->open || c->hup) && c->deadline - now < wait) wait = c->deadline - now;
            if (c->open && !c->tls_eof && tls_pending(c->s) > 0 && !c->tp_len) wait = 0;
            short ev = (short)c->want_tcp;
            if (ev) {
                fds[n] = (PollFd){c->tcp, ev, 0};
                owner[n++] = c;
            }
            if (c->open && !c->hup) { /* (POLLHUP comes without asking) */
                short pe = (short)((!c->pt_len && !c->plain_eof ? POLLIN : 0) | (c->tp_len ? POLLOUT : 0));
                fds[n] = (PollFd){c->plain, pe, 0};
                owner[n++] = c;
            }
        }
        if (stopping && !used) vo_syscall1(SYS_exit_group, 0);
        long stop = -1;
        if (!stopping) {
            stop = n;
            fds[n] = (PollFd){dgram, POLLIN, 0};
            owner[n++] = 0;
        }
        long lst = -1;
        if (!stopping && used < CONNS) {
            lst = n;
            fds[n] = (PollFd){(int)tcp, POLLIN, 0};
            owner[n++] = 0;
        }
        if (wait < 0) wait = 0;
        long ts[2] = {wait / 1000, wait % 1000 * 1000000};
        long r = vo_syscall5(SYS_ppoll, (long)fds, n, (long)ts, 0, 8);
        if (r < 0 && r != -4) vo_syscall1(SYS_exit_group, 0);
        for (long k = 0; k < n; k++) {
            Conn *c = owner[k];
            if (!c || !fds[k].revents || c->tcp < 0) continue;
            if (fds[k].fd == c->plain && (fds[k].revents & POLLHUP) && !c->hup) {
                c->hup = 1;
                c->deadline = sys_clock_ms() + READ_MS;
            }
            int alive = c->open ? conn_pump(c) : conn_shake(c, dgram);
            if (!alive) conn_end(c, 1);
        }
        for (int i = 0; i < CONNS; i++) { /* sessions with decrypted bytes waiting: no poll would wake them */
            Conn *c = &conns[i];
            if (c->tcp >= 0 && c->open && !c->tls_eof && !c->tp_len && tls_pending(c->s) > 0 && !conn_pump(c)) conn_end(c, 1);
        }
        if (stop >= 0 && fds[stop].revents) { /* (left unread: every terminator sees it) */
            stopping = 1;
            continue;
        }
        if (lst >= 0 && fds[lst].revents) {
            for (int i = 0; i < CONNS; i++) {
                Conn *c = &conns[i];
                if (c->tcp >= 0) continue;
                char addr[16] = {0};
                int alen = sizeof addr;
                long fd = vo_syscall4(SYS_accept4, tcp, (long)addr, (long)&alen, SOCK_NONBLOCK | SOCK_CLOEXEC);
                if (fd < 0) break;
                mem_copy(c->addr, addr, sizeof addr);
                int one = 1;
                vo_syscall6(SYS_setsockopt, fd, 6 /* IPPROTO_TCP */, 1 /* TCP_NODELAY */, (long)&one, sizeof one, 0);
                c->s = tls_server_open(fd, cur_pair, 1, 1);
                if (!c->s) { /* the TLS memory is full: refused */
                    sys_close((int)fd);
                    continue;
                }
                c->tcp = (int)fd;
                c->plain = -1;
                c->pair = cur_pair;
                c->open = c->tls_eof = c->plain_eof = c->hup = 0;
                c->tp_len = c->pt_len = 0;
                c->deadline = sys_clock_ms() + READ_MS;
                if (!conn_shake(c, dgram)) conn_end(c, 0);
            }
        }
        now = sys_clock_ms();
        if (now >= next_check) {
            next_check = now + CHECK_MS;
            check_files(p, first);
            long day = sys_clock_real_ms() / 86400000;
            if (first && day != last_warn_day) {
                last_warn_day = day;
                warn_expiry(cur_pair, str_from_cstr(p->cert));
            }
        }
    }
}

/* The descriptor a server's accept site should wait on for listener: listener itself, or, when it was
 * opened for a TLS address, the receiving end of the terminators (started once, count of them). */
long tls_front_listener(long listener, long count)
{
    if (front_fd >= 0) return front_fd;
    if (listener != front_tcp || front_pair < 0 || !pairs[front_pair].pair) return listener;
    long cpus = 1;
    unsigned long mask[16] = {0};
    long got = vo_syscall3(SYS_sched_getaffinity, 0, sizeof mask, (long)mask);
    if (got > 0) {
        cpus = 0;
        for (long w = 0; w < got / 8; w++)
            for (unsigned long b = mask[w]; b; b &= b - 1) cpus++;
    }
    if (count > cpus) count = cpus;
    if (count > FRONTS) count = FRONTS;
    if (count < 1) count = 1;
    int sv[2];
    if (vo_syscall4(SYS_socketpair, AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0, (long)sv) < 0) return listener;
    long parent = sys_getpid();
    Pair *p = &pairs[front_pair];
    for (long i = 0; i < count; i++) {
        long pid = sys_fork();
        if (pid == 0) {
            sys_die_with_parent(parent);
            term_forget();
            window_forget();
            workers_forget();
            for (int fd = 3; fd < 1024; fd++) /* only the listener and the server's socket */
                if (fd != (int)listener && fd != sv[1]) sys_close(fd);
            front_main(listener, sv[1], p, i == 0);
        }
        front_pid[nfront++] = pid;
    }
    sys_close(sv[1]);
    sys_close((int)listener); /* the terminators accept; the server takes their sockets */
    front_listener = listener;
    if (!p->used) { /* the key is the terminators' only */
        tls_pair_free(p->pair);
        p->pair = 0;
    }
    front_fd = sv[0];
    vo_syscall3(SYS_fcntl, front_fd, 4 /* F_SETFL */, O_NONBLOCK);
    return front_fd;
}

/* fd is the server's listener on a TLS address: as it was opened (serve keeps that number, though the
 * terminators have it), or their socket. */
int tls_front_is(long fd)
{
    return front_fd >= 0 && (fd == front_fd || fd == front_listener);
}

/* A process forked from the server (a worker): its copy of the server's socket closed; the terminators
 * are the server's. */
void tls_front_forget(void)
{
    if (front_fd >= 0) sys_close(front_fd);
    front_fd = -1;
    nfront = 0;
}

/* The server stops, its connections closed: the terminators send what they still hold of its responses, until
 * end or a signal on sig, and are gone when this returns. */
void tls_front_stop(long end, long sig)
{
    if (front_fd >= 0) {
        vo_syscall6(SYS_sendto, front_fd, (long)"", 1, MSG_DONTWAIT | MSG_NOSIGNAL, 0, 0);
        sys_close(front_fd); /* (connections it never took end) */
    }
    front_fd = -1;
    for (long i = 0; i < nfront; i++) {
        int st;
        while (vo_syscall4(SYS_wait4, front_pid[i], (long)&st, 1 /* WNOHANG */, 0) == 0) {
            if (sys_clock_ms() < end && sys_wait_fd(sig, POLLIN, 5) <= 0) continue;
            end = 0;
            sys_kill(front_pid[i]);
            sys_wait(front_pid[i], &st);
            break;
        }
    }
    nfront = 0;
    front_tcp = front_pair = front_listener = -1;
}
