/* Process start-up, system call wrappers, buffered output, file reading and the permanent arena
   (spec 008 T049). The machine-specific part is src/platform/<arch>.S. */
#include "vo.h"

#define AT_EMPTY_PATH 0x1000
#define STATX_SIZE 0x200
#define STATX_SIZE_OFF 40 /* struct statx: stx_size */
#define STATX_TYPE 0x1
#define STATX_MODE_OFF 28 /* struct statx: stx_mode (u16) */
#define OUT_CAP 65536

long oom_hook = (long)oom_default;
long stack_floor = ADDR_STACK + 0x100000; /* checked by deep recursions (research R7) */
long arena_ptr;                           /* the permanent arena's bump pointer (scanned up to here as a root) */
long arena_cap = 0x20000000;              /* 512 MiB */
long envp;
static long arena_end, arena_total;
static char out_buf[2][OUT_CAP]; /* fds 1 and 2 */
static long out_len[2];

/* Called by _start on the kernel's stack: maps the native stack and the C root stack (research
   R4), returns the native stack's top. */
long sys_start(void)
{
    map_fixed(ADDR_ROOTS, ROOTS_CAP * 8, MAP_NORESERVE);
    return (long)map_fixed(ADDR_STACK, STACK_SIZE, 0) + STACK_SIZE;
}

void vo_exit(int code)
{
    term_restore(); /* spec 082: the terminal as it was, however the program ends */
    proc_sweep(); /* spec 040: no followed child outlives the program (or the task) that started it */
    if (task_depth) task_exit(code); /* spec 016: a task's end of the program is the parent's to do */
    if (worker_self) worker_exit(code); /* spec 047: a worker's end is a message to the program */
    code = (int)workers_shutdown(code); /* no worker outlives the program; a failure nobody received is reported */
    sql_close_since(0); /* spec 026: every database closed (an open transaction rolls back) */
    code = (int)exit_hooks(code); /* spec 006: completes the trace and the recording; may change the status */
    if (lsp_finish) code = lsp_finish(code); /* spec 038: turns the captured output into the answer */
    out_flush();
    if (out_failed) code = (int)out_lost(code); /* spec 163: output that did not arrive is no success */
    cut_die(code); /* spec 170 */
    vo_syscall1(SYS_exit_group, code);
    for (;;) {}
}

long sys_read(int fd, void *buf, long n)
{
    return vo_syscall3(SYS_read, fd, (long)buf, n);
}

long sys_write(int fd, void *buf, long n)
{
    return vo_syscall3(SYS_write, fd, (long)buf, n);
}

long sys_open(char *path, int flags)
{
    return vo_syscall4(SYS_openat, AT_FDCWD, (long)path, flags, 0644);
}

/* 16 hex digits drawn once per process from getrandom: the same each time it is asked for. */
char *tmp_suffix(void)
{
    static char suffix[17];
    if (!suffix[0]) {
        unsigned char r[8] = {0};
        vo_syscall3(SYS_getrandom, (long)r, 8, 0);
        for (int i = 0; i < 8; i++) {
            suffix[2 * i] = "0123456789abcdef"[r[i] >> 4];
            suffix[2 * i + 1] = "0123456789abcdef"[r[i] & 15];
        }
    }
    return suffix;
}

/* Spec 013 (M3): "<path>.vo-<tag>-<16 hex>.tmp", the hex of tmp_suffix, so nobody can plant a link at
 * the name beforehand; open_tmp creates it only if nothing is there. */
Str *tmp_path(Str *path, char *tag)
{
    char *suffix = tmp_suffix();
    SB *sb = sb_new();
    sb_str(sb, path);
    sb_cstr(sb, ".vo-");
    sb_cstr(sb, tag);
    sb_byte(sb, '-');
    sb_cstr(sb, suffix);
    sb_cstr(sb, ".tmp");
    return sb_finish(sb);
}

long open_tmp(Str *tmp)
{
    return sys_open(tmp->data, 0x1 | 0x40 | 0x80 | O_NOFOLLOW | O_CLOEXEC); /* O_WRONLY|O_CREAT|O_EXCL */
}

/* spec 034: the size of an open file (seeks to its end), or a negative error. */
long sys_file_size(int fd)
{
    return vo_syscall3(SYS_lseek, fd, 0, 2); /* SEEK_END */
}

long sys_fchmod(int fd, long mode)
{
    return vo_syscall2(SYS_fchmod, fd, mode);
}

/* Reads exactly n bytes at offset off; 0 when all were read. */
long sys_pread_all(int fd, char *buf, long n, long off)
{
    while (n > 0) {
        long r = vo_syscall4(SYS_pread64, fd, (long)buf, n, off);
        if (r <= 0) return 1;
        buf += r;
        off += r;
        n -= r;
    }
    return 0;
}

long sys_close(int fd)
{
    return vo_syscall1(SYS_close, fd);
}

long sys_getdents64(int fd, void *buf, long n)
{
    return vo_syscall3(SYS_getdents64, fd, (long)buf, n);
}

long sys_rename(char *from, char *to)
{
    return vo_syscall5(SYS_renameat2, AT_FDCWD, (long)from, AT_FDCWD, (long)to, 0);
}

long sys_unlink(char *path)
{
    return vo_syscall3(SYS_unlinkat, AT_FDCWD, (long)path, 0);
}

/* The link's target length in buf (not NUL-terminated), or a negative error. */
long sys_readlink(char *path, char *buf, long size)
{
    return vo_syscall4(SYS_readlinkat, AT_FDCWD, (long)path, (long)buf, size);
}

/* The working directory's length including its NUL, or a negative error. */
long sys_getcwd(char *buf, long size)
{
    return vo_syscall2(SYS_getcwd, (long)buf, size);
}

static void clock_get(long clock, long ts[2])
{
    vo_syscall2(SYS_clock_gettime, clock, (long)ts);
}

/* CPU time used by this process. */
long sys_cpu_ns(void)
{
    long ts[2];
    clock_get(2, ts); /* CLOCK_PROCESS_CPUTIME_ID */
    return ts[0] * 1000000000 + ts[1];
}

long sys_clock_ns(void)
{
    long ts[2];
    clock_get(1, ts); /* CLOCK_MONOTONIC */
    return ts[0] * 1000000000 + ts[1];
}

long sys_clock_ms(void)
{
    long ts[2];
    clock_get(1, ts);
    return ts[0] * 1000 + ts[1] / 1000000;
}

/* Milliseconds since the Unix epoch (CLOCK_REALTIME): `now_ms` (spec 007, std.time.now). */
long sys_clock_real_ms(void)
{
    long ts[2];
    clock_get(0, ts);
    return ts[0] * 1000 + ts[1] / 1000000;
}

/* 1 when fd has one of events (POLLIN 1, POLLOUT 4), an error or a hang-up; 0 on timeout. ms < 0
 * waits forever. Errors count as ready: the next read or write reports them. */
long sys_wait_fd(long fd, long events, long ms)
{
    struct {
        int fd;
        short events, revents;
    } pfd = {(int)fd, (short)events, 0};
    long ts[2] = {ms / 1000, ms % 1000 * 1000000};
    long r;
    do r = vo_syscall5(SYS_ppoll, (long)&pfd, 1, ms < 0 ? 0 : (long)ts, 0, 8);
    while (r == -4 && !cut_came()); /* EINTR (--profile): the kernel has left the remaining time in ts */
    if (r == -4) return 0; /* spec 170: the run's deadline has passed */
    return r != 0;
}

/* 1 when fd 0 is readable (or closed), 0 on timeout. ms < 0 waits forever. */
long sys_wait_stdin(long ms)
{
    return sys_wait_fd(0, 1, ms);
}

/* 0 when everything was written, else the error's number. */
long write_checked(int fd, char *p, long n)
{
    while (n > 0) {
        long r = sys_write(fd, p, n);
        if (r == -4) continue; /* EINTR (--profile) */
        if (r == -11) { /* EAGAIN: a full pipe that whoever started vo made non-blocking */
            sys_wait_fd(fd, 4 /* POLLOUT */, -1);
            continue;
        }
        if (r <= 0) return r ? -r : 5; /* EIO */
        p += r;
        n -= r;
    }
    return 0;
}

void write_all(int fd, char *p, long n)
{
    write_checked(fd, p, n); /* an error: give up rather than spin */
}

/* Spec 038 (`vo lsp` runs each command in a copy of the server, src/lsp.c): the three points where the
 * copy takes over. All are unset everywhere else. */
SB *out_capture;                              /* output for descriptors 1 and 2 goes here instead */
long (*read_overlay)(char *path, char **out); /* a file's text from the editor: its length, or < 0 */
int (*lsp_finish)(int code);                  /* called when the command ends; gives the exit status */

long out_failed; /* spec 163: the error of a write to standard output that failed, until somebody is told */

/* Spec 047: a worker's output goes to the program in order with its messages (src/workers.c). */
static void out_put(int fd, char *p, long n)
{
    if (worker_self) {
        worker_out(fd, p, n);
        return;
    }
    long failed = write_checked(fd, p, n);
    if (failed && fd == 1) out_failed = failed;
}

void out_flush(void)
{
    for (int i = 0; i < 2; i++) {
        long n = out_len[i];
        out_len[i] = 0;
        if (n) out_put(i + 1, out_buf[i], n);
    }
}

/* Buffered for fds 1 and 2 (flushed together, which keeps them ordered); other fds unbuffered. */
void out_bytes(int fd, char *p, long n)
{
    if (out_capture && (fd == 1 || fd == 2)) { /* spec 038: a command's output kept in memory */
        sb_bytes(out_capture, p, n);
        return;
    }
    if (fd != 1 && fd != 2) {
        write_all(fd, p, n);
        return;
    }
    long *len = &out_len[fd - 1];
    if (*len + n > OUT_CAP) {
        out_flush();
        if (n >= OUT_CAP) {
            out_put(fd, p, n);
            return;
        }
    }
    mem_copy(out_buf[fd - 1] + *len, p, n);
    *len += n;
}

void out_cstr(int fd, char *s)
{
    out_bytes(fd, s, cstr_len(s));
}

void out_str(int fd, void *str)
{
    out_bytes(fd, ((Str *)str)->data, ((Str *)str)->len);
}

/* The length, or a negative errno. The bytes are followed by a NUL. Only a regular file is read
 * (spec 013, L4: a FIFO or device is refused without blocking: open with O_NONBLOCK). */
long read_whole_file(char *path, char **out)
{
    if (read_overlay) { /* spec 038: an open document is read from the editor, not the disk */
        long n = read_overlay(path, out);
        if (n >= 0) return n;
    }
    long fd = sys_open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return fd;
    return read_whole_fd(fd, out);
}

/* read_whole_file for an open descriptor, which it closes. */
long read_whole_fd(long fd, char **out)
{
    long stx[32]; /* struct statx, 256 bytes */
    long r = vo_syscall5(SYS_statx, fd, (long)"", AT_EMPTY_PATH, STATX_SIZE | STATX_TYPE, (long)stx);
    if (r >= 0 && (*(uint16_t *)((char *)stx + STATX_MODE_OFF) & 0170000) != 0100000) r = -22; /* EINVAL */
    if (r >= 0) {
        long size = *(long *)((char *)stx + STATX_SIZE_OFF);
        char *data = alloc_bytes(size + 1);
        long got = 0;
        while (got < size && (r = sys_read((int)fd, data + got, size - got)) > 0) got += r;
        if (r >= 0) {
            sys_close((int)fd);
            *out = data;
            return got;
        }
    }
    sys_close((int)fd);
    return r;
}

/* Maps zeroed read-write memory at exactly addr (flags: extra MAP_* bits), or stops with T0003. */
/* spec 018: zeroed memory shared with forked children (tasks, mutants), not reserved up front. */
void *map_shared(long size)
{
    long r = vo_syscall6(SYS_mmap, 0, size, 3 /* PROT_READ | PROT_WRITE */,
                         0x4021 /* MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE */, -1, 0);
    if (r < 0 && r > -4096) {
        out_cstr(2, "error[T0003]: cannot map memory for coverage\n");
        vo_exit(EXIT_INTERNAL);
    }
    return (void *)r;
}

/* spec 055: zeroed memory, shared with children forked later or private; 0 when the system refuses (the caller
 * raises R0006). */
void *map_shared_try(long size, int shared)
{
    if (!shared) return map_private(size);
    long r = vo_syscall6(SYS_mmap, 0, size, 3, 0x4021 /* MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE */, -1, 0);
    return r < 0 && r > -4096 ? 0 : (void *)r;
}

/* Zeroed private memory, not reserved up front; 0 when the system refuses. */
char *map_private(long n)
{
    long p = vo_syscall6(SYS_mmap, 0, n, 3 /* read, write */, 0x4022 /* private, anonymous, no reserve */, -1, 0);
    return p < 0 && p > -4096 ? 0 : (char *)p;
}

void unmap_private(char *p, long n)
{
    if (p) vo_syscall2(SYS_munmap, (long)p, n);
}

/* spec 055: whether process pid still exists (kill with signal 0). */
/* A process that ended but is not waited for yet counts as gone: a child of ours by waitid, another's
 * by its state in /proc. */
int sys_alive(long pid)
{
    long info[16] = {0}; /* siginfo_t; si_signo is SIGCHLD when it ended */
    if (vo_syscall2(SYS_kill, pid, 0) == -3 /* ESRCH */) return 0;
    if (vo_syscall5(SYS_waitid, 1 /* P_PID */, pid, (long)info, 4 | 1 | 0x01000000 /* WEXITED, WNOHANG, WNOWAIT */, 0) == 0)
        return *(int *)info == 0;
    char path[40] = "/proc/", text[256];
    long at = 6, digits = 1;
    for (long v = pid; v >= 10; v /= 10) digits++;
    for (long k = digits - 1, v = pid; k >= 0; k--, v /= 10) path[at + k] = (char)('0' + v % 10);
    mem_copy(path + at + digits, "/stat", 6);
    long fd = vo_syscall4(SYS_openat, -100, (long)path, 0x80000 /* O_CLOEXEC */, 0);
    if (fd < 0) return 1;
    long n = vo_syscall3(SYS_read, fd, (long)text, sizeof text);
    sys_close((int)fd);
    while (n > 0 && text[n - 1] != ')') n--; /* PID (NAME) STATE */
    return !(n > 0 && n + 1 < (long)sizeof text && text[n + 1] == 'Z');
}

/* A lock word in shared memory (specs 055, 149): it holds the owner's pid, and a waiter takes over a lock whose
 * owner is gone, so what it guards must be usable wherever its owner stopped. Allocate nothing while holding it. */
void lock_shared(long *lock)
{
    if (!sys_pid_cache) sys_pid_cache = sys_getpid();
    for (long n = 1;; n++) {
        long cur = 0;
        if (__atomic_compare_exchange_n(lock, &cur, sys_pid_cache, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
        if (!(n & 4095) && !sys_alive(cur)) /* its owner died holding it */
            __atomic_compare_exchange_n(lock, &cur, 0, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
    }
}

void unlock_shared(long *lock)
{
    __atomic_store_n(lock, 0, __ATOMIC_RELEASE);
}

void *map_fixed(long addr, long size, long flags)
{
    long r = vo_syscall6(SYS_mmap, addr, size, 3 /* PROT_READ | PROT_WRITE */,
                         flags | MAP_FIXED_NOREPLACE | 0x22 /* MAP_PRIVATE | MAP_ANONYMOUS */, -1, 0);
    if (r == addr) return (void *)r;
    char hex[17];
    for (int i = 0; i < 16; i++) hex[i] = "0123456789abcdef"[((unsigned long)addr >> (60 - 4 * i)) & 15];
    hex[16] = '\n';
    out_cstr(2, "error[T0003]: cannot map memory at 0x");
    out_bytes(2, hex, 17);
    vo_exit(EXIT_INTERNAL);
    return 0;
}

/* Spec 144: size bytes of memory of its own, readable and writable, or 0. Pages that are not written cost
 * nothing. */
void *sys_map(long size)
{
    long r = vo_syscall6(SYS_mmap, 0, size, 3 /* PROT_READ | PROT_WRITE */,
                         MAP_NORESERVE | 0x22 /* MAP_PRIVATE | MAP_ANONYMOUS */, -1, 0);
    return r < 0 ? 0 : (void *)r;
}

void sys_unmap(void *p, long size)
{
    vo_syscall2(SYS_munmap, (long)p, size);
}

/* Spec 144: makes written memory executable, and no longer writable. 0 when the system refuses (systemd's
 * MemoryDenyWriteExecute, SELinux). */
int sys_make_executable(void *p, long size)
{
    return vo_syscall3(SYS_mprotect, (long)p, size, 5 /* PROT_READ | PROT_EXEC */) == 0;
}

/* The permanent arena: a bump allocator over contiguous 16 MiB chunks from ADDR_PERM, never freed. */
void *perm_alloc(long size)
{
    size = (size + 7) & -8;
    if (!arena_ptr) arena_ptr = arena_end = ADDR_PERM; /* first use: empty, at its fixed address */
    if (arena_ptr + size > arena_end) {                 /* grow right after the end, by whole chunks */
        long grow = (arena_ptr + size - arena_end + 0xFFFFFF) & -0x1000000;
        if ((unsigned long)(arena_total + grow) > (unsigned long)arena_cap) {
            ((void (*)(void))oom_hook)();
            return 0;
        }
        map_fixed(arena_end, grow, 0);
        arena_total += grow;
        arena_end += grow;
    }
    long p = arena_ptr;
    arena_ptr += size;
    return (void *)p;
}

/* Plain memory: the permanent arena before a program runs and inside perm brackets, otherwise a
   collected OBJ_RAW buffer (spec 003). */
void *alloc(long size)
{
    if (!gc_on || gc_perm) return perm_alloc(size);
    return (char *)gc_alloc(size + 8, OBJ_RAW) + 8;
}

/* Like alloc, for bytes that never hold pointers (never scanned by the collector). */
void *alloc_bytes(long size)
{
    if (!gc_on || gc_perm) return perm_alloc(size);
    return (char *)gc_alloc(size + 8, OBJ_BYTES) + 8;
}

/* Until the matching perm_end, allocations go to the permanent arena (interned types, caches). */
void perm_begin(void)
{
    gc_perm++;
}

void perm_end(void)
{
    gc_perm--;
}

/* size is the payload size; the result points at the 8-byte header. */
void *alloc_obj(int kind, long size)
{
    if (gc_on && !gc_perm) return gc_alloc(size + 8, kind); /* writes the header */
    ObjHdr *h = perm_alloc(size + 8);
    h->size = (uint32_t)(size + 8);
    h->kind = (uint32_t)kind;
    return h;
}

void oom_default(void)
{
    out_cstr(2, "error[T0003]: internal error: out of memory\n");
    vo_exit(EXIT_INTERNAL);
}

/* ---- buffered output files (spec 006: traces and recordings) ---- */

/* Creates or truncates path for writing; a buffered writer, or 0 when it cannot be created. Its
   memory is permanent (it lives until vo_exit). */
void *fbuf_open(char *path)
{
    return fbuf_new(sys_open(path, O_WRCREAT));
}

/* The buffered writer of an open file (fd < 0: 0). */
void *fbuf_new(long fd)
{
    if (fd < 0) return 0;
    FBuf *fb = perm_alloc(FB_SIZE);
    fb->buf = perm_alloc(FB_CAP);
    fb->fd = fd;
    fb->len = 0;
    fb->err = 0;
    return fb;
}

/* Writes the buffer out; a failed write sets err (reported by the caller at exit). */
/* Writes p[0..n) to the buffer's file; in a task (spec 016) a negative fd -K sends them to the parent
 * as message K instead (traces and recordings, research R10-R11). */
static void fb_out(FBuf *fb, char *p, long n)
{
    if (fb->fd < -1) {
        if (n) task_send((int)-fb->fd, p, n);
        return;
    }
    if (write_checked((int)fb->fd, p, n)) fb->err = 1;
}

void fbuf_flush(void *fbp)
{
    FBuf *fb = fbp;
    long n = fb->len;
    fb->len = 0;
    fb_out(fb, fb->buf, n);
}

void fbuf_write(void *fbp, char *p, long n)
{
    FBuf *fb = fbp;
    if (fb->len + n > FB_CAP) {
        fbuf_flush(fb);
        if (n >= FB_CAP) { /* larger than the buffer: straight out */
            fb_out(fb, p, n);
            return;
        }
    }
    mem_copy(fb->buf + fb->len, p, n);
    fb->len += n;
}

/* ---- spec 016: tasks, one process each (research R1, R16) ---- */
#define SIGCHLD 17
#define SIGKILL 9
#define F_SETPIPE_SZ 1031
#define PR_SET_PDEATHSIG 1

/* A copy of this process (clone as fork: no shared memory, the parent gets SIGCHLD when it ends):
 * the child's pid in the parent, 0 in the child, < 0 on failure. The pointer arguments are all 0, so
 * x86-64's order (flags, stack, ptid, ctid, tls) and ARM64/RISC-V's (flags, stack, ptid, tls, ctid)
 * agree. */
long sys_pid_cache; /* spec 055: this process's id once asked (rt_metrics.c), cleared in a forked child */

long sys_fork(void)
{
    long r = vo_syscall5(SYS_clone, SIGCHLD, 0, 0, 0, 0);
    if (r == 0) {
        sys_pid_cache = 0;
        net_kept_forget(); /* the kept connections are the parent's */
    }
    return r;
}

/* A pipe (fds[0] reads, fds[1] writes), closed on exec; 0 or < 0. */
long sys_pipe(int fds[2])
{
    return vo_syscall2(SYS_pipe2, (long)fds, O_CLOEXEC);
}

/* fd `from` also as fd `to` (kept across exec); `to` on success. */
long sys_dup_to(int from, int to)
{
    return vo_syscall3(SYS_dup3, from, to, 0);
}

/* Asks for a pipe buffer of bytes (the kernel may give less). */
void sys_pipe_size(int fd, long bytes)
{
    vo_syscall3(SYS_fcntl, fd, F_SETPIPE_SZ, bytes);
}

/* Waits for child pid to end: its pid with *status the wait status, or < 0. */
long sys_wait(long pid, int *status)
{
    long r;
    do {
        r = vo_syscall4(SYS_wait4, pid, (long)status, 0, 0);
    } while (r == -4); /* EINTR */
    return r;
}

void sys_kill(long pid)
{
    vo_syscall2(SYS_kill, pid, SIGKILL);
}

/* In a task: the kernel kills this process when its parent ends; if the parent ended already
 * (before the request took effect), end now. parent: the pid the parent had. */
void sys_die_with_parent(long parent)
{
    vo_syscall2(SYS_prctl, PR_SET_PDEATHSIG, SIGKILL);
    if (vo_syscall0(SYS_getppid) != parent) vo_syscall1(SYS_exit_group, 137);
}

long sys_getpid(void)
{
    return vo_syscall0(SYS_getpid);
}
