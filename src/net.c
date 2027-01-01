/* Plain HTTP for std.http (spec 007 US5, research R9): `__http_exchange(host, port, request)`
 * resolves the host (an IPv4 literal, /etc/hosts, then one DNS query), connects, sends the request
 * and reads the response until the server closes, every wait bounded by the --timeout deadline
 * (R0009). Recording and replay wrap it (io_http_exchange, src/replay.c).
 * ponytail: IPv4 and the first nameserver of /etc/resolv.conf only; IPv6, search domains and several
 * servers when someone needs them. Connections are kept between requests (net_exchange). */
#include "vo.h"

#define AF_INET 2
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOCK_NONBLOCK 0x800 /* O_NONBLOCK on x86-64, ARM64 and RISC-V */
#define MSG_NOSIGNAL 0x4000 /* no SIGPIPE: the toolchain has no signal handlers */
#define POLLIN 1
#define POLLOUT 4
#define E_AGAIN 11
#define E_INPROGRESS 115
#define E_ISCONN 106
#define E_CONNREFUSED 111
#define MAX_RESPONSE (16L << 20) /* ponytail: 16 MiB, the documented cap */
#define DNS_TRIES 3
#define DNS_WAIT_MS 2000

long net_timeout_next;
long net_cap_ms;
long net_capped;
long net_cap_len; /* that limit's length, for a fixed clock (spec 162) */
int net_kind; /* spec 039: why the last net_open failed (NET_*), for std.tcp's typed errors */

/* Waits for events on fd: 1 when ready, 0 after cap_ms (cap_ms < 0: no cap of its own). The run's
 * deadline is the outer bound: past it, the run stops with R0009 at the current call. A request's
 * own timeout (net_cap_ms) ends the wait with 0 and net_capped set: the caller gives up with an err. */
static long net_owned = -1; /* a socket only this file holds: closed before R0009 leaves it (net_wait_own) */

static void net_timeout(void)
{
    if (net_owned >= 0) sys_close((int)net_owned);
    net_owned = -1;
    rt_timeout((Node *)cur_node);
}

/* Spec 063 (research R5): while a handler holds a taken connection, every wait also watches net_wake_fd
 * (a worker's socket pair, or serve's signal descriptor); the first time it is readable the wait ends
 * as if its limit had passed, net_stop_seen() says why once, and the wake is off from then on. */
long net_wake_fd = -1;
int net_wake_consume; /* read the byte that woke us (a worker's pair; not serve's signals) */
static int net_woken, net_stopped;

void net_wake_set(long fd, int consume)
{
    net_wake_fd = fd;
    net_wake_consume = consume;
    net_woken = net_stopped = 0;
}

/* Before a send: 1 (once) when the wake has come, without waiting. */
int net_wake_check(void)
{
    if (net_wake_fd < 0 || net_woken || !sys_wait_fd(net_wake_fd, 1, 0)) return 0;
    net_woken = 1;
    if (net_wake_consume) {
        char b;
        sys_read(net_wake_fd, &b, 1);
        sw_stop_consumed(); /* spec 072: stopping() still says so */
    }
    return 1;
}

int net_stop_seen(void)
{
    int r = net_stopped;
    net_stopped = 0;
    return r;
}

/* The wake came: spec 120's stop (stopping() is now true), or a worker's pair or serve's signal (spec 063). */
static void net_wake_seen(void)
{
    if (net_wake_fd == stop_wake_fd()) {
        net_woken = 1;
        stop_poll();
        return;
    }
    net_woken = net_stopped = 1;
    if (net_wake_consume) {
        char b;
        sys_read(net_wake_fd, &b, 1);
        sw_stop_consumed(); /* spec 072 */
    }
}

static long net_wait_both(long fd, int events, long ms)
{
    struct {
        int fd;
        short events, revents;
    } p[2] = {{(int)fd, (short)events, 0}, {(int)net_wake_fd, 1 /* POLLIN */, 0}};
    long ts[2] = {ms / 1000, ms % 1000 * 1000000};
    long r;
    do r = vo_syscall5(SYS_ppoll, (long)p, 2, ms < 0 ? 0 : (long)ts, 0, 8);
    while (r == -4); /* EINTR, as in sys_wait_fd */
    if (r > 0 && p[1].revents) {
        net_wake_seen();
        return -1; /* as at the wait's limit: timed_out */
    }
    return r > 0;
}

/* Spec 121 (std.tcp's wait): one ppoll on the n sockets in p (the caller's array has room for one more,
 * the wake), within cap_ms and the run's deadline (R0009 past it). The number ready, 0 at the limit
 * (an interrupted wait goes on), -1 at the wake (as net_wait: the wait ends as at its limit). */
long net_wait_many(NetPoll *p, long n, long cap_ms)
{
    long end = sys_clock_ms() + cap_ms;
    long k = n;
    if (net_wake_fd >= 0 && !net_woken) p[k++] = (NetPoll){(int)net_wake_fd, 1 /* POLLIN */, 0};
    for (;;) {
        long wait = end - sys_clock_ms();
        if (deadline_ms) {
            long left = deadline_ms - sys_clock_ms();
            if (left <= 0) net_timeout();
            if (left < wait) wait = left;
        }
        if (wait < 0) wait = 0;
        long ts[2] = {wait / 1000, wait % 1000 * 1000000};
        long r = vo_syscall5(SYS_ppoll, (long)p, k, (long)ts, 0, 8);
        if (r > 0 && k > n && p[n].revents) {
            net_wake_seen();
            return -1;
        }
        if (r > 0) return r;
        if (deadline_ms && sys_clock_ms() >= deadline_ms) net_timeout();
        if (r == 0 || sys_clock_ms() >= end) {
            clock_waited(cap_ms);
            return 0;
        }
    }
}

/* Waits at most ms (< 0: no limit) for fd or the wake: 1 fd is ready, 0 the limit, -1 the wake. */
int net_wait_fd(long fd, int events, long ms)
{
    if (ms) out_flush(); /* spec 163: what was printed is seen before the wait, and not lost in it */
    return net_wake_fd >= 0 && !net_woken ? (int)net_wait_both(fd, events, ms) : sys_wait_fd(fd, events, ms) != 0;
}

/* The running call's own limit has passed. */
void net_cap_passed(void)
{
    if (!net_capped) clock_waited(net_cap_len);
    net_capped = 1;
}

int net_wait(long fd, int events, long cap_ms)
{
    long wait = cap_ms;
    if (deadline_ms) {
        long left = deadline_ms - sys_clock_ms();
        if (left <= 0) net_timeout();
        if (wait < 0 || left < wait) wait = left;
    }
    if (net_cap_ms) {
        long left = net_cap_ms - sys_clock_ms();
        if (left <= 0) {
            net_cap_passed();
            return 0;
        }
        if (wait < 0 || left < wait) wait = left;
    }
    int r = net_wait_fd(fd, events, wait);
    if (r < 0) {
        net_capped = 1;
        return 0;
    }
    if (r) return 1;
    if (deadline_ms && sys_clock_ms() >= deadline_ms) net_timeout();
    if (net_cap_ms && sys_clock_ms() >= net_cap_ms) net_cap_passed();
    return 0;
}

/* net_wait on a socket that no table holds: R0009 raised while waiting closes it (it leaked: a
 * server whose handler timed out on a slow peer ran out of descriptors). */
static int net_wait_own(long fd, int events, long cap_ms)
{
    net_owned = fd;
    int r = net_wait(fd, events, cap_ms);
    net_owned = -1;
    return r;
}

/* The err of a request that ran into its own timeout. */
Variant *net_timed_out(Str *host, long port)
{
    return net_err("the request to $1 timed out", host, port);
}

/* Parses a dotted IPv4 address (four decimal parts 0..255) of n bytes; 1 when it is one. */
int parse_ipv4(char *s, long n, uint8_t *out)
{
    long part = 0, value = -1;
    for (long i = 0; i <= n; i++) {
        if (i == n || s[i] == '.') {
            if (value < 0 || part > 3) return 0;
            out[part++] = (uint8_t)value;
            value = -1;
        } else if (s[i] >= '0' && s[i] <= '9') {
            value = (value < 0 ? 0 : value * 10) + (s[i] - '0');
            if (value > 255) return 0;
        } else {
            return 0;
        }
    }
    return part == 4;
}

static int net_space(int c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

static int lower_eq(char *a, long n, Str *b)
{
    if (n != b->len) return 0;
    for (long i = 0; i < n; i++) {
        int x = (unsigned char)a[i], y = (unsigned char)b->data[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return 1;
}

/* The first IPv4 address /etc/hosts gives host; 1 when found. */
static int hosts_lookup(Str *host, uint8_t *out)
{
    char *text;
    long n = read_whole_file("/etc/hosts", &text);
    if (n < 0) return 0;
    char *p = text, *end = text + n;
    while (p < end) {
        char *le = p;
        while (le < end && *le != '\n' && *le != '#') le++;
        char *q = p, *addr = 0; /* the line's first word is the address, the others are names */
        long addr_len = 0;
        while (q < le) {
            while (q < le && net_space((unsigned char)*q)) q++;
            char *w = q;
            while (q < le && !net_space((unsigned char)*q)) q++;
            if (q == w) break;
            if (!addr) {
                addr = w;
                addr_len = q - w;
            } else if (lower_eq(w, q - w, host) && parse_ipv4(addr, addr_len, out)) {
                return 1;
            }
        }
        while (le < end && *le != '\n') le++; /* past a comment */
        p = le + 1;
    }
    return 0;
}

/* The first `nameserver` of /etc/resolv.conf that is an IPv4 address; 1 when there is one. */
static int resolver(uint8_t *out)
{
    char *text;
    long n = read_whole_file("/etc/resolv.conf", &text);
    if (n < 0) return 0;
    char *p = text, *end = text + n;
    while (p < end) {
        char *le = p;
        while (le < end && *le != '\n') le++;
        if (le - p > 11 && mem_eq(p, "nameserver", 10) && net_space((unsigned char)p[10])) {
            char *a = p + 10;
            while (a < le && net_space((unsigned char)*a)) a++;
            char *b = a;
            while (b < le && !net_space((unsigned char)*b)) b++;
            if (parse_ipv4(a, b - a, out)) return 1;
        }
        p = le + 1;
    }
    return 0;
}

static long net_socket(int type)
{
    return vo_syscall3(SYS_socket, AF_INET, type | SOCK_NONBLOCK | 0x80000 /* SOCK_CLOEXEC */, 0);
}

static long net_connect(long fd, uint8_t *addr, long port)
{
    SockAddrIn sa = {AF_INET, {(uint8_t)(port >> 8), (uint8_t)port}, {addr[0], addr[1], addr[2], addr[3]}, {0}};
    return vo_syscall3(SYS_connect, fd, (long)&sa, sizeof sa);
}

/* One DNS A query for host to the resolver: 1 with the address, 0 for "no such host", -1 when
 * no usable answer came (no server, no reply, an error reply). */
static int dns_lookup(Str *host, uint8_t *out)
{
    uint8_t ns[4];
    if (!resolver(ns)) return -1;
    uint8_t q[512]; /* the query: header, QNAME, QTYPE A, QCLASS IN */
    static const uint8_t head[12] = {0x76, 0x6f, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0};
    mem_copy((char *)q, (char *)head, 12);
    vo_syscall3(SYS_getrandom, (long)q, 2, 0); /* spec 013 (L8): a random ID (the fixed one if it fails) */
    long n = 12, label = 0;
    for (long i = 0; i <= host->len; i++) {
        if (i == host->len || host->data[i] == '.') {
            long len = i - label;
            if (len < 1 || len > 63 || n + len + 6 > 512) return 0; /* not a host name */
            q[n++] = (uint8_t)len;
            mem_copy((char *)q + n, host->data + label, len);
            n += len;
            label = i + 1;
        }
    }
    q[n++] = 0;
    q[n++] = 0;
    q[n++] = 1; /* A */
    q[n++] = 0;
    q[n++] = 1; /* IN */
    long fd = net_socket(SOCK_DGRAM);
    if (fd < 0) return -1;
    int found = -1;
    if (net_connect(fd, ns, 53) >= 0) {
        uint8_t r[512];
        for (int t = 0; t < DNS_TRIES && found < 0; t++) {
            if (vo_syscall6(SYS_sendto, fd, (long)q, n, MSG_NOSIGNAL, 0, 0) != n) break;
            if (!net_wait_own(fd, POLLIN, DNS_WAIT_MS)) { /* no reply yet: ask again */
                if (net_capped) break;
                continue;
            }
            long got = vo_syscall6(SYS_recvfrom, fd, (long)r, sizeof r, 0, 0, 0);
            /* our ID, a reply, and our question echoed (spec 013, L8) */
            if (got < n || r[0] != q[0] || r[1] != q[1] || !(r[2] & 0x80) || r[4] || r[5] != 1 ||
                !mem_eq((char *)r + 12, (char *)q + 12, n - 12))
                continue;
            int rcode = r[3] & 15;
            if (rcode == 3) { /* NXDOMAIN */
                found = 0;
                break;
            }
            if (rcode) break;
            long qd = r[4] << 8 | r[5], an = r[6] << 8 | r[7], p = 12;
            for (long k = 0; k < qd + an && p < got; k++) {
                while (p < got && r[p]) { /* the name: labels, or a compression pointer */
                    if ((r[p] & 0xc0) == 0xc0) {
                        p++;
                        break;
                    }
                    p += r[p] + 1;
                }
                p++;
                if (k < qd) { /* a question: QTYPE, QCLASS */
                    p += 4;
                    continue;
                }
                if (p + 10 > got) break;
                long type = r[p] << 8 | r[p + 1], cls = r[p + 2] << 8 | r[p + 3], rdlen = r[p + 8] << 8 | r[p + 9];
                p += 10;
                if (type == 1 && cls == 1 && rdlen == 4 && p + 4 <= got) {
                    mem_copy((char *)out, (char *)r + p, 4);
                    found = 1;
                    break;
                }
                p += rdlen;
            }
            if (found < 0) found = 0; /* an answer without an address */
        }
    }
    sys_close((int)fd);
    return found;
}

Variant *net_err(char *tmpl, Str *host, long port)
{
    SB *sb = sb_new();
    sb_str(sb, host);
    sb_byte(sb, ':');
    int_to_dec(sb, port);
    return make_result(1, (long)msg(tmpl, sb_finish(sb), 0, 0));
}

/* Resolves host and connects to port (spec 019: shared by HTTP and HTTPS): the connected,
 * non-blocking socket, or -1 with *err set to the err result saying why. */
/* Spec 132: host's IPv4 address in addr (an address, /etc/hosts, then DNS within the exchange's limit):
 * 1, or 0 with *err the err result and net_kind why. Shared by net_open and std.udp. */
int net_lookup(Str *host, long port, uint8_t *addr, Variant **err)
{
    if (parse_ipv4(host->data, host->len, addr) || hosts_lookup(host, addr)) return 1;
    GC_ROOT(&host);
    int r = dns_lookup(host, addr);
    if (net_capped) {
        net_kind = NET_TIMED_OUT;
        *err = net_timed_out(host, port);
    } else if (r <= 0) {
        net_kind = NET_NOT_FOUND;
        *err = make_result(1, (long)msg(r == 0 ? "unknown host `$1`" : "cannot resolve `$1`: no answer from a name server",
                                        host, 0, 0));
    }
    GC_UNROOT(1);
    return r > 0 && !net_capped;
}

/* Spec 132: a non-blocking UDP socket, or a negative errno. */
long net_udp_socket(void)
{
    return net_socket(2 /* SOCK_DGRAM */);
}

/* Spec 153: whether addr is one that the whole internet can reach. The rest is in IANA's registry of
 * special-purpose IPv4 addresses (read 2026-12-30), and multicast. 192.0.0.0/24 is refused whole, with the two
 * anycast addresses in it. When std.http connects over IPv6, that registry's ranges must come here in the same
 * change, with the addresses that hold an IPv4 one (::ffff:0:0/96, 64:ff9b::/96, 2002::/16). */
static int ipv4_public(const uint8_t *addr)
{
    static const struct {
        uint8_t net[4];
        int bits;
    } refused[] = {
        {{0, 0, 0, 0}, 8},       /* this network */
        {{10, 0, 0, 0}, 8},      /* private */
        {{100, 64, 0, 0}, 10},   /* shared by a carrier's customers */
        {{127, 0, 0, 0}, 8},     /* this machine */
        {{169, 254, 0, 0}, 16},  /* link-local: a cloud's metadata address */
        {{172, 16, 0, 0}, 12},   /* private */
        {{192, 0, 0, 0}, 24},    /* protocol assignments */
        {{192, 0, 2, 0}, 24},    /* documentation */
        {{192, 88, 99, 0}, 24},  /* 6to4 relays, deprecated */
        {{192, 168, 0, 0}, 16},  /* private */
        {{198, 18, 0, 0}, 15},   /* benchmarks */
        {{198, 51, 100, 0}, 24}, /* documentation */
        {{203, 0, 113, 0}, 24},  /* documentation */
        {{224, 0, 0, 0}, 3},     /* multicast (224/4), reserved and broadcast (240/4) */
    };
    uint32_t a = (uint32_t)addr[0] << 24 | (uint32_t)addr[1] << 16 | (uint32_t)addr[2] << 8 | addr[3];
    for (long i = 0; i < (long)(sizeof refused / sizeof refused[0]); i++) {
        const uint8_t *n = refused[i].net;
        uint32_t net = (uint32_t)n[0] << 24 | (uint32_t)n[1] << 16 | (uint32_t)n[2] << 8 | n[3];
        if ((a ^ net) >> (32 - refused[i].bits) == 0) return 0;
    }
    return 1;
}

/* public_only (spec 153): the address found is refused unless ipv4_public; it is the one connected to. */
long net_open(Str *host, long port, int public_only, Variant **err)
{
    GC_ROOT(&host);
    uint8_t addr[4];
    *err = 0;
    if (!net_lookup(host, port, addr, err)) {
        GC_UNROOT(1);
        return -1;
    }
    if (public_only && !ipv4_public(addr)) { /* (which address it was stays out of the text) */
        net_kind = NET_NOT_PUBLIC;
        *err = make_result(1, (long)msg("`$1` does not lead to a public address", host, 0, 0));
        GC_UNROOT(1);
        return -1;
    }
    long fd = net_socket(SOCK_STREAM);
    if (fd < 0) {
        net_kind = NET_OTHER;
        *err = make_err("cannot open a socket");
        GC_UNROOT(1);
        return -1;
    }
    long c = net_connect(fd, addr, port);
    if (c == -E_INPROGRESS) { /* wait, then ask again: 0 or EISCONN when connected */
        net_wait_own(fd, POLLOUT, -1);
        c = net_connect(fd, addr, port);
        if (c == -E_ISCONN) c = 0;
    }
    if (c < 0) {
        sys_close((int)fd);
        net_kind = net_capped ? NET_TIMED_OUT : c == -E_CONNREFUSED ? NET_REFUSED : c == -101 || c == -113 ? NET_UNREACHABLE : NET_OTHER;
        *err = net_capped ? net_timed_out(host, port) : net_err(c == -E_CONNREFUSED ? "connection refused by $1" : "cannot connect to $1", host, port);
        GC_UNROOT(1);
        return -1;
    }
    GC_UNROOT(1);
    return fd;
}

/* ---- one exchange, on a connection of its own or a kept one ----
 * A request text ends its second header with `Connection: close` (std/http.vo, fetch.c), and that is
 * what a recording holds. On the wire the line is left out, the response is read to its end by its
 * length or chunks, and the connection is kept for the next request to the same host and port, for at
 * most KEEP_MS (servers close idle connections after 5 s or more).
 * Some servers close after every response without saying so, and a request sent just before that close
 * is acknowledged by TCP and then lost: for a method other than GET that is an err, never a second
 * send. Such a request therefore uses a kept connection only once it is proven: its server answered
 * `Connection: keep-alive`, the connection has carried two requests, or (spec 080) it stayed open for
 * PROBATION_MS after its response. An unproven connection is watched until then when such a request
 * wants it: a server that closes after each response does so within that time (the wait ends there,
 * and the request takes a new connection); one that keeps connections is proven once and reused, so a
 * client that only sends POSTs keeps its connections too.
 * A kept connection the server closed meanwhile shows as a failure before the first response byte.
 * The request is then sent once more on a new connection when it is a GET, or when it did not reach
 * the server's program: it ended before the server acknowledged the request (net_unacked). Otherwise
 * (the server took the request and closed or reset the connection without an answer) any other method
 * gives the err: it may have been carried out.
 * ponytail: KEEP_MAX connections, the oldest gives way; HEAD is never kept (its response has a length
 * and no body); a chunked body is decoded here only to find its end, and again by the caller. */
#define KEEP_MAX 4
#define KEEP_MS 4000
#define PROBATION_MS 50
typedef struct Kept {
    Str *host; /* 0: free (a global: a collector root) */
    long port, fd, since;
    void *tls;  /* the TLS session, 0 for plain HTTP */
    int proven; /* its server keeps connections: any method may use it */
} Kept;
static Kept kept[KEEP_MAX];

static void kept_close(Kept *k)
{
    if (k->tls) tls_close(k->tls, 0);
    sys_close((int)k->fd);
    *k = (Kept){0};
}

/* In a forked child. */
void net_kept_forget(void)
{
    for (int i = 0; i < KEEP_MAX; i++)
        if (kept[i].host) kept_close(&kept[i]);
}

/* A kept connection to host:port (any: also one not proven), taken out of the table: 1 with *fd and
 * *session. Those kept too long, closed by their server or with unexpected bytes waiting are closed on
 * the way. Without any, an unproven connection is watched until PROBATION_MS after its response; still
 * open then, it is proven. */
static int kept_take(Str *host, long port, int tls, int any, long *fd, void **session)
{
    long now = sys_clock_ms();
    int found = 0;
    for (int i = 0; i < KEEP_MAX; i++) {
        Kept *k = &kept[i];
        if (!k->host) continue;
        if (now - k->since > KEEP_MS || sys_wait_fd(k->fd, POLLIN, 0)) {
            kept_close(k);
        } else if (!found && !k->tls == !tls && k->port == port && str_eq(k->host, host)) {
            long wait = k->since + PROBATION_MS - now;
            if (!any && !k->proven && wait > 0 && sys_wait_fd(k->fd, POLLIN, wait)) {
                kept_close(k); /* its server closed it after the response: not kept by the server */
                continue;
            }
            *fd = k->fd;
            *session = k->tls;
            *k = (Kept){0};
            found = 1;
        }
    }
    return found;
}

static void kept_put(Str *host, long port, long fd, void *session, int proven)
{
    Kept *k = &kept[0];
    for (int i = 0; i < KEEP_MAX && k->host; i++)
        if (!kept[i].host || kept[i].since < k->since) k = &kept[i];
    if (k->host) kept_close(k);
    *k = (Kept){host, port, fd, sys_clock_ms(), session, proven};
}

/* 0 when all n bytes are sent, or TLS_CAPPED, TLS_DEADLINE, TLS_TAMPERED, TLS_FAILED. */
static long ex_write(long fd, void *session, char *data, long n)
{
    if (session) return tls_write(session, data, n);
    for (long sent = 0; sent < n;) {
        long w = vo_syscall6(SYS_sendto, fd, (long)data + sent, n - sent, MSG_NOSIGNAL, 0, 0);
        if (w == -E_AGAIN) {
            net_wait_own(fd, POLLOUT, -1);
            if (net_capped) return TLS_CAPPED;
            continue;
        }
        if (w <= 0) return TLS_FAILED;
        sent += w;
    }
    return 0;
}

/* The bytes read (up to n), 0 when the server closed, or a code as ex_write. */
static long ex_read(long fd, void *session, char *buf, long n)
{
    if (session) return tls_read(session, buf, n);
    for (;;) {
        long got = vo_syscall6(SYS_recvfrom, fd, (long)buf, n, 0, 0, 0);
        if (got != -E_AGAIN) return got < 0 ? TLS_FAILED : got;
        net_wait_own(fd, POLLIN, -1);
        if (net_capped) return TLS_CAPPED;
    }
}

/* 1 when sb holds a whole response (after any 1xx responses, from *off on) or one that is malformed
 * (the caller's framing says how); *reuse: the connection can carry another request (2: the server
 * said it keeps it). 0: read on. */
static int response_whole(HttpFrame *f, SB *sb, long *off, int *reuse)
{
    *reuse = 0;
    for (;;) {
        char *p = sb->ptr + *off;
        long n = sb->len - *off;
        int plain = f->head && !f->chunked && f->length >= 0; /* its end is known: no framing call (it copies) */
        if (plain && n < f->head + f->length) return 0;
        if (!plain) {
            long st = http_frame(f, p, n, 0, 1);
            if (st == -413) return 0; /* too large: read on, to the cap and its err (the frame stays as it is) */
            if (st < 0) return 1;
            if (st == 0) return 0;
        }
        long end = f->chunked ? f->at : f->head + f->length;
        if (n >= 12 && p[9] == '1' && !mem_eq(p + 9, "101", 3)) { /* 100 Continue, 103: the response follows */
            *off += end;
            *f = (HttpFrame){0};
            continue;
        }
        *reuse = n == end && mem_eq(p, "HTTP/1.1 ", 9) && !http_head_connection(p, f->head, "close");
        if (*reuse) *reuse += http_head_connection(p, f->head, "keep-alive");
        return 1;
    }
}

/* 1 when the peer has not acknowledged everything sent on fd. Asked when a kept connection ended
 * without a response: the server's end was closed before the request arrived (a closed end
 * acknowledges nothing; the end-of-stream it sent earlier does not cover the request). */
static int net_unacked(long fd)
{
    uint32_t info[26] = {0}; /* struct tcp_info up to tcpi_total_retrans; [6] is tcpi_unacked */
    int len = sizeof info;
    if (vo_syscall5(SYS_getsockopt, fd, 6 /* SOL_TCP */, 11 /* TCP_INFO */, (long)info, (long)&len) < 0) return 0;
    return info[6] != 0;
}

/* The exchange on the connected socket fd (session: its TLS session). keep: the connection may be
 * kept; reused: it was. *stale: it failed before any response byte on a reused connection (2: and the
 * request did not reach the server's program). */
static Variant *exchange_on(long fd, void *session, Str *host, long port, Str *wire, int keep, int reused, int *stale)
{
    GC_ROOT(&host);
    GC_ROOT(&wire);
    Variant *result = 0;
    GC_ROOT(&result);
    SB *sb = sb_new();
    GC_ROOT(&sb);
    HttpFrame f = {0};
    GC_ROOT(&f.body);
    GC_ROOT(&f.out);
    long off = 0;
    int whole = 0, reuse = 0;
    char buf[16384];
    long r = ex_write(fd, session, wire->data, wire->len);
    if (r == TLS_TAMPERED) result = net_err("the connection to $1 was tampered with", host, port);
    if (r == TLS_FAILED) result = net_err("the connection to $1 failed while sending", host, port);
    while (!r) { /* the response: to its end when the connection may be kept, else until the server closes */
        r = ex_read(fd, session, buf, sizeof buf);
        if (r == 0) break;
        if (r == TLS_TAMPERED) result = net_err("the connection to $1 was tampered with", host, port);
        if (r == TLS_FAILED) result = net_err("the connection to $1 failed while reading", host, port);
        if (r < 0) break;
        if (sb->len + r > MAX_RESPONSE) {
            r = TLS_FAILED;
            result = net_err("the response from $1 is larger than 16 MiB", host, port);
            break;
        }
        sb_bytes(sb, buf, r);
        r = 0;
        if (keep && (whole = response_whole(&f, sb, &off, &reuse))) break;
    }
    /* a reset alone does not show the request was not taken: a server that acted on it and then closed
       with bytes unread resets too (bug sweep 2, finding 16: a POST was carried out twice) */
    *stale = reused && !sb->len && (r == 0 || r == TLS_FAILED) ? 1 + net_unacked(fd) : 0;
    if (*stale && !result) result = net_err("the connection to $1 failed while reading", host, port);
    if (whole && reuse) {
        kept_put(host, port, fd, session, reuse == 2 || reused);
    } else {
        if (session) tls_close(session, r == 0);
        sys_close((int)fd);
    }
    if (r == TLS_DEADLINE) rt_timeout((Node *)cur_node); /* R0009, after everything was freed */
    if (net_capped) result = net_timed_out(host, port);
    if (!result) result = make_result(0, (long)sb_finish(sb));
    GC_UNROOT(6);
    return result;
}

/* result[str]: the raw response of request (over a verified TLS connection when tls), or err with the
 * reason. The host is not checked here: the caller (io_exchange) checks it against the running grant
 * first; with TLS no request byte is sent before the server's certificate is verified. */
Variant *net_exchange(Str *host, long port, Str *request, int tls)
{
    static const char close_line[] = "\r\nConnection: close\r\n";
    long cl = sizeof close_line - 1;
    GC_ROOT(&host);
    GC_ROOT(&request);
    Str *wire = request; /* what is sent: the request without its `Connection: close` line, when there */
    GC_ROOT(&wire);
    Variant *result = 0;
    GC_ROOT(&result);
    int keep = 0, get = request->len > 4 && mem_eq(request->data, "GET ", 4);
    for (long i = 0; i + cl <= request->len && !mem_eq(request->data + i, "\r\n\r\n", 4); i++) {
        if (!mem_eq(request->data + i, (char *)close_line, cl)) continue;
        if (request->len > 5 && mem_eq(request->data, "HEAD ", 5)) break;
        SB *sb = sb_new();
        GC_ROOT(&sb);
        sb_bytes(sb, request->data, i + 2);
        sb_bytes(sb, request->data + i + cl, request->len - i - cl);
        wire = sb_finish(sb);
        GC_UNROOT(1);
        keep = 1;
        break;
    }
    for (int again = 0;; again = 1) {
        long fd = -1;
        void *session = 0;
        int reused = keep && !again && kept_take(host, port, tls, get, &fd, &session), stale = 0;
        if (!reused) {
            fd = net_open(host, port, 0, &result);
            if (fd >= 0 && tls && !(session = tls_open(fd, host, port, 1, 0, &result, 0))) {
                sys_close((int)fd);
                fd = -1;
            }
            if (fd < 0) break;
        }
        result = exchange_on(fd, session, host, port, wire, keep, reused, &stale);
        if (!stale || (stale == 1 && !get)) break;
    }
    GC_UNROOT(4);
    return result;
}

Variant *rt_http_exchange(Str *host, long port, Str *request)
{
    return net_exchange(host, port, request, 0);
}
