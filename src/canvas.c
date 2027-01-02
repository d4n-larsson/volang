/* Spec 167: std.window's drawing, behind the std-only intrinsic __canvas(op, a, b) (research R1).
 *
 * A Canvas is a record { width, height, pixels } and the job of an op a private record of std/window.vo,
 * both laid out in declaration order; std/window.vo says so beside them. Pixels are 0xAARRGGBB in the low
 * 32 bits of a list[int]'s words, drawn in place. std/window.vo checks the arguments with a `requires`;
 * this file checks again before it touches memory, and a failure here is a bug there (R0007).
 *
 * Integers only, so every platform gives the same pixels; tests/cases/library/window_reference.vo has each
 * function in plain vo. Coordinates are any int: a range is cut to the canvas before anything is added. */
#include "vo.h"

#define SIDE_MAX 4096
#define LINE_MAX 1000000
#define POINT_MAX 1000
#define GLYPH_W 6
#define GLYPH_H 10

enum {
    CV_NEW = 1, /* new(width, height): list[int], opaque black */
    CV_FILL,    /* fill(c, color) */
    CV_RECT,    /* rect(c, Box) */
    CV_LINE,    /* line(c, Line) */
    CV_BLIT,    /* blit(c, Blit) */
    CV_WORDS,   /* words(c, Words) */
    CV_PICTURE, /* picture(b): result[list[int]] (src/image.c) */
    CV_PNG,     /* png(c): bytes (src/image.c) */
    CV_ROUND,   /* round(c, RoundBox) */
    CV_POLYGON, /* polygon(c, Shape) */
};

extern const unsigned char window_font[191][GLYPH_H]; /* src/window_font.c */

typedef struct Canvas {
    long w, h;
    List *list;
} Canvas;

/* The pixels cut out of a range: offsets lo to hi - 1. */
typedef struct Span {
    long lo, hi;
} Span;

static void cv_bug(Node *call) NORETURN;
static void cv_bug(Node *call)
{
    rt_raise_c("R0007", "Internal: std.window wrapper passed an invalid argument.", call);
}

static Canvas canvas_of(Record *r, Node *call)
{
    if (!r) cv_bug(call);
    Canvas c = {r->fields[0].i, r->fields[1].i, r->fields[2].p};
    if (c.w < 1 || c.h < 1 || c.w > SIDE_MAX || c.h > SIDE_MAX || !c.list || c.list->len != c.w * c.h) cv_bug(call);
    return c;
}

/* Keeps of s the offsets i with 0 <= at + i < size (size at most SIDE_MAX, at any int). */
static Span cut(Span s, long at, long size)
{
    if (at >= size) return (Span){0, 0};
    if (at < 0) {
        if (at < -9223372036854775807L) return (Span){0, 0}; /* (its negation does not fit, nor does any offset reach 0) */
        if (-at > s.lo) s.lo = -at;
        long hi;
        if (!__builtin_sub_overflow(size, at, &hi) && hi < s.hi) s.hi = hi;
    } else if (size - at < s.hi) {
        s.hi = size - at;
    }
    return s;
}

/* FR-003: the color p over the pixel *d. */
static inline void blend(W *d, unsigned p)
{
    unsigned a = p >> 24;
    if (a == 255) {
        d->i = (long)p;
        return;
    }
    if (!a) return;
    unsigned q = (unsigned)(unsigned long)d->i, b = 255 - a;
    unsigned red = ((p >> 16 & 255) * a + (q >> 16 & 255) * b + 127) / 255;
    unsigned green = ((p >> 8 & 255) * a + (q >> 8 & 255) * b + 127) / 255;
    unsigned blue = ((p & 255) * a + (q & 255) * b + 127) / 255;
    d->i = (long)(0xff000000u | red << 16 | green << 8 | blue);
}

static void rect(Canvas c, long x, long y, long w, long h, unsigned color)
{
    Span sx = cut((Span){0, w}, x, c.w), sy = cut((Span){0, h}, y, c.h);
    for (long j = sy.lo; j < sy.hi && sx.lo < sx.hi; j++) {
        W *row = c.list->data + (y + j) * c.w + x;
        for (long i = sx.lo; i < sx.hi; i++) blend(row + i, color);
        POLL(sx.hi - sx.lo);
    }
}

static long cv_new(long w, long h, Node *call)
{
    if (w < 1 || h < 1 || w > SIDE_MAX || h > SIDE_MAX) cv_bug(call);
    List *l = list_new(w * h);
    for (long i = 0; i < w * h; i++) l->data[i].i = 0xff000000L;
    l->len = w * h;
    return (long)l;
}

static void cv_fill(Canvas c, long color)
{
    long v = (long)((unsigned long)color & 0xffffffffUL);
    for (long i = 0, n = c.w * c.h; i < n; i++) c.list->data[i].i = v;
    POLL(c.w * c.h / 4);
}

/* Research R11: at step k along the longer side n, the shorter side m has moved (2km + n) / 2n. */
static void cv_line(Canvas c, W *f, Node *call)
{
    long x0 = f[0].i, y0 = f[1].i, x1 = f[2].i, y1 = f[3].i;
    for (int i = 0; i < 4; i++)
        if (f[i].i < -LINE_MAX || f[i].i > LINE_MAX) cv_bug(call);
    unsigned color = (unsigned)(unsigned long)f[4].i;
    long dx = x1 - x0, dy = y1 - y0, sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
    dx *= sx;
    dy *= sy;
    int wide = dx >= dy; /* x is the longer side */
    long n = wide ? dx : dy, m = wide ? dy : dx;
    long at = wide ? x0 : y0, step = wide ? sx : sy, size = wide ? c.w : c.h;
    long lo = step > 0 ? -at : at - size + 1, hi = step > 0 ? size - 1 - at : at; /* the steps inside the canvas */
    if (lo < 0) lo = 0;
    if (hi > n) hi = n;
    for (long k = lo; k <= hi; k++) {
        long off = n ? (2 * k * m + n) / (2 * n) : 0;
        long x = wide ? x0 + sx * k : x0 + sx * off, y = wide ? y0 + sy * off : y0 + sy * k;
        if (x >= 0 && x < c.w && y >= 0 && y < c.h) blend(c.list->data + y * c.w + x, color);
    }
    POLL(SIDE_MAX);
}

/* ---- spec 171: smooth shapes. Lengths are in 1/256 pixel. A row of pixels is cut at four heights, 32, 96, 160 and 224,
 * and a pixel's cover is the sum of its covered widths there: 1024 is all of it. ---- */

static inline void blend_part(W *d, unsigned color, long cover)
{
    if (cover != 1024) color = (color & 0xffffff) | (unsigned)(((color >> 24) * cover + 512) / 1024) << 24;
    blend(d, color);
}

static long at_most(long a, long b)
{
    return a < b ? a : b;
}

/* How much of the pixel i pixels from a side is cut off by an inset from that side. */
static long cut_off(long inset, long i)
{
    long k = inset - at_most(i, SIDE_MAX) * 256;
    return k < 0 ? 0 : at_most(k, 256);
}

static void cv_round(Canvas c, W *f, Node *call)
{
    long x = f[0].i, y = f[1].i, w = f[2].i, h = f[3].i, r = f[4].i * 256;
    unsigned color = (unsigned)(unsigned long)f[5].i;
    if (f[4].i < 0 || f[4].i > SIDE_MAX) cv_bug(call);
    if (w < 1 || h < 1) return;
    r = at_most(r, at_most(at_most(w, h), 2 * SIDE_MAX) * 128);
    Span sx = cut((Span){0, w}, x, c.w), sy = cut((Span){0, h}, y, c.h);
    for (long j = sy.lo; j < sy.hi && sx.lo < sx.hi; j++) {
        long inset[4], widest = 0; /* of the row at each height, from both sides */
        for (int s = 0; s < 4; s++) {
            long top = at_most(j, SIDE_MAX) * 256 + 32 + 64 * s, bottom = at_most(h - 1 - j, SIDE_MAX) * 256 + 224 - 64 * s;
            long up = r - at_most(top, bottom); /* above the corner circles' middles */
            inset[s] = up > 0 ? r - (long)__builtin_sqrt((double)(r * r - up * up)) : 0; /* (below 2^41: the root rounds down right) */
            if (inset[s] > widest) widest = inset[s];
        }
        W *row = c.list->data + (y + j) * c.w + x;
        for (long i = sx.lo; i < sx.hi; i++) {
            long near = at_most(i, w - 1 - i), cover = 1024;
            if (at_most(near, SIDE_MAX) * 256 < widest) { /* (widest is at most r, 4096 pixels) */
                cover = 0;
                for (int s = 0; s < 4; s++) {
                    long k = 256 - cut_off(inset[s], i) - cut_off(inset[s], w - 1 - i);
                    if (k > 0) cover += k;
                }
            }
            blend_part(row + i, color, cover);
        }
        POLL(sx.hi - sx.lo + 8);
    }
}

static long floor_div(long a, long b) /* b > 0 */
{
    return a / b - (a % b < 0);
}

static void cv_polygon(Canvas c, W *f, Node *call)
{
    static long px[POINT_MAX], py[POINT_MAX], cross[POINT_MAX], cover[SIDE_MAX]; /* (too large for a stack; a worker is a process) */
    List *points = f[0].p;
    unsigned color = (unsigned)(unsigned long)f[1].i;
    if (!points || points->len > POINT_MAX) cv_bug(call);
    long n = points->len, lowest = 0, highest = 0, least = 0, most = 0;
    if (n < 3) return;
    for (long i = 0; i < n; i++) {
        double at[2];
        memcpy(at, ((Record *)points->data[i].p)->fields, sizeof at);
        for (int k = 0; k < 2; k++) {
            if (!(at[k] >= -LINE_MAX && at[k] <= LINE_MAX)) cv_bug(call);
            long v = (long)((at[k] + LINE_MAX) * 256 + 0.5) - LINE_MAX * 256L; /* (above 0 the cast rounds down) */
            *(k ? &py[i] : &px[i]) = v;
        }
        if (!i || py[i] < highest) highest = py[i]; /* (up is smaller) */
        if (!i || py[i] > lowest) lowest = py[i];
        if (!i || px[i] < least) least = px[i];
        if (!i || px[i] > most) most = px[i];
    }
    /* the columns it can touch: a row costs what the shape is wide, not what the canvas is */
    long lo = floor_div(least, 256), hi = at_most(floor_div(most, 256), c.w - 1);
    if (lo < 0) lo = 0;
    if (lo > hi) return;
    long from = floor_div(highest, 256), to = at_most(floor_div(lowest, 256), c.h - 1), right = c.w * 256;
    for (long y = from < 0 ? 0 : from; y <= to; y++) {
        memset(cover + lo, 0, (size_t)(hi - lo + 1) * sizeof *cover);
        for (long at = y * 256 + 32; at < y * 256 + 256; at += 64) {
            long m = 0;
            for (long i = 0, j = n - 1; i < n; j = i++) {
                long a = py[i] <= py[j] ? i : j, b = a == i ? j : i; /* a is the upper end */
                if (at < py[a] || at >= py[b]) continue;
                long v = px[a] + floor_div((at - py[a]) * (px[b] - px[a]), py[b] - py[a]), k = m++;
                for (; k && cross[k - 1] > v; k--) cross[k] = cross[k - 1];
                cross[k] = v;
            }
            for (long k = 0; k + 1 < m; k += 2) { /* (an even number of edges cross any height) */
                long l = cross[k] < 0 ? 0 : cross[k], r = at_most(cross[k + 1], right);
                if (l >= r) continue;
                long first = l / 256, last = (r - 1) / 256;
                for (long i = first; i <= last; i++) cover[i] += 256;
                cover[first] -= l - first * 256;
                cover[last] -= (last + 1) * 256 - r;
            }
            POLL(n + m);
        }
        for (long i = lo; i <= hi; i++) blend_part(c.list->data + y * c.w + i, color, cover[i]);
        POLL(hi - lo);
    }
}

static void cv_blit(Canvas c, W *f, Node *call)
{
    Canvas s = canvas_of(f[0].p, call);
    long fx = f[1].i, fy = f[2].i, x = f[5].i, y = f[6].i;
    Span h = cut(cut((Span){0, f[3].i}, fx, s.w), x, c.w), v = cut(cut((Span){0, f[4].i}, fy, s.h), y, c.h);
    if (h.lo >= h.hi || v.lo >= v.hi) return;
    long w = h.hi - h.lo, pitch = s.w;
    W *from = s.list->data + (fy + v.lo) * s.w + fx + h.lo;
    List *copy = 0;
    GC_ROOT(&copy);
    if (s.list == c.list) { /* drawn onto itself: as if it had been copied first */
        copy = list_new(w * (v.hi - v.lo));
        for (long j = 0; j < v.hi - v.lo; j++) memcpy(copy->data + j * w, from + j * pitch, (size_t)w * sizeof(W));
        copy->len = w * (v.hi - v.lo);
        from = copy->data;
        pitch = w;
    }
    W *to = c.list->data + (y + v.lo) * c.w + x + h.lo;
    for (long j = v.lo; j < v.hi; j++, from += pitch, to += c.w) {
        for (long i = 0; i < w; i++) blend(to + i, (unsigned)(unsigned long)from[i].i);
        POLL(w);
    }
    GC_UNROOT(1);
}

/* A character without a glyph. */
static const unsigned char no_glyph[GLYPH_H] = {0, 0xf8, 0x88, 0x88, 0x88, 0x88, 0x88, 0xf8, 0, 0};

static void glyph(Canvas c, unsigned code, long x, long y, long scale, unsigned color)
{
    if (x >= c.w || y >= c.h || x <= -GLYPH_W * scale || y <= -GLYPH_H * scale) return;
    const unsigned char *g = code >= 32 && code <= 126    ? window_font[code - 32]
                             : code >= 160 && code <= 255 ? window_font[code - 160 + 95]
                                                          : no_glyph;
    for (long r = 0; r < GLYPH_H; r++)
        for (long b = 0; b < GLYPH_W; b++)
            if (g[r] >> (7 - b) & 1) rect(c, x + b * scale, y + r * scale, scale, scale, color);
}

static void cv_words(Canvas c, W *f, Node *call)
{
    Str *text = f[0].p;
    long x = f[1].i, y = f[2].i, scale = f[3].i;
    unsigned color = (unsigned)(unsigned long)f[4].i;
    if (!text || scale < 1 || scale > 64) cv_bug(call);
    long gx = x;
    int shown = 1; /* the place of the next character is an int */
    for (long i = 0; i < text->len;) {
        unsigned char *p = (unsigned char *)text->data + i;
        long k = utf8_seq_len((char *)p, text->len - i);
        if (k < 1) k = 1; /* (a str is valid UTF-8) */
        i += k;
        if (*p == '\n') {
            gx = x;
            shown = 1;
            if (__builtin_add_overflow(y, GLYPH_H * scale, &y)) break;
            continue;
        }
        if (!shown || gx >= c.w || y >= c.h) continue; /* past the edge: on to the next line */
        unsigned code = k == 1 ? *p : k == 2 ? (*p & 31u) << 6 | (p[1] & 63u) : 0;
        glyph(c, code, gx, y, scale, color);
        shown = !__builtin_add_overflow(gx, GLYPH_W * scale, &gx);
        POLL(8);
    }
    POLL(text->len / 8);
}

long canvas_op(long op, long a, long b, Node *call)
{
    if (op == CV_NEW) return cv_new(a, b, call);
    if (op == CV_PICTURE) return (long)image_op(3, (Str *)a, 0, call);
    Record *canvas = (Record *)a, *job = op == CV_FILL || op == CV_PNG ? 0 : (Record *)b;
    Canvas c = canvas_of(canvas, call);
    GC_ROOT(&canvas); /* (the collector does not move objects: c.list stays valid) */
    GC_ROOT(&job);
    long r = 0;
    W *f = job ? job->fields : 0;
    if (op == CV_PNG) r = (long)image_png(c.list, c.w, c.h, std_user_call(call));
    else if (op == CV_FILL) cv_fill(c, b);
    else if (!f) cv_bug(call);
    else if (op == CV_RECT) rect(c, f[0].i, f[1].i, f[2].i, f[3].i, (unsigned)(unsigned long)f[4].i);
    else if (op == CV_LINE) cv_line(c, f, call);
    else if (op == CV_BLIT) cv_blit(c, f, call);
    else if (op == CV_WORDS) cv_words(c, f, call);
    else if (op == CV_ROUND) cv_round(c, f, call);
    else if (op == CV_POLYGON) cv_polygon(c, f, call);
    else rt_raise_c("R0007", "Unknown canvas operation.", call);
    GC_UNROOT(2);
    return r;
}
