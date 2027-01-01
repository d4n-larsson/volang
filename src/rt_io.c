/* I/O builtins: stdout/stderr, buffered stdin with deadline-aware waits, files, args, exit (ported
 * from src/rt_io.s, spec 008). */
#include "vo.h"

static char in_buf[65536];
static long in_pos;
static long in_len;
static long in_eof;

/* spec 018: what a test writes to standard output, kept with its report (research R4).
 * ponytail: 64 KiB per test (it survives the per-test heap reset); further bytes are only counted. A growable
 * buffer outside the heap if tests need longer output. */
static Cap cap_own;
Cap *cap_area = &cap_own;
int cap_shared;
long cap_on;
long cap_child; /* spec 104: this process is a worker, server or task that a test started */

/* The buffer in memory shared with the processes a test starts, so their log records land in it as they are
 * written: a pipe the test reads only when it waits on that process would fill and block them. */
void cap_share(void)
{
    if (cap_shared) return;
    Cap *c = map_shared_try(sizeof(Cap), 1);
    if (!c) return; /* the records go up the children's pipes, as before */
    cap_area = c;
    cap_shared = 1;
}

/* Several processes add to it at once: each takes its room first. */
void cap_bytes(char *p, long n)
{
    long at = __atomic_load_n(&cap_area->len, __ATOMIC_RELAXED), k;
    do {
        k = n < CAP_MAX - at ? n : CAP_MAX - at;
    } while (k > 0 && !__atomic_compare_exchange_n(&cap_area->len, &at, at + k, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED));
    mem_copy(cap_area->buf + at, p, k);
    if (n > k) __atomic_fetch_add(&cap_area->dropped, n - k, __ATOMIC_RELAXED);
}

void rt_print(int fd, Str *s, int newline)
{
    if (fd == 1 && cap_on) {
        cap_bytes(s->data, s->len);
        if (newline) cap_bytes("\n", 1);
        return;
    }
    out_str(fd, s);
    if (newline) out_cstr(fd, "\n");
}

static int in_stopped; /* the stop ended the input, perhaps in the middle of a line */

/* Spec 163, std.bytes's flush_stdout: writes what was printed; the err of a write to standard output that failed
 * since the last call (or the start). In a worker ok: it is then with the program, whose flush tells. */
Variant *rt_flush(void)
{
    out_flush();
    long failed = out_failed;
    out_failed = 0;
    return failed ? make_result(1, (long)msg("cannot write to standard output: $1", errno_text(failed), 0, 0)) : make_result(0, 0);
}

/* Refills the stdin buffer; 0 at end of input. Waits no longer than the deadline (R0009). */
int stdin_fill(Node *node)
{
    if (in_eof) return 0;
    if (worker_self) rt_raise_c("R0007", "A worker cannot read standard input: the program reads it and sends what the worker needs.", node); /* spec 047 */
    out_flush();
    long deadline = deadline_ms;
    long wait = -1;
    if (deadline) {
        wait = deadline - sys_clock_ms();
        if (wait <= 0) {
            rt_timeout(node);
            return 0;
        }
    }
    long stop = stop_wake_fd(); /* spec 162: the stop the program asked for ends its input */
    if (stop >= 0) {
        NetPoll p[2] = {{0, 1 /* POLLIN */, 0}, {(int)stop, 1, 0}};
        long ts[2] = {wait / 1000, wait % 1000 * 1000000};
        while (vo_syscall5(SYS_ppoll, (long)p, 2, wait < 0 ? 0 : (long)ts, 0, 8) == -4) { /* EINTR */
        }
        if (p[1].revents && stop_poll()) {
            in_eof = in_stopped = 1;
            return 0;
        }
    }
    if (!sys_wait_stdin(stop >= 0 ? 0 : wait)) {
        rt_timeout(node);
        return 0;
    }
    long got = sys_read(0, in_buf, sizeof in_buf);
    if (got <= 0) {
        in_eof = 1;
        return 0;
    }
    in_len = got;
    in_pos = 0;
    return 1;
}

/* spec 081: 1 when read_line would answer without waiting for more input: a line end is buffered,
 * or the input has ended. R0007 in a worker, as stdin_fill raises it.
 * ponytail: a line over 64 KiB counts as ready when the buffer fills, and read_line then waits for its
 * end; a growable buffer if long interactive lines matter. */
int stdin_line_ready(Node *node)
{
    if (worker_self) rt_raise_c("R0007", "A worker cannot read standard input: the program reads it and sends what the worker needs.", node);
    if (in_eof || in_len - in_pos == (long)sizeof in_buf) return 1;
    for (long i = in_pos; i < in_len; i++)
        if (in_buf[i] == '\n') return 1;
    return 0;
}

/* spec 081: after a wait said fd 0 is readable, adds what it has to the buffer, keeping a partial line. */
void stdin_more(void)
{
    for (long i = in_pos; i < in_len; i++) in_buf[i - in_pos] = in_buf[i];
    in_len -= in_pos;
    in_pos = 0;
    long got = sys_read(0, in_buf + in_len, (long)sizeof in_buf - in_len);
    if (got == -4 || got == -11) return; /* EINTR, EAGAIN */
    if (got <= 0) in_eof = 1;
    else in_len += got;
}

/* spec 081: 1 when the input has ended and nothing of it is left to read. */
int stdin_at_end(void)
{
    return in_eof && in_pos >= in_len;
}

/* spec 082: the length of the key at the read position, 0 while it is not all there (research R3):
 * ESC [ parameters final, ESC O x, ESC alone before another ESC, ESC with another byte (Alt), a UTF-8
 * character (an invalid one: its first byte), any other byte alone. */
#define ESC_MS 25 /* a partial key complete as it is after this long: Escape alone (SC-001: within 50 ms) */
static long key_since; /* the clock when a partial key was first seen at the read position, else 0 */

static long key_len(void)
{
    long n = in_len - in_pos;
    unsigned char *p = (unsigned char *)in_buf + in_pos;
    if (n <= 0) return 0;
    if (p[0] == 0x1b) {
        if (n == 1) return 0;
        if (p[1] == '[') {
            if (n > 2 && p[2] == '[') return n >= 4 ? 4 : 0; /* the Linux console's F1 to F5: ESC [ [ A */
            for (long i = 2; i < n; i++)
                if (p[i] >= 0x40 && p[i] <= 0x7e) return i + 1;
            return 0;
        }
        if (p[1] == 'O') return n >= 3 ? 3 : 0;
        return p[1] == 0x1b ? 1 : 2;
    }
    long need = p[0] < 0xc0 || p[0] >= 0xf8 ? 1 : p[0] >= 0xf0 ? 4 : p[0] >= 0xe0 ? 3 : 2;
    for (long i = 1; i < need; i++) {
        if (i >= n) return 0;
        if ((p[i] & 0xc0) != 0x80) return 1; /* not UTF-8: the first byte alone, an unknown key */
    }
    return need;
}

/* 1 when a key (or the end of input) is there to read; a partial key counts after ESC_MS. */
int stdin_key_ready(Node *node)
{
    if (worker_self) stdin_line_ready(node); /* R0007, read_line's message */
    if (in_eof || key_len() > 0) return 1;
    if (in_pos >= in_len) {
        key_since = 0;
        return 0;
    }
    long now = sys_clock_ms();
    if (!key_since) key_since = now;
    return now - key_since >= ESC_MS;
}

long stdin_key_deadline(void)
{
    return key_since ? key_since + ESC_MS : -1;
}

/* The bytes of one key (what stdin_key_ready found), or empty at the end of input. */
Str *rt_read_key(Node *node)
{
    if (in_pos >= in_len && !in_eof) stdin_fill(node); /* (the wait came first; an empty buffer only) */
    long n = key_len();
    if (!n) n = in_len - in_pos; /* a partial key past ESC_MS, or at the end: whole */
    Str *k = str_new(in_buf + in_pos, n);
    in_pos += n;
    key_since = 0;
    return k;
}

/* result[str]: the next line without its newline, or err("eof"). */
Variant *rt_read_line(Node *node)
{
    SB *sb = sb_new();
    GC_ROOT(&sb);
    int any = 0; /* read anything? */
    for (;;) {
        if (in_pos >= in_len) {
            if (stdin_fill(node)) continue;
            if (!any || in_stopped) { /* (half a line is none) */
                GC_UNROOT(1);
                return make_err("eof");
            }
            break;
        }
        int c = (unsigned char)in_buf[in_pos++];
        any = 1;
        if (c == '\n') break;
        sb_byte(sb, c);
    }
    if (sb->len && sb->ptr[sb->len - 1] == '\r') sb->len--; /* a Windows line ending: drop the \r too */
    GC_UNROOT(1);
    return make_result(0, (long)sb_finish(sb));
}

/* Spec 164: the next line of stdin as bytes, without its \n alone (a \r is the line's). One of more than max
 * bytes is read to its end and dropped, so the next call gets the next line; it is never held in memory. */
Variant *rt_stdin_line(long max, Node *node)
{
    SB *sb = sb_new();
    GC_ROOT(&sb);
    int any = 0, ended = 0;
    long n = 0;
    while (!ended && (in_pos < in_len || stdin_fill(node))) {
        if (in_pos >= in_len) continue;
        long from = in_pos;
        while (in_pos < in_len && in_buf[in_pos] != '\n') in_pos++;
        long part = in_pos - from;
        any = 1;
        ended = in_pos < in_len;
        in_pos += ended;
        n += part;
        if (n <= max) sb_bytes(sb, in_buf + from, part);
    }
    GC_UNROOT(1);
    if (!any || (in_stopped && !ended)) return make_err("eof"); /* (half a line is none, as read_line) */
    if (n > max) return make_result(1, (long)msg("the line is longer than $1 bytes", int_to_str(max), 0, 0));
    return make_result(0, (long)sb_finish(sb));
}

Str *rt_read_all(Node *node)
{
    SB *sb = sb_new();
    GC_ROOT(&sb);
    do {
        if (in_pos < in_len) {
            long from = in_pos;
            in_pos = in_len;
            sb_bytes(sb, in_buf + from, in_len - from);
        }
    } while (stdin_fill(node));
    if (in_stopped) stop_now(); /* part of the input would pass for all of it */
    GC_UNROOT(1);
    return sb_finish(sb);
}

Variant *rt_read_file(Str *path)
{
    char *text;
    long fd = rt_open_file(EF_FREAD, path, O_RDONLY | O_NONBLOCK); /* spec 013: checked, beneath its scope */
    long len = fd < 0 ? fd : read_whole_fd(fd, &text);
    if (len >= 0) return make_result(0, (long)str_new(text, len));
    return make_result(1, (long)msg("cannot read $1", path, 0, 0));
}

Variant *rt_write_file(Str *path, Str *text)
{
    long fd = rt_open_file(EF_FWRITE, path, O_WRCREAT); /* spec 013: checked, beneath its scope */
    if (fd < 0) return make_result(1, (long)msg("cannot write $1", path, 0, 0));
    int failed = write_checked((int)fd, text->data, text->len); /* a full disk is an err, not a short file */
    failed |= sys_close((int)fd) < 0;
    if (failed) return make_result(1, (long)msg("cannot write $1", path, 0, 0));
    return make_result(0, 0);
}

List *rt_args(void)
{
    List *l = list_new(prog_argc);
    GC_ROOT(&l);
    for (long i = 0; i < prog_argc; i++) list_push(l, (long)str_from_cstr(((char **)prog_argv)[i]));
    GC_UNROOT(1);
    return l;
}

void rt_exit(long code, Node *node)
{
    if (t_running && !worker_self && code >= 0 && code <= 63) /* (a worker's exit is the worker's own) */
        rt_raise("R0017", msg("`exit($1)` would end `vo test` and every test after this one: a test ends by "
                              "returning, and fails through `expect`.", int_to_str(code), 0, 0), node);
    if (code >= 0 && code <= 63) {
        run_report(); /* --mem-stats: the run ends here */
        vo_exit((int)code);
        return;
    }
    rt_raise("R0008", msg("Exit status $1 is outside 0 to 63.", int_to_str(code), 0, 0), node);
}
