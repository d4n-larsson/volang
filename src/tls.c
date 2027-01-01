/* HTTPS for std.http (spec 019): vo's layer over the vendored Mbed TLS (third_party/mbedtls,
 * constitution 1.4.0). Every call into the library is in this file.
 *
 * The library runs without a C library through its own hooks (research R2): memory comes from one
 * mapped region through its buffer allocator, entropy from getrandom, wall-clock time from
 * clock_gettime. Its memory lives outside vo's collected heap, so the collector never sees it. */
#include "vo.h"

#include "mbedtls/memory_buffer_alloc.h"
#include "mbedtls/platform.h"
#include "mbedtls/platform_time.h"
#include "mbedtls/platform_util.h"
#include "psa/crypto.h"

/* ponytail: one 4 MiB region per process for the trust store (about 0.4 MiB for the 120 roots of a
 * common store) and connections (research R2, measured in implementation: the allocator zeroes the
 * whole region at startup, so 16 MiB cost 15 ms); grow it if a very large trust store needs more. */
#define TLS_ARENA (8L << 20) /* spec 039: 8 MiB, with room for the sessions std.tcp keeps open */

static int tls_ready;

/* ---- hooks the library calls (research R2) ---- */

/* Entropy for the random generator: getrandom, the whole buffer (EINTR and short reads looped). */
int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags, size_t *estimate_bits,
                                 unsigned char *output, size_t output_size)
{
    if (flags != 0) return PSA_ERROR_NOT_SUPPORTED;
    size_t got = 0;
    while (got < output_size) {
        long r = vo_syscall3(SYS_getrandom, (long)(output + got), (long)(output_size - got), 0);
        if (r == -4) continue; /* EINTR */
        if (r <= 0) return PSA_ERROR_INSUFFICIENT_ENTROPY;
        got += (size_t)r;
    }
    *estimate_bits = 8 * output_size;
    return 0;
}

/* Seconds since the Unix epoch, for certificate validity (the machine's clock: --clock-ms only
 * fixes the program's clock, research R9). */
static mbedtls_time_t tls_time(mbedtls_time_t *t)
{
    mbedtls_time_t now = (mbedtls_time_t)(sys_clock_real_ms() / 1000);
    if (t) *t = now;
    return now;
}

mbedtls_ms_time_t mbedtls_ms_time(void)
{
    return (mbedtls_ms_time_t)sys_clock_ms();
}

/* UTC calendar fields of a time (the days-to-civil algorithm, valid for every year after 1970). */
struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *tt, struct tm *tm_buf)
{
    long long t = (long long)*tt;
    long long days = t / 86400, secs = t % 86400;
    if (secs < 0) {
        secs += 86400;
        days--;
    }
    tm_buf->tm_hour = (int)(secs / 3600);
    tm_buf->tm_min = (int)(secs % 3600 / 60);
    tm_buf->tm_sec = (int)(secs % 60);
    tm_buf->tm_wday = (int)((days % 7 + 11) % 7); /* 1970-01-01 was a Thursday */
    long long z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    long long doe = z - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long long mp = (5 * doy + 2) / 153;
    long long d = doy - (153 * mp + 2) / 5 + 1;
    long long m = mp < 10 ? mp + 3 : mp - 9;
    long long y = yoe + era * 400 + (m <= 2);
    tm_buf->tm_year = (int)(y - 1900);
    tm_buf->tm_mon = (int)(m - 1);
    tm_buf->tm_mday = (int)d;
    static const int before[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    int leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    tm_buf->tm_yday = before[m - 1] + (int)d - 1 + (leap && m > 2);
    tm_buf->tm_isdst = 0;
    return tm_buf;
}

/* Maps the TLS memory and starts the library once per process (forked tasks inherit it). */
void tls_init(void)
{
    if (tls_ready) return;
    unsigned char *arena = (unsigned char *)vo_syscall6(SYS_mmap, 0, TLS_ARENA, 3 /* read, write */,
                                                       0x4022 /* private, anonymous, no reserve */, -1, 0);
    if ((long)arena < 0 && (long)arena > -4096) {
        out_cstr(2, "error[T0003]: cannot map memory for TLS\n");
        vo_exit(EXIT_INTERNAL);
    }
    mbedtls_memory_buffer_alloc_init(arena, TLS_ARENA);
    mbedtls_platform_set_time(tls_time);
    if (psa_crypto_init() != PSA_SUCCESS) {
        out_cstr(2, "error[T0003]: the TLS library could not start\n");
        vo_exit(EXIT_INTERNAL);
    }
    tls_ready = 1;
}

/* ---- trust anchors (research R5, R6) ---- */

#include "mbedtls/net_sockets.h" /* (its error codes only; vo has its own sockets) */
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"

static mbedtls_x509_crt anchors; /* the machine's store (first use) plus every --ca-file (startup) */
static int anchors_init, store_tried;
static const char *const store_paths[] = {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
                                          "/etc/ssl/cert.pem", 0};

/* Parses PEM (or DER) certificates of the file at path into the anchors: the number of certificates
 * read, or -1 when the file cannot be read. Certificates that do not parse are skipped. */
static long anchors_add_file(char *path)
{
    tls_init();
    if (!anchors_init) {
        mbedtls_x509_crt_init(&anchors);
        anchors_init = 1;
    }
    char *text;
    long len = read_whole_file(path, &text);
    if (len < 0) return -1;
    unsigned char *buf = mbedtls_calloc(1, (size_t)len + 1); /* PEM parsing wants a final NUL */
    if (!buf) return 0;
    mem_copy((char *)buf, text, len);
    long before = 0;
    for (mbedtls_x509_crt *c = &anchors; c && c->raw.len; c = c->next) before++;
    mbedtls_x509_crt_parse(&anchors, buf, (size_t)len + 1);
    mbedtls_free(buf);
    long after = 0;
    for (mbedtls_x509_crt *c = &anchors; c && c->raw.len; c = c->next) after++;
    return after - before;
}

/* --ca-file FILE, at startup: T0002 when it cannot be read, T0013 when it holds no certificate. */
void tls_add_ca_file(char *path)
{
    long n = anchors_add_file(path);
    Str *p = str_from_cstr(path);
    if (n < 0) {
        toolchain_error((int)opt_json, (int)report_fd, "T0002", msg("Cannot read the certificate file `$1`.", p, 0, 0), p);
        vo_exit(EXIT_NOINPUT);
    }
    if (n == 0) {
        toolchain_error((int)opt_json, (int)report_fd, "T0013",
                        msg("`$1` holds no certificate vo can read: give a PEM file with one or more `BEGIN CERTIFICATE` blocks.",
                            p, 0, 0), p);
        vo_exit(EXIT_USAGE);
    }
}

/* The machine's trust store, once per process: 1 when there are anchors to verify against. */
static int anchors_ready(void)
{
    if (!store_tried) {
        store_tried = 1;
        for (int i = 0; store_paths[i]; i++)
            if (anchors_add_file((char *)store_paths[i]) > 0) break;
    }
    return anchors_init && anchors.raw.len;
}

/* ---- one HTTPS exchange (research R3, R4, R7) ---- */

typedef struct TlsIo {
    long fd;
    int timed_out;   /* the --timeout deadline passed inside the library: R0009 after cleanup */
    int self_signed; /* the server's certificate is its own issuer (research R7) */
    int depth;       /* the deepest certificate of the chain verification saw */
    int is_ip;       /* the host is an IPv4 address: checked here, not sent as SNI (RFC 6066) */
    uint8_t ip[4];
    int nonblock;    /* spec 083: a terminator's session: would-block is the library's WANT_READ/WRITE */
    int want_write;  /* spec 083: its last would-block was a send */
    int hello_only;  /* spec 130: reads would block, so connect_pinned stops once its ClientHello is out */
    const char *pin; /* spec 128: the SHA-256 the server's certificate must have (32 bytes), or 0 */
    int pin_ok;      /* spec 128: it had */
    char pin_copy[32]; /* spec 130: pin points here (the handshake outlives the caller's) */
    char host[256];    /* spec 130: the host and port of a pinned session, for the err of its handshake */
    long host_len, port;
} TlsIo;

/* Spec 128: the trust anchors of a pinned connection, asked for each certificate of the chain: a certificate
 * whose SHA-256 is the pin is its own trusted root, and nothing else is trusted. Verification stays required:
 * the pinned certificate must be self-signed, its signature good and its dates current. */
static int tls_pin_ca(void *ctx, mbedtls_x509_crt const *child, mbedtls_x509_crt **candidates)
{
    TlsIo *io = ctx;
    char h[32];
    *candidates = 0;
    sha256((char *)child->raw.p, (long)child->raw.len, h);
    if (!mem_eq(h, (char *)io->pin, 32)) return 0;
    mbedtls_x509_crt *c = mbedtls_calloc(1, sizeof *c); /* freed by the library */
    if (!c) return -1;
    mbedtls_x509_crt_init(c);
    if (mbedtls_x509_crt_parse_der(c, child->raw.p, child->raw.len)) {
        mbedtls_x509_crt_free(c);
        mbedtls_free(c);
        return -1;
    }
    *candidates = c;
    return 0;
}

/* Called for each certificate of the chain being verified (the flags are left as they are): notes
 * whether the server sent a single certificate that issued itself. */
static int tls_verify_note(void *ctx, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
    (void)flags;
    TlsIo *io = ctx;
    if (io->pin) { /* spec 128: only the server's own certificate counts, by its hash */
        if (depth == 0) {
            char h[32];
            sha256((char *)crt->raw.p, (long)crt->raw.len, h);
            io->pin_ok = mem_eq(h, (char *)io->pin, 32);
        }
        return 0;
    }
    if (depth > io->depth) io->depth = depth;
    if (depth == 0)
        io->self_signed = crt->issuer_raw.len == crt->subject_raw.len &&
                          mem_eq((char *)crt->issuer_raw.p, (char *)crt->subject_raw.p, (long)crt->subject_raw.len);
    if (depth == 0 && io->is_ip) { /* an address must be one of the certificate's IP entries (RFC 9525) */
        int found = 0;
        for (const mbedtls_x509_sequence *s = &crt->subject_alt_names; s && !found; s = s->next)
            found = s->buf.tag == (MBEDTLS_ASN1_CONTEXT_SPECIFIC | 7) && s->buf.len == 4 &&
                    mem_eq((char *)s->buf.p, (char *)io->ip, 4);
        if (!found) *flags |= MBEDTLS_X509_BADCERT_CN_MISMATCH; /* (only ever adds a failure) */
    }
    return 0;
}

/* 1 when the run's deadline or the call's own limit has passed, noted as tls_wait notes it. */
static int tls_past(TlsIo *io)
{
    if (deadline_ms && sys_clock_ms() >= deadline_ms) io->timed_out = 1;
    else if (net_cap_ms && sys_clock_ms() >= net_cap_ms) net_cap_passed();
    else return 0;
    return 1;
}

/* Waits for the socket under the run's deadline; 0 when the deadline passed. */
static int tls_wait(TlsIo *io, int events)
{
    long wait = -1;
    if (deadline_ms) {
        wait = deadline_ms - sys_clock_ms();
        if (wait <= 0) {
            io->timed_out = 1;
            return 0;
        }
    }
    if (net_cap_ms) { /* the request's own timeout: an err, not R0009 */
        long left = net_cap_ms - sys_clock_ms();
        if (left <= 0) {
            net_cap_passed();
            return 0;
        }
        if (wait < 0 || left < wait) wait = left;
    }
    int r = net_wait_fd(io->fd, events, wait); /* (the program's stop ends it as its limit does) */
    if (r < 0) {
        net_capped = 1;
        return 0;
    }
    if (r) return 1;
    if (net_cap_ms && sys_clock_ms() >= net_cap_ms) {
        net_cap_passed();
        return 0;
    }
    io->timed_out = deadline_ms != 0;
    return !io->timed_out;
}

static int tls_send(void *ctx, const unsigned char *buf, size_t len)
{
    TlsIo *io = ctx;
    for (;;) {
        long w = vo_syscall6(SYS_sendto, io->fd, (long)buf, (long)len, 0x4000 /* MSG_NOSIGNAL */, 0, 0);
        if (w >= 0) return (int)w;
        if (w != -11) return MBEDTLS_ERR_NET_SEND_FAILED; /* not EAGAIN */
        if (io->nonblock) {
            io->want_write = 1;
            return MBEDTLS_ERR_SSL_WANT_WRITE;
        }
        if (!tls_wait(io, 4 /* POLLOUT */)) return MBEDTLS_ERR_SSL_TIMEOUT;
    }
}

static int tls_recv(void *ctx, unsigned char *buf, size_t len)
{
    TlsIo *io = ctx;
    if (io->hello_only) { /* spec 130: even when the server's answer is already there */
        io->want_write = 0;
        return MBEDTLS_ERR_SSL_WANT_READ;
    }
    /* Not only where it waits: the library reads on past session tickets and warnings, and a peer that sends
     * those faster than they are read never made it wait, so no limit ended the read (spec 153). */
    if (!io->nonblock && tls_past(io)) return MBEDTLS_ERR_SSL_TIMEOUT;
    for (;;) {
        long r = vo_syscall6(SYS_recvfrom, io->fd, (long)buf, (long)len, 0, 0, 0);
        if (r >= 0) return (int)r; /* 0: the peer closed */
        if (r != -11) return MBEDTLS_ERR_NET_RECV_FAILED;
        if (io->nonblock) {
            io->want_write = 0;
            return MBEDTLS_ERR_SSL_WANT_READ;
        }
        if (!tls_wait(io, 1 /* POLLIN */)) return MBEDTLS_ERR_SSL_TIMEOUT;
    }
}

/* The err for a failed handshake (research R7: the first row that applies wins). */
static Variant *tls_failure(mbedtls_ssl_context *ssl, TlsIo *io, int ret, Str *host, long port)
{
    uint32_t flags = mbedtls_ssl_get_verify_result(ssl);
    if (ret == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && flags != (uint32_t)-1 && flags) {
        int self_signed = io->self_signed && io->depth == 0;
        if (flags & MBEDTLS_X509_BADCERT_NOT_TRUSTED)
            return net_err(self_signed ? "the certificate of $1 is self-signed and not trusted"
                                       : "the certificate of $1 is not trusted", host, port);
        if (flags & MBEDTLS_X509_BADCERT_CN_MISMATCH) return net_err("the certificate of $1 is for another host", host, port);
        if (flags & MBEDTLS_X509_BADCERT_EXPIRED) return net_err("the certificate of $1 has expired", host, port);
        if (flags & MBEDTLS_X509_BADCERT_FUTURE) return net_err("the certificate of $1 is not valid yet", host, port);
        if (flags & (MBEDTLS_X509_BADCERT_BAD_MD | MBEDTLS_X509_BADCERT_BAD_PK | MBEDTLS_X509_BADCERT_BAD_KEY))
            return net_err("$1 offers no TLS version or algorithm that vo accepts", host, port);
        return net_err("the certificate of $1 is not trusted", host, port);
    }
    if (ret == MBEDTLS_ERR_SSL_BAD_PROTOCOL_VERSION || ret == MBEDTLS_ERR_SSL_HANDSHAKE_FAILURE ||
        ret == MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE)
        return net_err("$1 offers no TLS version or algorithm that vo accepts", host, port);
    if (ret == MBEDTLS_ERR_SSL_INVALID_MAC) return net_err("the connection to $1 was tampered with", host, port);
    return net_err("the TLS handshake with $1 failed", host, port);
}

/* spec 039: a verified TLS session over a connected socket, kept open (std.tcp) or used for one
 * exchange (std.http). It lives in the TLS arena. */
typedef struct TlsSession {
    mbedtls_ssl_config conf;
    mbedtls_ssl_context ssl;
    TlsIo io;
} TlsSession;

static void tls_free(TlsSession *s)
{
    mbedtls_ssl_free(&s->ssl);
    mbedtls_ssl_config_free(&s->conf);
    mbedtls_free(s);
}

/* The err for a client handshake that ended with ret, or 0 when it succeeded with the certificate it should
 * have; 0 too when --timeout passed (io.timed_out: the caller frees, then R0009). The pin is done with. */
static Variant *client_verdict(TlsSession *s, int ret, Str *host, long port)
{
    TlsIo *io = &s->io;
    int pinned = io->pin != 0;
    io->pin = 0;
    if (!ret && mbedtls_ssl_get_verify_result(&s->ssl) != 0) ret = MBEDTLS_ERR_X509_CERT_VERIFY_FAILED; /* (never: required) */
    if (io->timed_out) return 0;
    if (pinned && !io->pin_ok && !net_capped && (!ret || ret == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED)) /* spec 128: the leaf, not a certificate above it */
        return net_err("the certificate of $1 does not have the pinned fingerprint", host, port);
    if (!ret) return 0;
    if (net_capped) return net_timed_out(host, port);
    if (pinned && ret == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED &&
        (mbedtls_ssl_get_verify_result(&s->ssl) & MBEDTLS_X509_BADCERT_NOT_TRUSTED)) /* spec 128: the pin matched */
        return net_err("the pinned certificate of $1 is not self-signed with the CA bit (as tcp.self_signed and "
                       "openssl req -x509 make it)", host, port);
    return tls_failure(&s->ssl, io, ret, host, port);
}

/* The session after a verified handshake with host on the connected socket fd, or 0 with *err the err
 * result saying why (*full set when the arena had no room: std.tcp's "too many"). http: offer
 * HTTP/1.1 (ALPN). No application byte is sent before the server's certificate is verified. A handshake
 * that ran into the request's own timeout gives the timeout err; one that ran into --timeout stops
 * the run with R0009 after freeing. The socket stays the caller's.
 * Spec 130: a pinned session (std.tcp's connect_pinned) returns once its ClientHello is sent, and
 * tls_client_step finishes the handshake in the connection's first reads and writes. */
void *tls_open(long fd, Str *host, long port, int http, const char *pin, Variant **err, int *full)
{
    GC_ROOT(&host);
    *err = 0;
    if (full) *full = 0;
    tls_init();
    if (!pin && !anchors_ready()) {
        *err = make_err("no trusted certificate authorities found (looked in /etc/ssl/certs/ca-certificates.crt, "
                        "/etc/pki/tls/certs/ca-bundle.crt, /etc/ssl/cert.pem)");
        GC_UNROOT(1);
        return 0;
    }
    TlsSession *s = mbedtls_calloc(1, sizeof *s);
    if (!s) {
        if (full) *full = 1;
        *err = make_err("too many TLS connections are open");
        GC_UNROOT(1);
        return 0;
    }
    int one = 1; /* TCP_NODELAY: the handshake's last message and the request go out at once, not 40 ms
                    apart (Nagle's algorithm waiting for the server's delayed acknowledgement) */
    vo_syscall6(SYS_setsockopt, fd, 6 /* IPPROTO_TCP */, 1 /* TCP_NODELAY */, (long)&one, sizeof one, 0);
    char name[256]; /* the host as a C string, for SNI and name verification */
    long n = host->len < 255 ? host->len : 255;
    mem_copy(name, host->data, n);
    name[n] = 0;
    s->io.fd = fd;
    if (pin) {
        mem_copy(s->io.pin_copy, (char *)pin, 32);
        s->io.pin = s->io.pin_copy;
        mem_copy(s->io.host, host->data, n);
        s->io.host_len = n;
        s->io.port = port;
    }
    s->io.is_ip = parse_ipv4(host->data, host->len, s->io.ip);
    mbedtls_ssl_config_init(&s->conf);
    mbedtls_ssl_init(&s->ssl);
    static const uint16_t groups[] = {MBEDTLS_SSL_IANA_TLS_GROUP_X25519, MBEDTLS_SSL_IANA_TLS_GROUP_SECP256R1,
                                      MBEDTLS_SSL_IANA_TLS_GROUP_SECP384R1, MBEDTLS_SSL_IANA_TLS_GROUP_NONE};
    static const char *alpn[] = {"http/1.1", 0};
    /* research R4, in order of preference: ChaCha20-Poly1305 first, which is fast without AES
       instructions (vo uses none), then AES-GCM; forward-secret and authenticated only */
    static const int suites[] = {
        MBEDTLS_TLS1_3_CHACHA20_POLY1305_SHA256, MBEDTLS_TLS1_3_AES_128_GCM_SHA256, MBEDTLS_TLS1_3_AES_256_GCM_SHA384,
        MBEDTLS_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256, MBEDTLS_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
        MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256, MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
        MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384, MBEDTLS_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384, 0};
    int ret = mbedtls_ssl_config_defaults(&s->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                          MBEDTLS_SSL_PRESET_DEFAULT);
    if (!ret) {
        mbedtls_ssl_conf_authmode(&s->conf, MBEDTLS_SSL_VERIFY_REQUIRED); /* always (FR-006) */
        if (pin) /* spec 128: trusted by its hash instead of an authority (tls_pin_ca), and no host name */
            mbedtls_ssl_conf_ca_cb(&s->conf, tls_pin_ca, &s->io);
        else
            mbedtls_ssl_conf_ca_chain(&s->conf, &anchors, 0);
        mbedtls_ssl_conf_verify(&s->conf, tls_verify_note, &s->io);
        mbedtls_ssl_conf_min_tls_version(&s->conf, MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_max_tls_version(&s->conf, MBEDTLS_SSL_VERSION_TLS1_3);
        mbedtls_ssl_conf_groups(&s->conf, groups);
        mbedtls_ssl_conf_ciphersuites(&s->conf, suites);
        if (http) ret = mbedtls_ssl_conf_alpn_protocols(&s->conf, alpn);
    }
    if (!ret) ret = mbedtls_ssl_setup(&s->ssl, &s->conf);
    if (!ret) ret = mbedtls_ssl_set_hostname(&s->ssl, s->io.is_ip || pin ? 0 : name); /* SNI and name check, or the IP check above */
    if (ret == MBEDTLS_ERR_SSL_ALLOC_FAILED && full) *full = 1;
    if (!ret) {
        mbedtls_ssl_set_bio(&s->ssl, &s->io, tls_send, tls_recv, 0);
        s->io.nonblock = pin != 0; /* spec 130: the ClientHello goes out (waiting to send it), then return; */
        s->io.hello_only = pin != 0; /* nothing is read, so a fast server's answer waits for the first read */
        do ret = mbedtls_ssl_handshake(&s->ssl);
        while (ret == MBEDTLS_ERR_SSL_WANT_WRITE ? !pin || tls_wait(&s->io, 4 /* POLLOUT */)
                                                 : ret == MBEDTLS_ERR_SSL_WANT_READ && !pin);
        s->io.nonblock = 0;
        s->io.hello_only = 0;
        if (ret == MBEDTLS_ERR_SSL_WANT_READ) {
            s->io.nonblock = 1;
            GC_UNROOT(1);
            return s;
        }
    }
    if (!(*err = client_verdict(s, ret, host, port)) && !s->io.timed_out) {
        GC_UNROOT(1);
        return s;
    }
    int timed_out = s->io.timed_out;
    tls_free(s);
    GC_UNROOT(1);
    if (timed_out) {
        sys_close((int)fd);
        rt_timeout((Node *)cur_node); /* R0009, after everything was freed */
    }
    return 0;
}

/* Reads up to n decrypted bytes: the count, 0 when the peer closed, TLS_CAPPED when the request's own
 * timeout passed, TLS_DEADLINE when --timeout did (the caller frees, then R0009), TLS_TAMPERED,
 * TLS_FAILED. */
long tls_read(void *session, char *buf, long n)
{
    TlsSession *s = session;
    for (;;) {
        int r = mbedtls_ssl_read(&s->ssl, (unsigned char *)buf, (size_t)n);
        if (r > 0) return r;
        if (s->io.timed_out) return TLS_DEADLINE;
        if (net_capped) return TLS_CAPPED;
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
        if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;
#endif
        if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || r == MBEDTLS_ERR_SSL_CONN_EOF) return 0;
        if (r < 0) return r == MBEDTLS_ERR_SSL_INVALID_MAC ? TLS_TAMPERED : TLS_FAILED;
        return r;
    }
}

/* Writes all n bytes: 0, or TLS_CAPPED, TLS_DEADLINE, TLS_TAMPERED, TLS_FAILED as tls_read. */
long tls_write(void *session, char *buf, long n)
{
    TlsSession *s = session;
    for (long sent = 0; sent < n;) {
        int w = mbedtls_ssl_write(&s->ssl, (const unsigned char *)buf + sent, (size_t)(n - sent));
        if (w > 0) {
            sent += w;
            continue;
        }
        if (s->io.timed_out) return TLS_DEADLINE;
        if (net_capped) return TLS_CAPPED;
        if (w == MBEDTLS_ERR_SSL_WANT_READ || w == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (w < 0) return w == MBEDTLS_ERR_SSL_INVALID_MAC ? TLS_TAMPERED : TLS_FAILED;
        sent += w;
    }
    return 0;
}

/* Ends the session (notify: tell the peer first) and frees it; the socket stays the caller's. */
void tls_close(void *session, int notify)
{
    TlsSession *s = session;
    if (notify) mbedtls_ssl_close_notify(&s->ssl);
    tls_free(s);
}

/* result[str]: the raw response of request over a verified TLS connection to host:port, or err. The
 * host is checked against the grant by the caller (io_https_exchange); no request byte is sent before
 * the server's certificate is verified. */
Variant *tls_exchange(Str *host, long port, Str *request)
{
    return net_exchange(host, port, request, 1);
}

/* ---- serving TLS (spec 083) ---- */

#include "psa/crypto.h"

/* A certificate chain and its private key, in the library's memory. */
typedef struct TlsPair {
    mbedtls_x509_crt chain;
    mbedtls_pk_context key;
} TlsPair;

static int has_text(const char *p, long n, const char *t)
{
    long m = 0;
    while (t[m]) m++;
    for (long i = 0; i + m <= n; i++)
        if (mem_eq((char *)p + i, (char *)t, m)) return 1;
    return 0;
}

/* "YYYY-MM-DD" of a certificate time. */
static Str *x509_day(const mbedtls_x509_time *t)
{
    char d[11];
    long v[3] = {t->year, t->mon, t->day}, w[3] = {4, 2, 2}, at = 0;
    for (int k = 0; k < 3; k++) {
        long x = v[k];
        for (long i = w[k] - 1; i >= 0; i--) {
            d[at + i] = (char)('0' + x % 10);
            x /= 10;
        }
        at += w[k];
        if (k < 2) d[at++] = '-';
    }
    return str_new(d, 10);
}

/* Days from 1970-01-01 to a civil date (Howard Hinnant's algorithm). */
static long days_of(long y, long m, long d)
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/* A copy of n bytes with a final NUL in the library's memory (PEM parsing wants one); 0 when full. */
static unsigned char *lib_copy(const char *p, long n)
{
    unsigned char *b = mbedtls_calloc(1, (size_t)n + 1);
    if (b) mem_copy((char *)b, (char *)p, n);
    return b;
}

static void lib_wipe_free(unsigned char *b, long n)
{
    mbedtls_platform_zeroize(b, (size_t)n + 1);
    mbedtls_free(b);
}

/* Parses and checks a pair (research R3, data-model's texts): 0 with *out set, or the err text. The
 * key's bytes are wiped, in key (the caller's buffer) and in every copy, whatever the outcome. */
Str *tls_pair_load(void **out, char *cert, long cert_len, char *key, long key_len, Str *cert_path, Str *key_path)
{
    GC_ROOT(&cert_path);
    GC_ROOT(&key_path);
    *out = 0;
    tls_init();
    Str *e = 0;
    TlsPair *p = mbedtls_calloc(1, sizeof *p);
    unsigned char *cb = lib_copy(cert, cert_len), *kb = lib_copy(key, key_len);
    int encrypted = has_text(key, key_len, "ENCRYPTED");
    mbedtls_platform_zeroize(key, (size_t)key_len);
    if (!p || !cb || !kb) {
        e = str_from_cstr("too many TLS pairs are loaded");
        goto done;
    }
    mbedtls_x509_crt_init(&p->chain);
    mbedtls_pk_init(&p->key);
    if (!has_text(cert, cert_len, "-----BEGIN CERTIFICATE-----") ||
        mbedtls_x509_crt_parse(&p->chain, cb, (size_t)cert_len + 1) != 0 || !p->chain.raw.len) {
        e = msg("$1 is not a PEM certificate chain", cert_path, 0, 0);
        goto done;
    }
    if (encrypted) {
        e = msg("$1 is an encrypted key: passphrases are not supported", key_path, 0, 0);
        goto done;
    }
    if (mbedtls_pk_parse_key(&p->key, kb, (size_t)key_len + 1, 0, 0) != 0) {
        e = msg("$1 is not a private key", key_path, 0, 0);
        goto done;
    }
    psa_key_type_t t = mbedtls_pk_get_key_type(&p->key);
    size_t bits = mbedtls_pk_get_bitlen(&p->key);
    int ec_ok = PSA_KEY_TYPE_IS_ECC(t) && PSA_KEY_TYPE_ECC_GET_FAMILY(t) == PSA_ECC_FAMILY_SECP_R1 &&
                (bits == 256 || bits == 384);
    if (!PSA_KEY_TYPE_IS_RSA(t) && !ec_ok) {
        e = msg("$1 has an unsupported key type (RSA, ECDSA P-256 and P-384 are)", key_path, 0, 0);
        goto done;
    }
    if (mbedtls_pk_check_pair(&p->chain.pk, &p->key) != 0) {
        e = msg("the key in $1 does not belong to the certificate in $2", key_path, cert_path, 0);
        goto done;
    }
    if (mbedtls_x509_time_is_past(&p->chain.valid_to)) {
        e = msg("the certificate in $1 expired on $2", cert_path, x509_day(&p->chain.valid_to), 0);
        goto done;
    }
    if (mbedtls_x509_time_is_future(&p->chain.valid_from)) {
        e = msg("the certificate in $1 is not valid before $2", cert_path, x509_day(&p->chain.valid_from), 0);
        goto done;
    }
done:
    if (cb) lib_wipe_free(cb, cert_len);
    if (kb) lib_wipe_free(kb, key_len);
    if (e && p) {
        mbedtls_x509_crt_free(&p->chain);
        mbedtls_pk_free(&p->key);
        mbedtls_free(p);
    } else {
        *out = p;
    }
    GC_UNROOT(2);
    return e;
}

void tls_pair_free(void *pair)
{
    TlsPair *p = pair;
    mbedtls_x509_crt_free(&p->chain);
    mbedtls_pk_free(&p->key);
    mbedtls_free(p);
}

/* Days until the leaf certificate's end (negative when past), and its date. */
long tls_pair_days_left(void *pair, Str **day)
{
    TlsPair *p = pair;
    const mbedtls_x509_time *t = &p->chain.valid_to;
    if (day) *day = x509_day(t);
    return days_of(t->year, t->mon, t->day) - sys_clock_real_ms() / 86400000;
}

/* A server session for the accepted socket fd with pair, the handshake not yet run (tls_server_step
 * runs it): 0 when the TLS memory has no room. nonblock: a terminator's session (steps return at once);
 * else std.tcp's (steps wait under the request's and the run's time limits, as the client does). */
void *tls_server_open(long fd, void *pair, int http, int nonblock)
{
    tls_init();
    TlsPair *p = pair;
    TlsSession *s = mbedtls_calloc(1, sizeof *s);
    if (!s) return 0;
    s->io.fd = fd;
    s->io.nonblock = nonblock;
    mbedtls_ssl_config_init(&s->conf);
    mbedtls_ssl_init(&s->ssl);
    static const uint16_t groups[] = {MBEDTLS_SSL_IANA_TLS_GROUP_X25519, MBEDTLS_SSL_IANA_TLS_GROUP_SECP256R1,
                                      MBEDTLS_SSL_IANA_TLS_GROUP_SECP384R1, MBEDTLS_SSL_IANA_TLS_GROUP_NONE};
    static const char *alpn[] = {"http/1.1", 0};
    static const int suites[] = { /* the client's list (research R3, spec 019 R4) */
        MBEDTLS_TLS1_3_CHACHA20_POLY1305_SHA256, MBEDTLS_TLS1_3_AES_128_GCM_SHA256, MBEDTLS_TLS1_3_AES_256_GCM_SHA384,
        MBEDTLS_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256, MBEDTLS_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
        MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256, MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
        MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384, MBEDTLS_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384, 0};
    int ret = mbedtls_ssl_config_defaults(&s->conf, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                                          MBEDTLS_SSL_PRESET_DEFAULT);
    if (!ret) {
        /* (no client certificates: the library's default for a server, left as it is) */
        mbedtls_ssl_conf_min_tls_version(&s->conf, MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_max_tls_version(&s->conf, MBEDTLS_SSL_VERSION_TLS1_3);
        mbedtls_ssl_conf_groups(&s->conf, groups);
        mbedtls_ssl_conf_ciphersuites(&s->conf, suites);
        ret = mbedtls_ssl_conf_own_cert(&s->conf, &p->chain, &p->key);
        if (!ret && http) ret = mbedtls_ssl_conf_alpn_protocols(&s->conf, alpn);
    }
    if (!ret) ret = mbedtls_ssl_setup(&s->ssl, &s->conf);
    if (ret) {
        tls_free(s);
        return 0;
    }
    mbedtls_ssl_set_bio(&s->ssl, &s->io, tls_send, tls_recv, 0);
    return s;
}

/* Runs the handshake as far as it goes: 1 done, 0 it waits for the socket (tls_server_wants_write says
 * which way), -1 failed (or, blocking, timed out: tls_timed_out says whether by --timeout). */
int tls_server_step(void *session)
{
    TlsSession *s = session;
    int r = mbedtls_ssl_handshake(&s->ssl);
    if (!r) return 1;
    if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) return s->io.nonblock ? 0 : -1;
    return -1;
}

/* Spec 130: steps a pinned session's handshake as far as it goes (as tls_server_step): 1 done, the session
 * reading and writing as usual; 0 it waits for the socket; -1 failed, with *err the err saying why. */
int tls_client_step(void *session, Variant **err)
{
    TlsSession *s = session;
    *err = 0;
    int r = mbedtls_ssl_handshake(&s->ssl);
    if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) return 0;
    Str *host = str_new(s->io.host, s->io.host_len);
    GC_ROOT(&host);
    *err = client_verdict(s, r, host, s->io.port);
    GC_UNROOT(1);
    if (*err || r) return -1;
    s->io.nonblock = 0;
    return 1;
}

/* Spec 129: a session whose non-blocking handshake finished reads and writes as a client's does, waiting
 * under the call's limit. */
void tls_server_blocking(void *session)
{
    TlsSession *s = session;
    s->io.nonblock = 0;
}

int tls_server_wants_write(void *session)
{
    TlsSession *s = session;
    return s->io.want_write;
}

int tls_timed_out(void *session)
{
    TlsSession *s = session;
    return s->io.timed_out;
}

/* A terminator's reads and writes: bytes moved (> 0), 0 the peer closed (reads), TLS_AGAIN when the
 * socket would block, or TLS_FAILED / TLS_TAMPERED. */
long tls_read_some(void *session, char *buf, long n)
{
    TlsSession *s = session;
    int r = mbedtls_ssl_read(&s->ssl, (unsigned char *)buf, (size_t)n);
    if (r > 0) return r;
    if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) return TLS_AGAIN;
    if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || r == MBEDTLS_ERR_SSL_CONN_EOF) return 0;
    return r == MBEDTLS_ERR_SSL_INVALID_MAC ? TLS_TAMPERED : TLS_FAILED;
}

long tls_write_some(void *session, char *buf, long n)
{
    TlsSession *s = session;
    int w = mbedtls_ssl_write(&s->ssl, (const unsigned char *)buf, (size_t)n);
    if (w > 0) return w;
    if (w == MBEDTLS_ERR_SSL_WANT_READ || w == MBEDTLS_ERR_SSL_WANT_WRITE) return TLS_AGAIN;
    return TLS_FAILED;
}

/* Bytes the session holds decrypted and not yet read (a terminator must not wait on the socket then). */
long tls_pending(void *session)
{
    TlsSession *s = session;
    return (long)mbedtls_ssl_get_bytes_avail(&s->ssl);
}

/* ---- spec 128: a self-signed certificate (tcp.self_signed) ---- */

#include "mbedtls/pk.h"

/* [certificate PEM, key PEM] for a new self-signed certificate naming name (CN=name, std/tcp.vo checked its
 * characters), with the P-256 key whose secret is seed[0, 32) and the serial seed[32, 48); or ["", reason].
 * The same seed gives the same certificate: the signature is deterministic (RFC 6979) and the dates are fixed
 * (2000-01-01 to 9999-12-31, RFC 5280's "no well-defined expiration"), so vo test and replays repeat it. */
List *tls_self_signed(Str *name, Str *seed)
{
    List *out = list_new(2);
    GC_ROOT(&out);
    GC_ROOT(&name);
    tls_init();
    char err[96] = "the key could not be made";
    unsigned char secret[32], cert[2048], key[1024], serial[16];
    char subject[80];
    cert[0] = key[0] = 0;
    if (seed->len != 48 || name->len < 1 || name->len > 64) goto done;
    for (int i = 0; i < 32; i++) secret[i] = (unsigned char)seed->data[i];
    for (int i = 0; i < 16; i++) serial[i] = (unsigned char)seed->data[32 + i];
    serial[0] = (unsigned char)((serial[0] & 0x7f) | 0x40); /* positive, always 16 bytes */
    mem_copy(subject, "CN=", 3);
    mem_copy(subject + 3, name->data, name->len);
    subject[3 + name->len] = 0;
    psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&a, 256);
    psa_set_key_usage_flags(&a, PSA_KEY_USAGE_SIGN_HASH | PSA_KEY_USAGE_EXPORT);
    psa_set_key_algorithm(&a, PSA_ALG_DETERMINISTIC_ECDSA(PSA_ALG_SHA_256));
    mbedtls_svc_key_id_t id = MBEDTLS_SVC_KEY_ID_INIT;
    /* A secret of 0 or past the group order is not a key (about 1 in 2^32): its hash is tried instead. */
    for (int tries = 0; psa_import_key(&a, secret, 32, &id) != PSA_SUCCESS; tries++) {
        if (tries == 3) goto done;
        sha256((char *)secret, 32, (char *)secret);
    }
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    mbedtls_x509write_cert w;
    mbedtls_x509write_crt_init(&w);
    int ret = mbedtls_pk_copy_from_psa(id, &pk);
    if (!ret) {
        mbedtls_x509write_crt_set_version(&w, MBEDTLS_X509_CRT_VERSION_3);
        mbedtls_x509write_crt_set_md_alg(&w, MBEDTLS_MD_SHA256);
        mbedtls_x509write_crt_set_subject_key(&w, &pk);
        mbedtls_x509write_crt_set_issuer_key(&w, &pk);
        ret = mbedtls_x509write_crt_set_serial_raw(&w, serial, 16);
    }
    if (!ret) ret = mbedtls_x509write_crt_set_validity(&w, "20000101000000", "99991231235959");
    if (!ret) ret = mbedtls_x509write_crt_set_subject_name(&w, subject);
    if (!ret) ret = mbedtls_x509write_crt_set_issuer_name(&w, subject);
    if (!ret) ret = mbedtls_x509write_crt_set_basic_constraints(&w, 1, 0); /* its own authority: a pinned root (tls_pin_ca) */
    if (!ret) ret = mbedtls_x509write_crt_pem(&w, cert, sizeof cert);
    if (!ret) ret = mbedtls_pk_write_key_pem(&pk, key, sizeof key);
    if (ret) {
        mem_copy(err, "the certificate could not be written", 37);
        cert[0] = key[0] = 0;
    }
    mbedtls_x509write_crt_free(&w);
    mbedtls_pk_free(&pk);
    psa_destroy_key(id);
done:
    mbedtls_platform_zeroize(secret, sizeof secret);
    {
        long n = 0;
        while (cert[0] && cert[n]) n++;
        Str *c = cert[0] ? str_new((char *)cert, n) : str_from_cstr("");
        list_push(out, (long)c);
        n = 0;
        while (key[0] && key[n]) n++;
        Str *k = key[0] ? str_new((char *)key, n) : str_from_cstr(err);
        list_push(out, (long)k);
    }
    mbedtls_platform_zeroize(key, sizeof key);
    GC_UNROOT(2);
    return out;
}
