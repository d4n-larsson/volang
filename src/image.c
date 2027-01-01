/* std.image's primitive (spec 068): what a run of bytes is as a picture, and a smaller, upright,
 * metadata-free JPEG or PNG of it. The decoder is Wuffs (image_wuffs.c), the encoder stb_image_write
 * (image_stbw.c); the limits, the orientation, the scaling and the memory are here. Nothing in the
 * path between the input and the encoder uses floating point, and the decoder never allocates.
 *
 * Every failure is an err("KIND: detail") (contracts/std-image.md): unsupported_media, bad_image,
 * image_too_large. Limits are checked from the header, before a pixel is decoded. */
#include "vo.h"
#include "image.h"

#define SIDE_MAX 16384L
#define PIXELS_MAX 25000000L
#define AREA (256L << 20) /* the working memory of one call */
#define SLICE (64L << 10) /* the decoder is given its input in pieces, with a POLL between them */

/* ---- the work area (research R4) ----
 * ponytail: one image at a time per process and 256 MiB outside --max-memory; count it, or decode in
 * strips, if services run many workers on small machines.
 *
 * All memory of a call is handed out in order from one mapping, which is unmapped when the call ends
 * (and at the start of the next one, when a time limit left through POLL). A request that does not fit
 * ends the call with image_too_large through area_jb, so img_alloc never returns 0. */
static long area_jb[JB_SIZE / 8];
static long area_used;
#ifdef VO_ASAN
/* The instrumented build takes every piece from the C library, so that the address sanitizer sees a
   write past any of them; inside one mapping it would see nothing. */
extern void *calloc(size_t n, size_t size);
extern void free(void *p);
typedef struct Piece {
    struct Piece *next;
    long pad;
} Piece;
static Piece *pieces;
#else
static char *area;
static char *area_last; /* the newest piece: img_realloc grows it in place */
#endif

static void area_reset(void)
{
#ifdef VO_ASAN
    while (pieces) {
        Piece *p = pieces;
        pieces = p->next;
        free(p);
    }
#else
    if (area) vo_syscall6(SYS_munmap, (long)area, AREA, 0, 0, 0, 0);
    area = 0;
    area_last = 0;
#endif
    area_used = 0;
}

static void area_start(Node *call)
{
    area_reset();
#ifdef VO_ASAN
    (void)call;
#else
    long p = vo_syscall6(SYS_mmap, 0, AREA, 3 /* read, write */, 0x22 | 0x4000 /* private, anonymous, no reserve */,
                         -1, 0);
    if (p < 0 && p > -4096)
        rt_raise_c("R0006", "Out of memory: no 256 MiB of address space for the working memory of an image.", call);
    area = (char *)p;
#endif
}

void *img_alloc(size_t n)
{
    n = (n + 15) & ~(size_t)15;
    if (n > (size_t)(AREA - area_used)) jmp_restore(area_jb, 1);
#ifdef VO_ASAN
    Piece *p = calloc(1, sizeof(Piece) + n);
    if (!p) jmp_restore(area_jb, 1);
    p->next = pieces;
    pieces = p;
    area_used += (long)n;
    return p + 1;
#else
    area_last = area + area_used; /* (fresh pages of the mapping: zero) */
    area_used += (long)n;
    return area_last;
#endif
}

void *img_realloc(void *p, size_t old, size_t n)
{
    if (!p) return img_alloc(n);
#ifndef VO_ASAN
    if (p == area_last) {
        size_t have = (size_t)(area + area_used - area_last);
        size_t want = (n + 15) & ~(size_t)15;
        if (want <= have) return p;
        if (want - have > (size_t)(AREA - area_used)) jmp_restore(area_jb, 1);
        area_used += (long)(want - have);
        return p;
    }
#endif
    void *q = img_alloc(n);
    memcpy(q, p, old < n ? old : n);
    return q;
}

/* The rest of the area as one buffer (the JPEG encoder allocates nothing while it writes). */
static uint8_t *area_rest(long want, long *cap)
{
#ifdef VO_ASAN
    *cap = (want < AREA - area_used ? want : AREA - area_used) & ~15L;
#else
    (void)want;
    *cap = AREA - area_used;
#endif
    return img_alloc((size_t)*cap);
}

/* ---- errors ---- */

static Variant *fail(SB *sb)
{
    area_reset();
    return make_result(1, (long)sb_finish(sb));
}

static Variant *too_large(long w, long h)
{
    SB *sb = sb_new();
    sb_cstr(sb, "image_too_large: ");
    int_to_dec(sb, w);
    sb_cstr(sb, " by ");
    int_to_dec(sb, h);
    sb_cstr(sb, " pixels; at most 25000000 pixels and 16384 a side");
    return fail(sb);
}

/* A decoder's message ("#jpeg: unsupported arithmetic coding", "$base: short read") as an err. */
static Variant *decoder_err(int format, const char *m)
{
    const char *detail = m;
    for (const char *p = m; *p; p++)
        if (p[0] == ':' && p[1] == ' ') {
            detail = p + 2;
            break;
        }
    if (m[0] == '$') detail = "truncated input"; /* a suspension: the input ended inside the picture */
    int unsupported = 0;
    for (const char *p = detail; *p && !unsupported; p++) {
        const char *q = p, *u = "unsupported";
        while (*u && *q == *u) q++, u++;
        unsupported = !*u;
    }
    char *kind = format == IMG_JPEG ? "JPEG" : "PNG";
    SB *sb = sb_new();
    if (unsupported) {
        sb_cstr(sb, "unsupported_media: a ");
        sb_cstr(sb, kind);
        sb_cstr(sb, " of a kind that is not read (");
        sb_cstr(sb, (char *)detail);
        sb_cstr(sb, "); send an ordinary JPEG or PNG");
    } else {
        sb_cstr(sb, "bad_image: the ");
        sb_cstr(sb, kind);
        sb_cstr(sb, " is cut off or damaged (");
        sb_cstr(sb, (char *)detail);
        sb_cstr(sb, ")");
    }
    return fail(sb);
}

/* ---- what the bytes are (research R5) ---- */

static int starts(const uint8_t *in, long n, long at, const char *lit, long len)
{
    return n >= at + len && !memcmp(in + at, lit, (size_t)len);
}

/* IMG_JPEG, IMG_PNG, or 0 with *what naming the bytes for the message. */
static int sniff(const uint8_t *in, long n, char **what)
{
    if (starts(in, n, 0, "\xff\xd8\xff", 3)) return IMG_JPEG;
    if (starts(in, n, 0, "\x89PNG\r\n\x1a\n", 8)) return IMG_PNG;
    *what = "not an image";
    if (starts(in, n, 0, "GIF8", 4)) *what = "a GIF image";
    else if (starts(in, n, 0, "RIFF", 4) && starts(in, n, 8, "WEBP", 4)) *what = "a WebP image";
    else if (starts(in, n, 4, "ftyp", 4)) {
        if (starts(in, n, 8, "avif", 4) || starts(in, n, 8, "avis", 4)) *what = "an AVIF image";
        else if (starts(in, n, 8, "hei", 3) || starts(in, n, 8, "hev", 3) || starts(in, n, 8, "mif1", 4) ||
                 starts(in, n, 8, "msf1", 4))
            *what = "a HEIC image";
    } else if (starts(in, n, 0, "BM", 2) && n >= 26) *what = "a BMP image";
    else if (starts(in, n, 0, "II*\0", 4) || starts(in, n, 0, "MM\0*", 4)) *what = "a TIFF image";
    else if (starts(in, n, 0, "%PDF", 4)) *what = "a PDF document";
    else {
        long i = starts(in, n, 0, "\xef\xbb\xbf", 3) ? 3 : 0;
        while (i < n && (in[i] == ' ' || in[i] == '\t' || in[i] == '\r' || in[i] == '\n')) i++;
        if (starts(in, n, i, "<svg", 4) || starts(in, n, i, "<?xml", 5)) *what = "an SVG or XML document";
    }
    return 0;
}

static long be16(const uint8_t *p)
{
    return (long)p[0] << 8 | p[1];
}

static long be32(const uint8_t *p)
{
    return (long)p[0] << 24 | (long)p[1] << 16 | (long)p[2] << 8 | p[3];
}

/* The orientation (1 to 8) in a TIFF block of n bytes: tag 0x0112 of the first directory, else 1. */
static int tiff_orientation(const uint8_t *t, long n)
{
    if (n < 8) return 1;
    int le = t[0] == 'I' && t[1] == 'I' && t[2] == 42 && t[3] == 0;
    if (!le && !(t[0] == 'M' && t[1] == 'M' && t[2] == 0 && t[3] == 42)) return 1;
#define U16(p) (le ? (long)(p)[1] << 8 | (p)[0] : be16(p))
#define U32(p) (le ? (long)(p)[3] << 24 | (long)(p)[2] << 16 | (long)(p)[1] << 8 | (p)[0] : be32(p))
    long dir = U32(t + 4);
    if (dir < 8 || dir > n - 2) return 1;
    long count = U16(t + dir);
    for (long i = 0; i < count; i++) {
        long e = dir + 2 + 12 * i;
        if (e > n - 12) return 1;
        if (U16(t + e) == 0x0112) {
            long v = U16(t + e + 8);
            return U16(t + e + 2) == 3 && v >= 1 && v <= 8 ? (int)v : 1;
        }
    }
#undef U16
#undef U32
    return 1;
}

/* The EXIF orientation of a JPEG (an APP1 segment before the first scan) or a PNG (an eXIf chunk
   before the image data); 1 when there is none or it cannot be read. */
static int orientation(const uint8_t *in, long n, int format)
{
    if (format == IMG_JPEG) {
        for (long i = 2; i + 4 <= n;) {
            if (in[i] != 0xff) return 1;
            int m = in[i + 1];
            if (m == 0xff) { /* fill */
                i++;
                continue;
            }
            if (m == 0xda || m == 0xd9) return 1; /* the scan, the end */
            if (m == 0x01 || (m >= 0xd0 && m <= 0xd7)) { /* markers without a length */
                i += 2;
                continue;
            }
            long len = be16(in + i + 2);
            if (len < 2 || i + 2 + len > n) return 1;
            if (m == 0xe1 && len >= 8 && !memcmp(in + i + 4, "Exif\0\0", 6))
                return tiff_orientation(in + i + 10, len - 8);
            i += 2 + len;
        }
        return 1;
    }
    for (long i = 8; i + 12 <= n;) {
        long len = be32(in + i);
        if (len > n - i - 12) return 1;
        if (!memcmp(in + i + 4, "IDAT", 4)) return 1;
        if (!memcmp(in + i + 4, "eXIf", 4)) return tiff_orientation(in + i + 8, len);
        i += 12 + len;
    }
    return 1;
}

/* ---- scaling (research R3) ----
 * ponytail: an area average on sRGB values; a linear-light pass or a sharper filter if a service
 * shows that it needs one. Changing it changes every result's bytes: a change to announce.
 *
 * A result pixel is the mean of the source pixels it covers. On a grid of sw * dw columns a source
 * pixel is dw wide and a result pixel sw wide, so every weight is a whole number and a row of weights
 * sums to sw (likewise sh down a column). With alpha, colors are weighted by it. */

/* One source row summed into dw result columns: hs[x * ch + c]. */
static void sum_row(const uint8_t *row, long sw, int ch, uint32_t *hs, long dw)
{
    for (long x = 0; x < dw; x++) {
        long x0 = x * sw, x1 = x0 + sw;
        uint32_t s0 = 0, s1 = 0, s2 = 0, s3 = 0;
        for (long s = x0 / dw; s * dw < x1; s++) {
            long lo = s * dw > x0 ? s * dw : x0, hi = (s + 1) * dw < x1 ? (s + 1) * dw : x1;
            uint32_t w = (uint32_t)(hi - lo);
            const uint8_t *p = row + s * ch;
            if (ch == 4) {
                w *= p[3];
                s3 += w;
            }
            s0 += w * p[0];
            s1 += w * p[1];
            s2 += w * p[2];
        }
        uint32_t *o = hs + x * ch;
        o[0] = s0;
        o[1] = s1;
        o[2] = s2;
        if (ch == 4) o[3] = s3;
    }
}

static void scale(const uint8_t *src, long sw, long sh, int ch, uint8_t *dst, long dw, long dh)
{
    uint32_t *hs = img_alloc((size_t)(dw * ch) * sizeof *hs);
    uint64_t *acc = img_alloc((size_t)(dw * ch) * sizeof *acc);
    uint64_t total = (uint64_t)sw * (uint64_t)sh;
    for (long y = 0; y < dh; y++) {
        long y0 = y * sh, y1 = y0 + sh;
        memset(acc, 0, (size_t)(dw * ch) * sizeof *acc);
        for (long r = y0 / dh; r * dh < y1; r++) {
            long lo = r * dh > y0 ? r * dh : y0, hi = (r + 1) * dh < y1 ? (r + 1) * dh : y1;
            uint64_t wy = (uint64_t)(hi - lo);
            sum_row(src + r * sw * ch, sw, ch, hs, dw);
            for (long i = 0; i < dw * ch; i++) acc[i] += wy * hs[i];
            POLL(sw); /* --timeout applies inside a large picture */
        }
        uint8_t *o = dst + y * dw * ch;
        for (long x = 0; x < dw; x++, o += ch) {
            uint64_t *a = acc + x * ch;
            if (ch == 3) {
                for (int c = 0; c < 3; c++) o[c] = (uint8_t)((a[c] + total / 2) / total);
                continue;
            }
            uint64_t cover = a[3]; /* the alpha summed over the area: at most 255 * total */
            o[3] = (uint8_t)((cover + total / 2) / total);
            for (int c = 0; c < 3; c++) o[c] = o[3] ? (uint8_t)((a[c] + cover / 2) / cover) : 0;
        }
    }
}

/* The picture px (w by h, as stored) turned as EXIF orientation o (2 to 8) says, into out. */
static void turn(const uint8_t *px, long w, long h, int ch, int o, uint8_t *out)
{
    long fw = o >= 5 ? h : w, fh = o >= 5 ? w : h;
    for (long y = 0; y < fh; y++)
        for (long x = 0; x < fw; x++) {
            long sx, sy;
            switch (o) {
            case 2: sx = w - 1 - x, sy = y; break;         /* mirrored left to right */
            case 3: sx = w - 1 - x, sy = h - 1 - y; break; /* half a turn */
            case 4: sx = x, sy = h - 1 - y; break;         /* mirrored top to bottom */
            case 5: sx = y, sy = x; break;                 /* mirrored on the main diagonal */
            case 6: sx = y, sy = h - 1 - x; break;         /* a quarter turn clockwise */
            case 7: sx = w - 1 - y, sy = h - 1 - x; break; /* mirrored on the other diagonal */
            default: sx = w - 1 - y, sy = x; break;        /* 8: a quarter turn counterclockwise */
            }
            const uint8_t *s = px + (sy * w + sx) * ch;
            uint8_t *d = out + (y * fw + x) * ch;
            for (int c = 0; c < ch; c++) d[c] = s[c];
        }
}

/* ---- encoding ---- */

static uint8_t *enc_out; /* (set and read within one call; points into the work area) */
static long enc_len, enc_cap;

static void put_piece(void *ctx, void *data, int n)
{
    (void)ctx;
    if (n > enc_cap - enc_len) jmp_restore(area_jb, 1);
    memcpy(enc_out + enc_len, data, (size_t)n);
    enc_len += n;
}

static void put_whole(void *ctx, void *data, int n)
{
    (void)ctx;
    enc_out = data;
    enc_len = n;
}

/* ---- pixels for std.window (spec 167) ---- */

/* ok(the decoded picture, turned as orientation o says, as a list[int]). A color under a transparent
   pixel is kept: what image_png writes reads back the same. */
static Variant *pixels_of(uint8_t *px, long sw, long sh, int ch, int o)
{
    long n = sw * sh;
    if (o != 1) {
        uint8_t *turned = img_alloc((size_t)(n * ch));
        turn(px, sw, sh, ch, o, turned);
        px = turned;
    }
    List *l = list_new(n); /* (running out of memory leaves the area to the next call) */
    GC_ROOT(&l);
    for (long i = 0; i < n; i++, px += ch)
        l->data[i].i = (ch == 4 ? (long)px[3] << 24 : 0xff000000L) | (long)px[0] << 16 | (long)px[1] << 8 | px[2];
    l->len = n;
    area_reset();
    Variant *r = make_result(0, (long)l);
    GC_UNROOT(1);
    return r;
}

/* The w by h pixels as a PNG: three channels when every pixel is opaque, else four. */
Str *image_png(List *pixels, long w, long h, Node *call)
{
    area_start(call);
    if (jmp_save(area_jb)) {
        area_reset();
        rt_raise_c("R0006", "Out of memory: this picture needs more than 256 MiB of working memory as a PNG.", call);
    }
    long n = w * h;
    int ch = 3;
    for (long i = 0; i < n && ch == 3; i++)
        if (((unsigned long)pixels->data[i].i >> 24 & 255) != 255) ch = 4;
    uint8_t *px = img_alloc((size_t)(n * ch)), *o = px;
    for (long i = 0; i < n; i++, o += ch) {
        unsigned long p = (unsigned long)pixels->data[i].i;
        o[0] = (uint8_t)(p >> 16);
        o[1] = (uint8_t)(p >> 8);
        o[2] = (uint8_t)p;
        if (ch == 4) o[3] = (uint8_t)(p >> 24);
    }
    POLL(n);
    enc_len = 0;
    if (!img_enc_png(put_whole, (int)w, (int)h, ch, px)) jmp_restore(area_jb, 1);
    Str *r = alloc_obj(OBJ_STR, enc_len + 9); /* pixels is not used after this */
    r->len = enc_len;
    memcpy(r->data, enc_out, (size_t)enc_len);
    enc_out = 0;
    area_reset();
    return r;
}

/* ---- the primitive ----
 * __image(op, b, box) -> result[bytes]. op 0: the header, as 5 bytes: format (1 JPEG, 2 PNG), width
 * and height as shown, each as two bytes, high first. op 1 and 2: b as a JPEG or a PNG that fits
 * box = max_w * 65536 + max_h (each 1 to 16384; std/image.vo checks). op 3 (spec 167, from
 * src/canvas.c, which checks the size): result[list[int]], the pixels as shown, 0xAARRGGBB. */
Variant *image_op(long op, Str *b, long box, Node *call)
{
    const uint8_t *in = (const uint8_t *)b->data; /* (no allocation on the collected heap until the result) */
    long n = b->len;
    char *what = 0;
    int format = sniff(in, n, &what);
    if (!format) {
        SB *sb = sb_new();
        sb_cstr(sb, "unsupported_media: the bytes are ");
        sb_cstr(sb, what);
        sb_cstr(sb, "; send JPEG or PNG");
        return fail(sb);
    }
    /* A PNG's size is at a fixed place; the decoder would call a side above its own bound unsupported. */
    if (format == IMG_PNG && n >= 24 && (be32(in + 16) > SIDE_MAX || be32(in + 20) > SIDE_MAX))
        return too_large(be32(in + 16), be32(in + 20));

    area_start(call);
    if (jmp_save(area_jb)) {
        SB *sb = sb_new();
        sb_cstr(sb, "image_too_large: the picture needs more than 256 MiB of working memory");
        return fail(sb);
    }
    void *dec = img_alloc(img_dec_size());
    ImgHead head = {0};
    const char *m = img_dec_head(dec, format, in, (size_t)n, &head);
    if (m) return decoder_err(format, m);
    int o = orientation(in, n, format);
    long sw = head.w, sh = head.h; /* as stored */
    long w = o >= 5 ? sh : sw, h = o >= 5 ? sw : sh; /* as shown */
    if (sw < 1 || sh < 1) return decoder_err(format, "#image: bad header");
    if (w > SIDE_MAX || h > SIDE_MAX || w * h > PIXELS_MAX) return too_large(w, h);
    int ch = head.alpha ? 4 : 3;
    long pxn = sw * sh * ch;
    if (head.work > (uint64_t)AREA || (long)head.work + pxn + area_used > AREA) {
        SB *sb = sb_new();
        sb_cstr(sb, "image_too_large: ");
        int_to_dec(sb, w);
        sb_cstr(sb, " by ");
        int_to_dec(sb, h);
        sb_cstr(sb, " pixels need ");
        int_to_dec(sb, (long)((head.work + (uint64_t)pxn + (uint64_t)area_used + (1 << 20) - 1) >> 20));
        sb_cstr(sb, " MiB to read; at most 256 MiB");
        return fail(sb);
    }
    if (op == 0) {
        area_reset();
        Str *r = alloc_obj(OBJ_STR, 5 + 9);
        r->len = 5;
        r->data[0] = (char)format;
        r->data[1] = (char)(w >> 8);
        r->data[2] = (char)w;
        r->data[3] = (char)(h >> 8);
        r->data[4] = (char)h;
        return make_result(0, (long)r);
    }

    uint8_t *work = img_alloc((size_t)head.work);
    uint8_t *px = img_alloc((size_t)pxn);
    for (long upto = SLICE;; upto += SLICE) {
        m = img_dec_frame(dec, px, (size_t)pxn, work, (size_t)head.work, (size_t)upto);
        if (m != img_more) break;
        POLL(BUDGET_UNITS / 4);
    }
    if (m) return decoder_err(format, m);
    if (op == 3) return pixels_of(px, sw, sh, ch, o);

    /* The size that fits the box, on the picture as shown (research R3), then as stored. */
    long bw = box >> 16, bh = box & 0xffff, fw = w, fh = h;
    if (w > bw || h > bh) {
        if (w * bh <= h * bw) {
            fh = bh;
            fw = (w * bh + h / 2) / h;
        } else {
            fw = bw;
            fh = (h * bw + w / 2) / w;
        }
        if (fw < 1) fw = 1;
        if (fh < 1) fh = 1;
    }
    long dw = o >= 5 ? fh : fw, dh = o >= 5 ? fw : fh;
    uint8_t *pic = px;
    if (dw != sw || dh != sh) {
        pic = img_alloc((size_t)(dw * dh * ch));
        scale(px, sw, sh, ch, pic, dw, dh);
    } else if (ch == 4) {
        for (long i = 0; i < pxn; i += 4) /* as scale does: no color is kept under a transparent pixel */
            if (!px[i + 3]) px[i] = px[i + 1] = px[i + 2] = 0;
    }
    if (o != 1) {
        uint8_t *turned = img_alloc((size_t)(fw * fh * ch));
        turn(pic, dw, dh, ch, o, turned);
        pic = turned;
    }
    enc_len = 0;
    int written;
    if (op == 1) {
        if (ch == 4) { /* JPEG has no transparency: onto white, in place */
            for (long i = 0, j = 0; i < fw * fh * 4; i += 4, j += 3) {
                long a = pic[i + 3];
                for (int c = 0; c < 3; c++) pic[j + c] = (uint8_t)((pic[i + c] * a + 255 * (255 - a) + 127) / 255);
            }
        }
        enc_out = area_rest(fw * fh * 6 + 4096, &enc_cap);
        written = img_enc_jpeg(put_piece, (int)fw, (int)fh, pic); /* (at most the box: no POLL inside) */
    } else {
        written = img_enc_png(put_whole, (int)fw, (int)fh, ch, pic);
    }
    if (!written) jmp_restore(area_jb, 1);
    Str *r = alloc_obj(OBJ_STR, enc_len + 9); /* b is not used after this */
    r->len = enc_len;
    memcpy(r->data, enc_out, (size_t)enc_len);
    enc_out = 0;
    area_reset();
    return make_result(0, (long)r);
}
