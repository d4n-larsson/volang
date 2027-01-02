/* Spec 167: std.window's window, behind the std-only intrinsic __window(op, a, b), which has the effect
 * `window`. It speaks the X11 protocol (specs/167-window/contracts/x11.md) over the display's Unix socket,
 * with PutImage and no other extension than XKEYBOARD's DetectableAutoRepeat.
 *
 * A program has at most one window, so its state is static. The socket never blocks: every wait is wait_io,
 * which also keeps --timeout and the program's stop (spec 120). `show` is research R5's four steps; one frame
 * is on its way at a time (R4).
 *
 * The server is not trusted: a message is at most IN_MAX bytes and is read only when all of it is here, and
 * every count in it is checked against that length. What makes no sense ends the connection: `other` while
 * the window opens, `closed` after.
 *
 * Nothing here allocates on the collected heap while the window's buffers are in use; results are made last. */
#include "vo.h"
#include "monocypher.h" /* crypto_wipe */

#define AF_UNIX 1
#define SOCK_FLAGS 0x80801 /* SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC */
#define MSG_NOSIGNAL 0x4000
#define POLLIN 1
#define POLLOUT 4
#define E_NOENT (-2)
#define E_INTR (-4)
#define E_AGAIN (-11)
#define E_NOTDIR (-20)
#define E_REFUSED (-111)

#define IN_MAX (1L << 20)    /* the longest message read; the memory is used as it is touched */
#define OUT_MAX (256L << 10) /* the longest request: 65,535 words */
#define OPEN_NS 10000000000L /* for the whole opening */
#define EVENTS_MAX 1024      /* of one show; after these only what ends something */
#define EVENTS_ROOM (EVENTS_MAX + 256 + 3 + 3) /* ... a release per key and button, one move, focus_lost, close_asked */
#define NEVER 9223372036854775807L

enum { WN_OPEN = 1, WN_SHOW, WN_IS_DOWN, WN_CLOSE }; /* open(Opening), show(id, Canvas), is_down(id, key), close(id) */

/* data-model.md: an event is three ints, its kind first; std/window.vo makes the variants. */
enum { KEY_DOWN = 1, KEY_UP, MOVED, MOUSE_DOWN, MOUSE_UP = 7, WHEEL = 10, FOCUS_LOST, CLOSE_ASKED };
/* ... and a key is its character, or one of these: */
enum { K_NAMED = 0x200000, K_SPACE, K_ENTER, K_ESCAPE, K_TAB, K_BACKSPACE, K_LEFT, K_RIGHT, K_UP, K_DOWN, K_SHIFT, K_CTRL, K_ALT,
       K_F = 0x200100, K_OTHER = 0x40000000, K_LAST = 0x5fffffff };

typedef struct Win {
    long id; /* 0: none is open */
    int fd;
    long w, h, fps;
    uint32_t base, root, protocols, delete_window;
    unsigned min_key, max_key;
    long max_request; /* in bytes */
    unsigned seq;     /* the last request's number, 16 bits */
    long width, height; /* the window's, as the server last told */
    int resized;
    int redraw; /* spec 169: the next frame is sent even when it is the last one's equal */
    int xkb_event; /* the code of XKEYBOARD's events, 0 without it */
    int broken, destroyed;
    int remap; /* the keyboard changed: 1, its new map is to be asked for; 2, it is asked for (map_seq) */
    unsigned map_seq, frame_seq;
    int awaiting; /* the last frame is not answered */
    int focused;
    unsigned buttons; /* bit b: button b is reported down */
    long frame;       /* of this window, from 1 */
    long start, paced; /* the frame times are start + paced * 1e9 / fps */
    uint32_t map[256];  /* what each keycode gives without Shift */
    uint32_t held[256]; /* per keycode the key its press gave, 0 when up (in a replay: in any free place) */
    long in_at, in_len;
} Win;

static Win win;
static long last_id;
static int forgotten; /* a forked child */
static unsigned char *in, *out;
static uint32_t *sent; /* the last canvas sent, win.w * win.h pixels */
static long ev[EVENTS_ROOM][3];
static long nev;
static char why[256]; /* the error an opening ends with: its case, a space, its text */

static unsigned u16(const unsigned char *p)
{
    return p[0] | (unsigned)p[1] << 8;
}

static uint32_t u32(const unsigned char *p)
{
    return u16(p) | (uint32_t)u16(p + 2) << 16;
}

static long s16(const unsigned char *p)
{
    return (int16_t)u16(p);
}

/* ---- the socket ---- */

static void win_close(void)
{
    if (win.fd >= 0 && win.id) sys_close(win.fd);
    if (in) sys_unmap(in, IN_MAX);
    if (out) sys_unmap(out, OUT_MAX);
    if (sent) sys_unmap(sent, win.w * win.h * 4);
    in = out = 0;
    sent = 0;
    win.id = 0;
}

void window_forget(void)
{
    forgotten = 1;
    win_close();
}

/* R0009. A server in this process goes on after it, perhaps with half a request sent: the window is closed first. */
static void out_of_time(Node *call) NORETURN;
static void out_of_time(Node *call)
{
    win_close();
    rt_timeout(std_user_call(call));
    __builtin_unreachable();
}

/* Waits for events on the socket until the monotonic time `until` (ns): what came, 0 at the time (or at an
 * interruption: callers loop), -1 when the program was asked to stop. R0009 past --timeout. */
static int wait_io(int events, long until, Node *call)
{
    for (;;) {
        long now = sys_clock_ns();
        if (deadline_ms && now / 1000000 >= deadline_ms) out_of_time(call);
        int stop = stop_wake_fd();
        long wait = until - now;
        if (wait < 0) wait = 0;
        int more = wait > 1000000000;
        if (more) wait = 1000000000;
        if (deadline_ms && deadline_ms * 1000000 - now < wait) {
            wait = deadline_ms * 1000000 - now;
            more = 1;
        }
        long ts[2] = {wait / 1000000000, wait % 1000000000};
        struct {
            int fd;
            short events, revents;
        } p[2] = {{win.fd, (short)events, 0}, {stop, POLLIN, 0}};
        long r = vo_syscall5(SYS_ppoll, (long)p, stop >= 0 ? 2 : 1, (long)ts, 0, 8);
        if (r > 0 && p[1].revents && stop_poll()) return -1;
        if (r > 0 && p[0].revents) return p[0].revents;
        if (!more) return 0;
    }
}

/* Takes what has arrived: the number of bytes, 0 when there is none. */
static long receive(void)
{
    if (win.in_at) {
        win.in_len -= win.in_at;
        memmove(in, in + win.in_at, (size_t)win.in_len);
        win.in_at = 0;
    }
    if (win.in_len == IN_MAX) win.broken = 1; /* (a message that long, or that many while one request is sent) */
    if (win.broken) return 0;
    long r = vo_syscall6(SYS_recvfrom, win.fd, (long)(in + win.in_len), IN_MAX - win.in_len, 0, 0, 0);
    if (r == E_AGAIN || r == E_INTR) return 0;
    if (r <= 0) {
        win.broken = 1;
        return 0;
    }
    win.in_len += r;
    return r;
}

/* Sends n bytes. Meanwhile it takes what arrives, so neither side waits for the other, and leaves it in the
 * buffer: handling it here could send a request in the middle of this one. */
static void send_raw(const unsigned char *p, long n, long until, Node *call)
{
    while (n > 0 && !win.broken) {
        long r = vo_syscall6(SYS_sendto, win.fd, (long)p, n, MSG_NOSIGNAL, 0, 0);
        if (r > 0) {
            p += r;
            n -= r;
        } else if (r == E_AGAIN) {
            int got = wait_io(POLLIN | POLLOUT, until, call);
            if (!got && sys_clock_ns() >= until) win.broken = 1;
            if (got > 0 && got & ~POLLOUT) receive();
        } else if (r != E_INTR) {
            win.broken = 1;
        }
    }
}

/* One request of n bytes (a multiple of 4); its length goes in here. */
static void request(unsigned char *q, long n, long until, Node *call)
{
    q[2] = (unsigned char)(n / 4);
    q[3] = (unsigned char)(n / 4 >> 8);
    win.seq = (win.seq + 1) & 0xffff;
    send_raw(q, n, until, call);
}

/* A request of 32-bit words: word 0 is the opcode and its byte of data. */
static void request_words(const uint32_t *w, long n, long until, Node *call)
{
    request((unsigned char *)w, n * 4, until, call);
}

/* The complete message at `at` and its length, or 0. */
static unsigned char *message_at(long at, long *len)
{
    if (win.in_len - at < 32) return 0;
    unsigned char *m = in + at;
    *len = 32;
    if (m[0] == 1 || (m[0] & 0x7f) == 35) *len += (long)u32(m + 4) * 4; /* a reply, or a GenericEvent */
    if (*len > IN_MAX) {
        win.broken = 1;
        return 0;
    }
    return win.in_len - at < *len ? 0 : m;
}

static unsigned char *next_message(long *len)
{
    unsigned char *m = message_at(win.in_at, len);
    if (m) win.in_at += *len;
    return m;
}

/* ---- keys and events ---- */

static void add(long kind, long a, long b)
{
    if (nev >= EVENTS_ROOM) return; /* (never: see EVENTS_ROOM) */
    ev[nev][0] = kind;
    ev[nev][1] = a;
    ev[nev++][2] = b;
}

static int has_event(long kind)
{
    for (long i = 0; i < nev; i++)
        if (ev[i][0] == kind) return 1;
    return 0;
}

static int is_held(uint32_t key)
{
    for (int i = 0; i < 256; i++)
        if (win.held[i] == key) return 1;
    return 0;
}

/* Research R7: the key a keysym is. A keypad key is the key it stands for.
 * ponytail: the older keysyms of Greek, Cyrillic and Central European letters are `other`; a table when a game needs them. */
static uint32_t key_of(uint32_t sym)
{
    static const uint32_t named[][2] = {
        {0xff0d, K_ENTER}, {0xff8d, K_ENTER}, {0xff1b, K_ESCAPE}, {0xff09, K_TAB}, {0xfe20, K_TAB}, {0xff89, K_TAB}, {0xff08, K_BACKSPACE},
        {0xff51, K_LEFT}, {0xff96, K_LEFT}, {0xff52, K_UP}, {0xff97, K_UP}, {0xff53, K_RIGHT}, {0xff98, K_RIGHT}, {0xff54, K_DOWN}, {0xff99, K_DOWN},
        {0xffe1, K_SHIFT}, {0xffe2, K_SHIFT}, {0xffe3, K_CTRL}, {0xffe4, K_CTRL}, {0xffe9, K_ALT}, {0xffea, K_ALT}, {0xff80, K_SPACE}, {0xffbd, '='},
        /* Home, Page Up, Page Down, End, Insert, Delete */
        {0xff95, K_OTHER + 0xff50}, {0xff9a, K_OTHER + 0xff55}, {0xff9b, K_OTHER + 0xff56}, {0xff9c, K_OTHER + 0xff57}, {0xff9e, K_OTHER + 0xff63},
        {0xff9f, K_OTHER + 0xffff}};
    sym &= 0x1fffffff; /* (a keysym has 29 bits) */
    uint32_t c = sym <= 0xff                               ? sym
                 : sym > 0x01000000 && sym <= 0x0110ffff   ? sym - 0x01000000
                 : sym >= 0xffaa && sym <= 0xffb9          ? sym - 0xff80 /* the keypad's * + , - . / and digits */
                                                           : 0;
    if (c == ' ') return K_SPACE;
    if (c > ' ' && !(c >= 0x7f && c < 0xa0) && !(c >= 0xd800 && c < 0xe000)) return lower_cp(c);
    for (unsigned i = 0; i < sizeof named / sizeof named[0]; i++)
        if (sym == named[i][0]) return named[i][1];
    return sym >= 0xffbe && sym <= 0xffe0 ? K_F + sym - 0xffbd : K_OTHER + sym;
}

/* The reply to GetKeyboardMapping: for each keycode asked about, so many keysyms, the first without Shift. */
static void load_map(const unsigned char *m, long len)
{
    long per = m[1], count = win.max_key - win.min_key + 1;
    if (m[0] != 1 || len < 32 + count * per * 4) {
        win.broken = 1;
        return;
    }
    for (long i = 0; i < count; i++) win.map[win.min_key + i] = key_of(per ? u32(m + 32 + i * per * 4) : 0);
}

static void ask_map(long until, Node *call)
{
    uint32_t q[2] = {101, win.min_key | (win.max_key - win.min_key + 1) << 8};
    request_words(q, 2, until, call);
}

static void key_down(unsigned code)
{
    uint32_t key = win.map[code];
    win.focused = 1;
    if (!key || win.held[code]) return; /* a repeat */
    if (!is_held(key)) { /* (not the second Shift) */
        if (nev >= EVENTS_MAX) return; /* dropped, and its release with it */
        add(KEY_DOWN, key, 0);
    }
    win.held[code] = key;
}

static void key_up(unsigned code)
{
    uint32_t key = win.held[code];
    if (!key) return;
    win.held[code] = 0;
    if (!is_held(key)) add(KEY_UP, key, 0);
}

static long floor_div(long a, long b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

/* D4: the largest whole scale that fits the window, and one row of it in a request; at least 1. */
static long scale_now(void)
{
    long s = win.width / win.w, v = win.height / win.h, row = (win.max_request - 24) / 4 / win.w;
    if (v < s) s = v;
    if (row < s) s = row;
    return s < 1 ? 1 : s;
}

static void mouse(const unsigned char *m, long *x, long *y)
{
    long s = scale_now();
    *x = floor_div(s16(m + 24) - (win.width - win.w * s) / 2, s);
    *y = floor_div(s16(m + 26) - (win.height - win.h * s) / 2, s);
}

static void button(const unsigned char *m, int down)
{
    unsigned b = m[1];
    long x, y;
    if (b == 4 || b == 5) { /* each step of the wheel is a press and a release */
        if (down && nev < EVENTS_MAX) add(WHEEL, b == 4 ? 1 : -1, 0);
        return;
    }
    if (b < 1 || b > 3 || (win.buttons >> b & 1) == (unsigned)down || (down && nev >= EVENTS_MAX)) return;
    win.buttons ^= 1u << b;
    mouse(m, &x, &y);
    add((down ? MOUSE_DOWN : MOUSE_UP) + (long)b - 1, x, y);
}

static void event(const unsigned char *m)
{
    long x, y;
    if (win.xkb_event && (m[0] & 0x7f) == win.xkb_event) {
        if (m[1] < 2) win.remap = 1; /* NewKeyboardNotify, MapNotify */
        return;
    }
    switch (m[0] & 0x7f) {
    case 2: key_down(m[1]); return;
    case 3: key_up(m[1]); return;
    case 4: button(m, 1); return;
    case 5: button(m, 0); return;
    case 6: /* only the last move of a frame, in its place */
        mouse(m, &x, &y);
        for (long i = nev - 1; i >= 0; i--)
            if (ev[i][0] == MOVED) {
                memmove(ev[i], ev[i + 1], (size_t)(--nev - i) * sizeof ev[0]);
                break;
            }
        add(MOVED, x, y);
        return;
    case 9: win.focused = 1; return;
    case 10:
        if (!win.focused) return;
        win.focused = 0;
        for (int i = 0; i < 256; i++) key_up((unsigned)i);
        if (nev < EVENTS_MAX || !has_event(FOCUS_LOST)) add(FOCUS_LOST, 0, 0);
        return;
    case 12: win.redraw = 1; return; /* Expose: the server has lost a part */
    case 17: win.destroyed = 1; return;
    case 22: /* ConfigureNotify */
        x = u16(m + 20);
        y = u16(m + 22);
        if (x != win.width || y != win.height) win.resized = 1;
        win.width = x;
        win.height = y;
        return;
    case 33:
        if (m[1] == 32 && u32(m + 8) == win.protocols && u32(m + 12) == win.delete_window && !has_event(CLOSE_ASKED)) add(CLOSE_ASKED, 0, 0);
        return;
    case 34:
        if (m[4] == 1) win.remap = 1;
        return;
    }
}

/* Handles every message that has arrived. Research R7: after a change of the keyboard the new map is read
 * before the next event is, so the map's reply is looked for past the events that came before it. */
static void handle(Node *call)
{
    long len;
    unsigned char *m;
    while (!win.broken) {
        if (win.remap == 1) {
            win.remap = 2;
            ask_map(NEVER, call);
            win.map_seq = win.seq;
        }
        if (win.remap == 2) {
            long at = win.in_at;
            while ((m = message_at(at, &len)) && !(m[0] < 2 && u16(m + 2) == win.map_seq)) at += len;
            if (!m) return;
            load_map(m, len);
            win.remap = 0;
            continue;
        }
        if (!(m = next_message(&len))) return;
        if (m[0] > 1) event(m);
        else if (m[0] == 1 && u16(m + 2) == win.frame_seq) win.awaiting = 0; /* (an error is not the program's concern) */
    }
}

/* ---- opening ---- */

static int fail(const char *kind, const char *text, long n)
{
    long k = 0;
    for (; *kind; kind++) why[k++] = *kind;
    if (n) why[k++] = ' ';
    for (long i = 0; i < n && k < (long)sizeof why - 1; i++) why[k++] = text[i] >= ' ' && text[i] <= '~' ? text[i] : '?';
    while (k && why[k - 1] == ' ') k--;
    why[k] = 0;
    return 0;
}

#define FAIL(kind, text) fail(kind, text, (long)sizeof(text) - 1)
#define NO_SENSE FAIL("other", "the display's answer makes no sense")

static int no_answer(long until)
{
    return sys_clock_ns() >= until ? FAIL("other", "the display does not answer") : FAIL("other", "the display ended the connection");
}

/* The file's first bytes, at most room, or 0 of them. Never waits (a FIFO). */
static long read_start(char *path, unsigned char *p, long room)
{
    int fd = (int)sys_open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return 0;
    long n = 0, r;
    while (n < room && (r = sys_read(fd, p + n, room - n)) > 0) n += r;
    sys_close(fd);
    return n;
}

/* The next field of an authority file's entry: two bytes of length, high byte first, and the bytes. */
static int field(const unsigned char *p, long n, long *at, const unsigned char **data, long *len)
{
    if (n - *at < 2) return 0;
    *len = p[*at] << 8 | p[*at + 1];
    *data = p + *at + 2;
    *at += 2 + *len;
    return *at <= n;
}

/* Research R12: the display's MIT-MAGIC-COOKIE-1 into cookie (at most 64 bytes), its length or 0. An entry with
 * this machine's name is preferred. Uses the input buffer for the file. */
static long find_cookie(const char *number, long digits, unsigned char *cookie)
{
    char *path = env_raw("XAUTHORITY"), *home = env_raw("HOME");
    char joined[4096];
    unsigned char host[256];
    if (!path || !*path) {
        long k = home ? cstr_len(home) : 0;
        if (!k || k > (long)sizeof joined - 20) return 0;
        memcpy(joined, home, (size_t)k);
        memcpy(joined + k, "/.Xauthority", 13);
        path = joined;
    }
    long n = read_start(path, in, IN_MAX), hn = read_start("/proc/sys/kernel/hostname", host, sizeof host), got = 0;
    if (hn && host[hn - 1] == '\n') hn--;
    for (long at = 0; n - at >= 2;) {
        long family = in[at] << 8 | in[at + 1], an, dn, kn, cn;
        const unsigned char *a, *d, *k, *c;
        at += 2;
        if (!field(in, n, &at, &a, &an) || !field(in, n, &at, &d, &dn) || !field(in, n, &at, &k, &kn) || !field(in, n, &at, &c, &cn)) break;
        if ((family != 256 && family != 65535) || (dn && (dn != digits || memcmp(d, number, (size_t)dn)))) continue; /* Local or Wild */
        if (kn != 18 || memcmp(k, "MIT-MAGIC-COOKIE-1", 18) || cn < 1 || cn > 64) continue;
        int mine = family == 256 && an == hn && !memcmp(a, host, (size_t)an);
        if (got && !mine) continue;
        memcpy(cookie, c, (size_t)cn);
        got = cn;
        if (mine) break;
    }
    crypto_wipe(in, (size_t)n);
    return got;
}

/* The digits of a DISPLAY that is this machine's (`:N`, `:N.S`, `unix:N`): where they start and how many, 0 otherwise. */
static long local_display(const char *d, const char **number)
{
    if (cstr_len((char *)d) > 5 && !memcmp(d, "unix:", 5)) d += 4;
    if (*d++ != ':') return 0;
    long n = 0;
    *number = d;
    while (d[n] >= '0' && d[n] <= '9') n++;
    const char *rest = d + n;
    if (*rest == '.')
        for (rest++; *rest >= '0' && *rest <= '9'; rest++) {}
    return *rest || n > 9 ? 0 : n;
}

static int connect_to(const char *number, long digits, long until, Node *call)
{
    struct {
        uint16_t family;
        char path[108];
    } a = {AF_UNIX, "/tmp/.X11-unix/X"};
    memcpy(a.path + 16, number, (size_t)digits);
    long fd = vo_syscall3(SYS_socket, AF_UNIX, SOCK_FLAGS, 0);
    if (fd < 0) return FAIL("other", "no socket could be made");
    win.fd = (int)fd;
    for (;;) {
        long r = vo_syscall3(SYS_connect, fd, (long)&a, 2 + 16 + digits + 1);
        if (r >= 0) return 1;
        if (r == E_NOENT || r == E_REFUSED || r == E_NOTDIR) return FAIL("no_display", "");
        if (r != E_AGAIN && r != E_INTR) return FAIL("other", "the display's socket cannot be used");
        if (sys_clock_ns() >= until) return no_answer(until);
        long ts[2] = {0, 10000000}; /* many clients are waiting: nothing to poll for */
        vo_syscall5(SYS_ppoll, 0, 0, (long)ts, 0, 8);
        if (deadline_ms && sys_clock_ms() >= deadline_ms) out_of_time(call);
    }
}

/* Until n bytes are here (from in_at). */
static int need(long n, long until, Node *call)
{
    while (win.in_len - win.in_at < n) {
        if (win.broken || sys_clock_ns() >= until) return no_answer(until);
        if (wait_io(POLLIN, until, call) > 0) receive();
    }
    return 1;
}

/* The connection setup's success: n bytes at s. Every count is checked before what it counts is read. */
static int read_setup(const unsigned char *s, long n)
{
    if (n < 32) return NO_SENSE;
    win.base = u32(s + 4);
    long vendor = (u16(s + 16) + 3) & ~3u, formats = s[21], at = 32 + vendor;
    win.max_request = (long)u16(s + 18) * 4;
    win.min_key = s[26];
    win.max_key = s[27];
    if ((u32(s + 8) & 3) != 3 || win.max_request < 4096 || win.min_key < 8 || win.max_key < win.min_key || !s[20]) return NO_SENSE;
    if (n - at < formats * 8 + 40) return NO_SENSE;
    int bits32 = 0;
    for (long i = 0; i < formats; i++, at += 8)
        if (s[at] == 24 && s[at + 1] == 32) bits32 = 1;
    /* ponytail: the first screen; a display with several separate ones is rare. DISPLAY's ".S" when somebody has one */
    const unsigned char *screen = s + at;
    win.root = u32(screen);
    uint32_t visual = u32(screen + 32);
    at += 40;
    for (long d = 0; d < screen[39]; d++) {
        if (n - at < 8) return NO_SENSE;
        int depth = s[at];
        long visuals = u16(s + at + 2);
        at += 8;
        if (n - at < visuals * 24) return NO_SENSE;
        for (long i = 0; i < visuals; i++, at += 24)
            if (depth == 24 && screen[38] == 24 && u32(s + at) == visual && s[at + 4] == 4 /* TrueColor */ && u32(s + at + 8) == 0xff0000 &&
                u32(s + at + 12) == 0xff00 && u32(s + at + 16) == 0xff && bits32 && s[22] == 0 /* low byte first */)
                return 1;
    }
    return FAIL("unsupported", "a screen without 24-bit color");
}

static int setup(const char *number, long digits, long until, Node *call)
{
    unsigned char q[12 + 20 + 64] = {'l', 0, 11}, cookie[64];
    long c = find_cookie(number, digits, cookie), n = 12;
    if (c) {
        q[6] = 18;
        q[8] = (unsigned char)c;
        memcpy(q + 12, "MIT-MAGIC-COOKIE-1", 18);
        memcpy(q + 32, cookie, (size_t)c);
        n = 32 + ((c + 3) & ~3L);
    }
    send_raw(q, n, until, call);
    crypto_wipe(q, sizeof q);
    crypto_wipe(cookie, sizeof cookie);
    if (!need(8, until, call)) return 0;
    long len = 8 + (long)u16(in + win.in_at + 6) * 4;
    if (!need(len, until, call)) return 0;
    const unsigned char *s = in + win.in_at;
    win.in_at += len;
    if (s[0] == 1) return read_setup(s + 8, len - 8);
    if (s[0] != 0 && s[0] != 2) return NO_SENSE;
    long t = s[0] ? len - 8 : s[1]; /* the reason; of 2, more authentication wanted, all of the rest */
    if (t > len - 8) return NO_SENSE;
    while (t && (s[8 + t - 1] == 0 || s[8 + t - 1] == '\n')) t--;
    return t ? fail("refused", (const char *)s + 8, t) : FAIL("refused", "no reason given");
}

/* The answer to the last request: its reply, or its error when `or_error`. Any other error ends the opening. */
static unsigned char *answer(int or_error, long until, Node *call, long *len)
{
    for (;;) {
        unsigned char *m;
        while ((m = next_message(len))) {
            int ours = m[0] < 2 && u16(m + 2) == win.seq;
            if (ours && (m[0] == 1 || or_error)) return m;
            if (m[0] == 0) return (void)FAIL("other", "the display refused the window"), (unsigned char *)0;
            if (m[0] > 1) event(m);
        }
        if (!need(win.in_len - win.in_at + 1, until, call)) return 0;
    }
}

static int atom(const char *name, uint32_t *to, long until, Node *call)
{
    unsigned char q[8 + 20] = {16};
    long n = cstr_len((char *)name), len;
    q[4] = (unsigned char)n;
    memcpy(q + 8, name, (size_t)n);
    request(q, 8 + ((n + 3) & ~3L), until, call);
    unsigned char *m = answer(0, until, call, &len);
    if (m) *to = u32(m + 8);
    return m != 0;
}

/* R6: a held key repeats as presses without releases between them. And R7: a client that uses XKEYBOARD hears of a
 * new keyboard only from its events, not from MappingNotify.
 * ponytail: without XKEYBOARD a repeat reaches the program as key_up and key_down; no server in use lacks it. */
static int use_xkb(long until, Node *call)
{
    unsigned char q[20] = {98, 0, 0, 0, 9};
    long len;
    memcpy(q + 8, "XKEYBOARD", 9);
    request(q, 20, until, call);
    unsigned char *m = answer(1, until, call, &len);
    if (!m) return 0;
    if (m[0] == 0 || !m[8]) return 1;
    int events = m[10];
    uint32_t opcode = m[9], use[2] = {opcode, 1}, flags[7] = {opcode | 21 << 8, 0x100 /* the core keyboard */, 1, 1},
             select[4] = {opcode | 1 << 8, 0x100 | 3 << 16 /* NewKeyboardNotify, MapNotify */, 1 << 16, 0xff | 0xff << 16};
    request_words(use, 2, until, call);
    if (!(m = answer(1, until, call, &len))) return 0;
    if (m[0] == 0 || !m[1]) return 1;
    request_words(flags, 7, until, call);
    if (!answer(1, until, call, &len)) return 0;
    request_words(select, 4, until, call);
    win.xkb_event = events;
    return 1;
}

static void property(uint32_t name, uint32_t type, int format, const void *data, long bytes, long until, Node *call)
{
    unsigned char q[24 + 1000];
    uint32_t head[6] = {18, win.base | 1, name, type, (uint32_t)format, (uint32_t)(bytes / (format / 8))};
    memset(q, 0, sizeof q);
    memcpy(q, head, 24);
    memcpy(q + 24, data, (size_t)bytes);
    request(q, 24 + ((bytes + 3) & ~3L), until, call);
}

static int open_x(Str *title, long scale, Node *call)
{
    char *display = env_raw("DISPLAY");
    const char *number;
    if (!display || !*display) return FAIL("no_display", "");
    long digits = local_display(display, &number), until = sys_clock_ns() + OPEN_NS, len;
    if (!digits) return FAIL("unsupported", "a display that is not on this machine");
    if (win.w * scale > 32767 || win.h * scale > 32767) return FAIL("unsupported", "a window over 32767 pixels");
    if (!(in = sys_map(IN_MAX)) || !(out = sys_map(OUT_MAX)) || !(sent = sys_map(win.w * win.h * 4))) return FAIL("other", "out of memory");
    if (!connect_to(number, digits, until, call) || !setup(number, digits, until, call)) return 0;
    if (win.max_request < 24 + win.w * 4) return FAIL("unsupported", "a canvas this wide");

    uint32_t net_name, utf8, window = win.base | 1;
    if (!atom("WM_PROTOCOLS", &win.protocols, until, call) || !atom("WM_DELETE_WINDOW", &win.delete_window, until, call) ||
        !atom("_NET_WM_NAME", &net_name, until, call) || !atom("UTF8_STRING", &utf8, until, call) || !use_xkb(until, call))
        return 0;
    ask_map(until, call);
    unsigned char *m = answer(0, until, call, &len);
    if (!m) return 0;
    load_map(m, len);
    if (win.broken) return NO_SENSE;

    win.width = win.w * scale;
    win.height = win.h * scale;
    win.redraw = 1;
    uint32_t create[10] = {1, window, win.root, 0, (uint32_t)(win.width | win.height << 16), 1 << 16 /* InputOutput */, 0 /* the root's visual */,
                           0x802 /* background pixel, events */, 0,
                           0x1 | 0x2 | 0x4 | 0x8 | 0x40 | 0x8000 | 0x20000 | 0x200000 /* keys, buttons, pointer motion, exposure, structure, focus */};
    request_words(create, 10, until, call);
    property(39 /* WM_NAME */, utf8, 8, title->data, title->len, until, call);
    property(net_name, utf8, 8, title->data, title->len, until, call);
    property(win.protocols, 4 /* ATOM */, 32, &win.delete_window, 4, until, call);
    uint32_t hints[18] = {0x10 /* PMinSize */, 0, 0, 0, 0, (uint32_t)win.w, (uint32_t)win.h};
    property(40 /* WM_NORMAL_HINTS */, 41, 32, hints, sizeof hints, until, call);
    uint32_t gc[4] = {55, win.base | 2, window, 0}, map[2] = {8, window}, sync[1] = {43};
    request_words(gc, 4, until, call);
    request_words(map, 2, until, call);
    request_words(sync, 1, until, call);
    return answer(0, until, call, &len) != 0;
}

static Variant *win_open(Record *job, Node *call)
{
    Str *title = job->fields[0].p;
    long scale = job->fields[3].i;
    if (t_running) return make_result(1, (long)str_from_cstr("no_display")); /* vo test: the same everywhere */
    if (win.id) return make_result(1, (long)str_from_cstr("too_many"));
    Str *name = 0;
    GC_ROOT(&job); /* (holds the title) */
    GC_ROOT(&name);
    name = str_from_cstr("open");
    Variant *r;
    memset(&win, 0, sizeof win);
    win.w = job->fields[1].i;
    win.h = job->fields[2].i;
    win.fps = job->fields[4].i;
    win.fd = -1;
    nev = 0;
    if (rcd_mode == 2) {
        r = rp_result(rp_take(EVK_WINDOW, name));
        if (!r->tag) win.id = ++last_id;
    } else {
        win.id = ++last_id; /* (so that win_close closes what the opening began) */
        if (open_x(title, scale, call)) {
            r = make_result(0, 0);
        } else {
            win_close();
            r = make_result(1, (long)str_from_cstr(why));
        }
        GC_ROOT(&r);
        if (rcd_mode) rcd_result(EVK_WINDOW, name, r);
        GC_UNROOT(1);
    }
    GC_UNROOT(2);
    return r->tag ? r : make_result(0, win.id);
}

/* ---- a frame ---- */

/* Spec 169: whether the canvas differs from the one in `sent`, which then becomes it. Row by row: a still picture is
 * only read, and the inner loop is vectorized, as in src/matrix.c: -O2 alone does not. */
#pragma GCC push_options
#pragma GCC optimize("tree-vectorize", "vect-cost-model=dynamic")
static int changed(const W *pixels)
{
    long y = 0, w = win.w;
    for (; y < win.h; y++) {
        const W *row = pixels + y * w;
        const uint32_t *old = sent + y * w;
        uint32_t d = 0;
        for (long x = 0; x < w; x++) d |= old[x] ^ (uint32_t)row[x].i;
        if (d) break;
    }
    if (y == win.h) return 0;
    for (long i = y * w; i < win.h * w; i++) sent[i] = (uint32_t)pixels[i].i;
    return 1;
}
#pragma GCC pop_options

/* Research R3: the canvas as strips of whole rows, each row scaled as it is written. */
static void send_frame(const W *pixels, Node *call)
{
    long s = scale_now(), w = win.w * s, h = win.h * s;
    long x = (win.width - w) / 2, y = (win.height - h) / 2; /* (below 0 in a window smaller than the canvas) */
    long rows = ((win.max_request < OUT_MAX ? win.max_request : OUT_MAX - 4) - 24) / 4 / w;
    uint32_t window = win.base | 1;
    if (win.resized) { /* what the last frame left outside this one's place */
        uint32_t clear[4] = {61, window};
        win.resized = 0;
        request_words(clear, 4, NEVER, call);
    }
    for (long top = 0; top < h && !win.broken; top += rows) {
        long n = h - top < rows ? h - top : rows;
        uint32_t *to = (uint32_t *)out;
        uint32_t head[6] = {72 | 2 << 8 /* ZPixmap */, window, win.base | 2, (uint32_t)(w | n << 16), (uint32_t)(x & 0xffff) | (uint32_t)(y + top) << 16, 24 << 8};
        memcpy(to, head, 24);
        to += 6;
        for (long j = top; j < top + n; j++, to += w) {
            if (j % s && j > top) {
                memcpy(to, to - w, (size_t)w * 4);
                continue;
            }
            const W *from = pixels + j / s * win.w;
            if (s == 1)
                for (long i = 0; i < w; i++) to[i] = (uint32_t)from[i].i;
            else if (s == 2)
                for (long i = 0; i < win.w; i++) to[2 * i] = to[2 * i + 1] = (uint32_t)from[i].i;
            else
                for (long i = 0; i < win.w; i++)
                    for (long k = 0; k < s; k++) to[i * s + k] = (uint32_t)from[i].i;
        }
        request(out, 24 + w * n * 4, NEVER, call);
        handle(call);
    }
    uint32_t sync[1] = {43};
    request_words(sync, 1, NEVER, call);
    win.frame_seq = win.seq;
    win.awaiting = 1;
}

/* Waits until the time for what comes, and handles it; -1 at the program's stop. */
static int pump(long until, Node *call)
{
    int got = wait_io(POLLIN, until, call);
    if (got > 0) {
        receive();
        handle(call);
    }
    return got;
}

/* Research R5: the whole of one show, its events in ev. */
static void frame(const W *pixels, Node *call)
{
    handle(call); /* (what came while the window opened) */
    while (win.awaiting && !win.broken) pump(NEVER, call);
    if (changed(pixels) | win.redraw | win.resized) {
        win.redraw = 0; /* (an Expose that comes while this is sent asks for the next) */
        send_frame(pixels, call);
    }
    long now = sys_clock_ns();
    if (!win.start) win.start = now;
    long at = win.start + (win.paced + 1) * 1000000000 / win.fps;
    if (now >= at) { /* late: the lost frames are not made up for */
        win.start = now;
        win.paced = 0;
    } else {
        win.paced++;
        while (!win.broken && sys_clock_ns() < at)
            if (pump(at, call) < 0) break;
    }
    for (long taken = 0, got; taken < IN_MAX && (got = receive()); taken += got) handle(call); /* SC-004 */
    while (win.remap && !win.broken) pump(NEVER, call);
}

static uint32_t checksum(const W *pixels)
{
    unsigned char b[1024];
    for (int i = 0; i < 4; i++) {
        b[i] = (unsigned char)(win.w >> 8 * i);
        b[4 + i] = (unsigned char)(win.h >> 8 * i);
    }
    uint32_t crc = gzip_crc((char *)b, 8);
    long n = win.w * win.h, k = 0;
    for (long i = 0; i < n; i++) {
        uint32_t p = (uint32_t)pixels[i].i;
        for (int j = 0; j < 4; j++) b[k++] = (unsigned char)(p >> 8 * j);
        if (k == sizeof b || i == n - 1) {
            crc = gzip_crc_on(crc, (char *)b, k);
            k = 0;
        }
    }
    return crc;
}

static long put_int(char *to, long v)
{
    char d[20];
    long n = 0, k = 0;
    if (v < 0) {
        to[k++] = '-';
        v = -v;
    }
    do d[n++] = (char)('0' + v % 10);
    while (v /= 10);
    while (n) to[k++] = d[--n];
    return k;
}

/* "frame 412, checksum 1a2b3c4d" (contracts/recording.md) */
static Str *frame_name(const W *pixels)
{
    char t[64] = "frame ";
    long n = 6 + put_int(t + 6, win.frame);
    memcpy(t + n, ", checksum ", 11);
    n += 11;
    uint32_t crc = checksum(pixels);
    for (int i = 28; i >= 0; i -= 4) t[n++] = "0123456789abcdef"[crc >> i & 15];
    return str_new(t, n);
}

static Str *events_text(void)
{
    static char t[EVENTS_ROOM * 3 * 12];
    long n = 0;
    for (long i = 0; i < nev * 3; i++) {
        if (i) t[n++] = ' ';
        n += put_int(t + n, ev[i / 3][i % 3]);
    }
    return str_new(t, n);
}

/* A replayed frame's events into ev, and the held keys from them. */
static void read_events(Str *v)
{
    long f[3] = {0}, k = 0;
    for (long i = 0; i < v->len; i++) {
        long j = i, sign = 1;
        if (v->data[i] == '-') sign = -1, i = ++j;
        while (i < v->len && v->data[i] != ' ') i++;
        f[k++] = sign * rp_number(v->data + j, i - j, K_LAST);
        if (i == v->len - 1) rp_bad(); /* ends in a space */
        if (k < 3) continue;
        k = 0;
        int key = f[0] == KEY_DOWN || f[0] == KEY_UP;
        if (f[0] < KEY_DOWN || f[0] > CLOSE_ASKED || nev == EVENTS_ROOM) rp_bad();
        if (key && !((f[1] > 0 && f[1] < 0x110000) || (f[1] >= K_SPACE && f[1] <= K_ALT) || (f[1] > K_F && f[1] <= K_F + 35) || f[1] >= K_OTHER)) rp_bad();
        if (f[1] >= 0xd800 && f[1] < 0xe000) rp_bad();
        add(f[0], f[1], f[2]);
        if (!key) continue;
        unsigned place = 0;
        while (place < 256 && win.held[place] != (f[0] == KEY_UP ? (uint32_t)f[1] : 0)) place++;
        if (place == 256) rp_bad(); /* a release without its press, or more keys than there are */
        win.held[place] = f[0] == KEY_UP ? 0 : (uint32_t)f[1];
    }
    if (k) rp_bad();
}

static Variant *win_show(long id, Record *canvas, Node *call)
{
    if (!win.id || id != win.id) return make_result(1, (long)str_from_cstr("closed"));
    List *pixels = canvas->fields[2].p;
    if (canvas->fields[0].i != win.w || canvas->fields[1].i != win.h || pixels->len != win.w * win.h)
        rt_raise_c("R0012", "Precondition `c has the size the window was opened with` of `show` does not hold.", std_user_call(call));
    Str *name = 0;
    Variant *r = 0;
    List *list = 0;
    GC_ROOT(&canvas);
    GC_ROOT(&name);
    GC_ROOT(&r);
    GC_ROOT(&list);
    out_flush(); /* what was printed is seen before the wait, as at a sleep */
    win.frame++;
    nev = 0;
    if (rcd_mode) name = frame_name(pixels->data);
    int closed;
    if (rcd_mode == 2) {
        r = rp_result(rp_take(EVK_WINDOW, name));
        closed = r->tag != 0;
        if (!closed) read_events(r->pay.s);
    } else {
        frame(pixels->data, call);
        closed = win.broken || win.destroyed;
        if (rcd_mode) {
            r = make_result(closed, 0);
            r->pay.p = closed ? str_from_cstr("closed") : events_text();
            rcd_result(EVK_WINDOW, name, r);
        }
    }
    if (closed) {
        win_close();
        r = make_result(1, (long)str_from_cstr("closed"));
    } else {
        list = list_new(nev * 3);
        for (long i = 0; i < nev * 3; i++) list->data[i].i = ev[i / 3][i % 3];
        list->len = nev * 3;
        r = make_result(0, (long)list);
    }
    GC_UNROOT(4);
    return r;
}

long window_op(long op, long a, long b, Node *call)
{
    if (forgotten)
        rt_raise_c("R0007", "The window belongs to the program: a worker, a task and a server's request worker cannot use it.", std_user_call(call));
    switch (op) {
    case WN_OPEN: return (long)win_open((Record *)a, call);
    case WN_SHOW: return (long)win_show(a, (Record *)b, call);
    case WN_IS_DOWN: return win.id && a == win.id && b && is_held((uint32_t)b);
    case WN_CLOSE:
        if (win.id && a == win.id) win_close();
        return 0;
    }
    rt_raise_c("R0007", "Unknown window operation.", call);
}
