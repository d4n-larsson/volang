/* std.terminal (spec 082): key mode, restoring the terminal however the program ends, the window's
 * size and resizes, and the bytes of one key; the waiting is spec 081's (src/workers.c).
 * Key mode clears ICANON, ECHO and IXON on fd 0 and keeps ISIG and output processing (research R1).
 * While it is on, SIGINT, SIGTERM and SIGHUP have a handler that puts the settings back and re-raises
 * the signal with its default action, and SIGTSTP one that puts them back, stops, and sets key mode again
 * when the program continues (R2). These are the toolchain's only signal handlers: a signalfd (as serve
 * uses) is read only where the program waits, too late for Ctrl-C during a computation or a sleep.
 * SIGWINCH is blocked and read through a signalfd by the wait. vo_exit puts the settings back on every
 * other end. Forked children forget all of it: only the program restores. */
#include "vo.h"

#define TCGETS 0x5401
#define TCSETS 0x5402
#define TIOCGWINSZ 0x5413
#define T_ISIG 0x1
#define T_ICANON 0x2
#define T_ECHO 0x8
#define T_IXON 0x400
#define T_VTIME 5
#define T_VMIN 6
#define SIGHUP 1
#define SIGQUIT 3
#define SIGINT 2
#define SIGTERM 15
#define SIGTSTP 20
#define SIGWINCH 28
#define SIG_BLOCK 0
#define SIG_UNBLOCK 1
#define SA_RESTART 0x10000000UL
#define SA_RESTORER 0x04000000UL
#define SFD_CLOEXEC 0x80000

/* The kernel's struct termios (asm-generic): 36 bytes on the three platforms. */
typedef struct Termios {
    unsigned int iflag, oflag, cflag, lflag;
    unsigned char line, cc[19];
} Termios;

/* The kernel's struct sigaction for rt_sigaction (the platform header says which fields it has). */
typedef struct KSigaction {
    void (*handler)(int);
    unsigned long flags;
#if SA_HAS_FIELD
    void (*restorer)(void);
#endif
    unsigned long mask;
} KSigaction;

enum { TO_KEY_MODE = 9, TO_LINE_MODE = 10, TO_SIZE = 11, TO_KEY = 13 };

static Termios term_saved; /* the settings before key mode */
static int term_on;        /* key mode is on in this process */
static int winch_fd = -1;  /* SIGWINCH while key mode is on */
int term_resize_pending;   /* a resize (or a continue after Ctrl-Z) not yet answered by the wait */

static long term_get(int fd, Termios *t)
{
    return vo_syscall3(SYS_ioctl, fd, TCGETS, (long)t);
}

static void term_set(Termios *t)
{
    vo_syscall3(SYS_ioctl, 0, TCSETS, (long)t);
}

/* The settings of key mode, from the saved ones (R1). */
static void term_key_settings(void)
{
    Termios t = term_saved;
    t.lflag &= ~(unsigned)(T_ICANON | T_ECHO);
    t.lflag |= T_ISIG;
    t.iflag &= ~(unsigned)T_IXON;
    t.cc[T_VMIN] = 1;
    t.cc[T_VTIME] = 0;
    term_set(&t);
}

void term_restore(void)
{
    if (term_on) term_set(&term_saved);
}

/* Sets a signal's handler (0: the default, 1: ignored) and gives the one before (also src/serve.c's, for cut_arm). */
long term_action(int sig, void (*handler)(int))
{
    KSigaction a = {0}, old = {0};
    a.handler = handler;
    a.flags = SA_RESTART;
#if SA_HAS_RESTORER
    a.flags |= SA_RESTORER;
    a.restorer = vo_sigreturn;
#endif
    vo_syscall4(SYS_rt_sigaction, sig, (long)&a, (long)&old, 8);
    return (long)old.handler;
}

static void term_mask(int how, int sig)
{
    unsigned long m = 1UL << (sig - 1);
    vo_syscall4(SYS_rt_sigprocmask, how, (long)&m, 0, 8);
}

/* SIGINT, SIGTERM, SIGHUP, SIGQUIT in key mode: the settings back, then the signal's own end (exit status as
 * without key mode). Only system calls: safe in a handler. */
static void term_fatal(int sig)
{
    term_restore();
    if (cut_note(sig)) return; /* spec 170: the run ends at its next step or wait */
    term_action(sig, 0);
    term_mask(SIG_UNBLOCK, sig);
    vo_syscall2(SYS_kill, vo_syscall0(SYS_getpid), sig);
}

/* SIGTSTP in key mode: the settings back while stopped; key mode again when continued, and a resize
 * pending so the screen is drawn again. */
static void term_stop(int sig)
{
    term_set(&term_saved);
    term_action(sig, 0);
    term_mask(SIG_UNBLOCK, sig);
    vo_syscall2(SYS_kill, vo_syscall0(SYS_getpid), sig); /* stops here until SIGCONT */
    term_action(sig, term_stop);
    term_key_settings();
    term_resize_pending = 1;
}

static void term_handlers(int on)
{
    term_action(SIGINT, on ? term_fatal : 0);
    term_action(SIGTERM, on ? term_fatal : 0);
    term_action(SIGHUP, on ? term_fatal : 0);
    term_action(SIGQUIT, on ? term_fatal : 0); /* (Ctrl-\) */
    term_action(SIGTSTP, on ? term_stop : 0);
    if (!on) cut_arm();
}

static void term_off(void)
{
    if (!term_on) return;
    term_handlers(0);
    term_set(&term_saved);
    term_on = 0;
    if (winch_fd >= 0) sys_close(winch_fd);
    winch_fd = -1;
    term_mask(SIG_UNBLOCK, SIGWINCH);
    term_resize_pending = 0;
}

/* A forked child (task, worker, request worker): the terminal is the program's to restore. */
void term_forget(void)
{
    if (!term_on) return;
    term_handlers(0);
    term_on = 0;
    if (winch_fd >= 0) sys_close(winch_fd);
    winch_fd = -1;
    term_mask(SIG_UNBLOCK, SIGWINCH);
}

int term_winch_fd(void)
{
    return winch_fd;
}

/* The wait saw SIGWINCH: read it away, one pending resize. */
void term_winch_take(void)
{
    char buf[128 * 4];
    while (vo_syscall3(SYS_read, winch_fd, (long)buf, sizeof buf) > 0) {}
    term_resize_pending = 1;
}

/* Recording: the operation's answer as text ("ok", "ok R C", or "err TEXT"). */
static void term_rec(char *name, Str *v)
{
    if (rcd_mode != 1) return;
    GC_ROOT(&v); /* (callers pass fresh strings: str_from_cstr may collect v, and the name took its place) */
    Str *n = str_from_cstr(name);
    rcd_event(EVK_TERMINAL, n, -1, v, 0);
    GC_UNROOT(1);
}

static Str *term_replayed(char *name)
{
    Str *v = rp_take(EVK_TERMINAL, str_from_cstr(name))->value.s;
    return v ? v : str_from_cstr("");
}

/* err(TEXT) for "err TEXT", else 0. v must be rooted by the caller (str_new may collect). */
static Variant *term_err_of(Str *v)
{
    if (v->len < 4 || v->data[0] != 'e') return 0;
    Str *text = str_new(v->data + 4, v->len - 4);
    return make_result(1, (long)text);
}

static Variant *term_key_mode(Node *call)
{
    if (rcd_mode == 2) {
        Str *v = term_replayed("mode");
        GC_ROOT(&v);
        Variant *e = term_err_of(v);
        GC_UNROOT(1);
        return e ? e : make_result(0, 0);
    }
    Termios t;
    if (t_running || term_get(0, &t) < 0) { /* FR-017: never under vo test */
        term_rec("mode", str_from_cstr("err not a terminal"));
        return make_result(1, (long)str_from_cstr("not a terminal"));
    }
    (void)call;
    if (!term_on) {
        term_saved = t;
        term_on = 1;
        term_mask(SIG_BLOCK, SIGWINCH);
        unsigned long m = 1UL << (SIGWINCH - 1);
        winch_fd = (int)vo_syscall4(SYS_signalfd4, -1, (long)&m, 8, O_NONBLOCK | SFD_CLOEXEC);
        term_handlers(1);
        term_key_settings();
    }
    term_rec("mode", str_from_cstr("ok"));
    return make_result(0, 0);
}

typedef struct Winsize {
    unsigned short rows, cols, xpixel, ypixel;
} Winsize;

/* result[list[int]]: rows and columns (the vo side makes a Size). */
static Variant *term_size(void)
{
    Str *v;
    if (rcd_mode == 2) {
        v = term_replayed("size");
    } else {
        Winsize w = {0};
        if (!t_running && (vo_syscall3(SYS_ioctl, 1, TIOCGWINSZ, (long)&w) >= 0 ||
                           vo_syscall3(SYS_ioctl, 0, TIOCGWINSZ, (long)&w) >= 0)) {
            Str *rows = int_to_str(w.rows); /* (rooted while the other is made) */
            GC_ROOT(&rows);
            v = msg("ok $1 $2", rows, int_to_str(w.cols), 0);
            GC_UNROOT(1);
        } else {
            v = str_from_cstr("err not a terminal");
        }
        GC_ROOT(&v);
        term_rec("size", v);
        GC_UNROOT(1);
    }
    GC_ROOT(&v);
    Variant *e = term_err_of(v);
    long rows = 0, cols = 0, i = 3;
    while (!e && i < v->len && v->data[i] != ' ') i++;
    if (!e) {
        rows = rp_number(v->data + 3, i - 3, 65535);
        cols = rp_number(v->data + i + 1, v->len - i - 1, 65535);
    }
    GC_UNROOT(1);
    if (e) return e;
    List *l = list_new(2);
    GC_ROOT(&l);
    list_push(l, rows);
    list_push(l, cols);
    Variant *r = make_result(0, (long)l);
    GC_UNROOT(1);
    return r;
}

static Str *term_key(Node *call)
{
    if (rcd_mode == 2) return term_replayed("key");
    Str *k = rt_read_key(call);
    GC_ROOT(&k);
    term_rec("key", k);
    GC_UNROOT(1);
    return k;
}

/* __worker(9 to 11, 13) from std/terminal.vo. */
long terminal_op(long op, Node *call)
{
    if (worker_self && op != TO_SIZE) stdin_line_ready(call); /* R0007 with read_line's message */
    switch (op) {
    case TO_KEY_MODE: return (long)term_key_mode(call);
    case TO_LINE_MODE:
        if (rcd_mode != 2) term_off();
        return 0;
    case TO_SIZE: return (long)term_size();
    case TO_KEY: return (long)term_key(call);
    }
    return 0;
}
