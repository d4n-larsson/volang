/* std.bytes's primitives (spec 021): conversions between bytes, str and list[int], hex and base64.
 * A bytes value is a Str object whose data may be any bytes (research R1); only the checker tells the
 * two types apart. Errors that a function cannot return as an `err` stop with R0007 at the user's
 * call (std_user_call). */
#include "vo.h"

static const char hexd[] = "0123456789abcdef";
static const char b64d[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/* A new bytes value of n bytes, zeroed (the arena is zeroed), to be filled in. */
static Str *bytes_alloc(long n)
{
    Str *s = alloc_obj(OBJ_STR, n + 9);
    s->len = n;
    return s;
}

/* to_text: ok(the same bytes as str) when they are well-formed UTF-8, else err naming the first bad byte. */
Variant *bytes_to_text(Str *b)
{
    long bad = utf8_validate(b->data, b->len);
    if (bad < 0) return make_result(0, (long)b);
    return make_result(1, (long)msg("not UTF-8 at byte $1", int_to_str(bad), 0, 0));
}

/* from_ints: R0007 for an element outside 0 to 255, naming its index and value. */
/* Spec 117: encodes code point c as UTF-8 at out + n (when out), returning the new length. */
static long put_utf8(char *out, long n, unsigned c)
{
    char t[4];
    int k;
    if (c < 0x80) t[0] = (char)c, k = 1;
    else if (c < 0x800) t[0] = (char)(0xC0 | c >> 6), t[1] = (char)(0x80 | (c & 0x3F)), k = 2;
    else if (c < 0x10000) t[0] = (char)(0xE0 | c >> 12), t[1] = (char)(0x80 | (c >> 6 & 0x3F)), t[2] = (char)(0x80 | (c & 0x3F)), k = 3;
    else t[0] = (char)(0xF0 | c >> 18), t[1] = (char)(0x80 | (c >> 12 & 0x3F)), t[2] = (char)(0x80 | (c >> 6 & 0x3F)), t[3] = (char)(0x80 | (c & 0x3F)), k = 4;
    for (int i = 0; i < k; i++)
        if (out) out[n + i] = t[i];
    return n + k;
}

/* Spec 117: the WHATWG UTF-8 decoder over b, U+FFFD for each maximal invalid subpart (as Python's
 * decode("utf-8", "replace")); writes into out when given, and returns the length either way. */
static long lossy_pass(Str *b, char *out)
{
    long n = 0;
    unsigned cp = 0, lower = 0x80, upper = 0xBF;
    int needed = 0, seen = 0;
    for (long i = 0; i < b->len; i++) {
        unsigned c = (unsigned char)b->data[i];
        if (!needed) {
            if (c <= 0x7F) n = put_utf8(out, n, c);
            else if (c >= 0xC2 && c <= 0xDF) needed = 1, cp = c & 0x1F;
            else if (c >= 0xE0 && c <= 0xEF) {
                if (c == 0xE0) lower = 0xA0;
                if (c == 0xED) upper = 0x9F;
                needed = 2, cp = c & 0x0F;
            } else if (c >= 0xF0 && c <= 0xF4) {
                if (c == 0xF0) lower = 0x90;
                if (c == 0xF4) upper = 0x8F;
                needed = 3, cp = c & 0x07;
            } else n = put_utf8(out, n, 0xFFFD);
            continue;
        }
        if (c < lower || c > upper) { /* the subpart ends here; this byte starts afresh */
            needed = seen = 0, cp = 0, lower = 0x80, upper = 0xBF;
            n = put_utf8(out, n, 0xFFFD);
            i--;
            continue;
        }
        lower = 0x80, upper = 0xBF;
        cp = cp << 6 | (c & 0x3F);
        if (++seen == needed) n = put_utf8(out, n, cp), needed = seen = 0, cp = 0;
    }
    if (needed) n = put_utf8(out, n, 0xFFFD);
    return n;
}

/* Spec 117: __bytes_lossy(b), b as text with every invalid UTF-8 sequence as U+FFFD; one allocation. */
Str *bytes_lossy(Str *b)
{
    GC_ROOT(&b);
    Str *s = bytes_alloc(lossy_pass(b, 0));
    GC_UNROOT(1);
    lossy_pass(b, s->data);
    return s;
}

Str *bytes_from_ints(List *xs, Node *node)
{
    for (long i = 0; i < xs->len; i++) {
        long v = xs->data[i].i;
        if (v < 0 || v > 255) {
            Str *a = int_to_str(i);
            GC_ROOT(&a); /* (rt_raise does not return: no unroot) */
            Str *b = int_to_str(v);
            rt_raise("R0007", msg("Byte $1 is $2, not 0 to 255.", a, b, 0), std_user_call(node));
        }
    }
    GC_ROOT(&xs);
    Str *s = bytes_alloc(xs->len);
    for (long i = 0; i < xs->len; i++) s->data[i] = (char)(unsigned char)xs->data[i].i;
    GC_UNROOT(1);
    return s;
}

/* Spec 118: R0007 unless width is 1 to 8. */
static void be_width(long width, Node *node)
{
    if (width >= 1 && width <= 8) return;
    rt_raise("R0007", msg("The width is $1, not 1 to 8.", int_to_str(width), 0, 0), std_user_call(node));
}

/* Spec 118: __bytes_be(n, width), n as width bytes, most significant first; spec 155: __bytes_le, little: least
 * significant first. n fits when it is 0 to 256^width - 1; at width 8 every int does (its 64-bit pattern, as std.bits
 * sees it). */
Str *bytes_of_uint(long n, long width, int little, Node *node)
{
    be_width(width, node);
    if (width < 8 && (n < 0 || n >> (8 * width) != 0)) {
        Str *a = int_to_str(n);
        GC_ROOT(&a); /* (rt_raise does not return: no unroot) */
        Str *w = int_to_str(width);
        GC_ROOT(&w);
        Str *top = int_to_str((1L << (8 * width)) - 1);
        rt_raise("R0007", msg("$1 does not fit $2 bytes: 0 to $3.", a, w, top), std_user_call(node));
    }
    Str *s = bytes_alloc(width);
    unsigned long u = (unsigned long)n;
    for (long i = 0; i < width; i++, u >>= 8) s->data[little ? i : width - 1 - i] = (char)(u & 0xFF);
    return s;
}

/* Spec 118: __bytes_unbe(b, at, width), the width bytes of b from index at, most significant first; spec 155:
 * __bytes_unle, little: least significant first. */
long bytes_to_uint(Str *b, long at, long width, int little, Node *node)
{
    be_width(width, node);
    if (at < 0 || at > b->len - width) {
        Str *a = int_to_str(at);
        GC_ROOT(&a); /* (rt_raise does not return: no unroot) */
        Str *w = int_to_str(width);
        GC_ROOT(&w);
        Str *n = int_to_str(b->len);
        rt_raise("R0007", msg("$2 bytes from index $1 run past the end: the length is $3.", a, w, n), std_user_call(node));
    }
    unsigned long u = 0;
    for (long i = 0; i < width; i++) u = u << 8 | (unsigned char)b->data[at + (little ? width - 1 - i : i)];
    return (long)u;
}

/* Spec 155: R0007 unless width is 4 or 8. */
static void float_width(long width, Node *node)
{
    if (width == 4 || width == 8) return;
    rt_raise("R0007", msg("The width is $1, not 4 or 8.", int_to_str(width), 0, 0), std_user_call(node));
}

/* Spec 155: __float_bits(x, width), the IEEE 754 bits of the float whose bits are x, at width 4 rounded to the nearest
 * float32. Every NaN gives the one quiet NaN: which one an operation makes differs by processor. */
long float_to_bits(long x, long width, Node *node)
{
    float_width(width, node);
    double d = bits_to_double(x);
    if (d != d) return width == 4 ? 0x7FC00000 : 0x7FF8000000000000;
    if (width == 8) return x;
    float f = (float)d;
    unsigned int u;
    mem_copy((char *)&u, (char *)&f, 4);
    return (long)u;
}

/* Spec 155: __bits_float(n, width), the float (as bits) that n holds the bits of; at width 4 n is 0 to 2^32 - 1. */
long float_of_bits(long n, long width, Node *node)
{
    float_width(width, node);
    if (width == 8) return n;
    if (n < 0 || n > 0xFFFFFFFF)
        rt_raise("R0007", msg("$1 does not fit 4 bytes: 0 to 4294967295.", int_to_str(n), 0, 0), std_user_call(node));
    unsigned int u = (unsigned int)n;
    float f;
    mem_copy((char *)&f, (char *)&u, 4);
    return double_to_bits(f);
}

List *bytes_to_ints(Str *b)
{
    GC_ROOT(&b);
    List *l = list_new(b->len);
    for (long i = 0; i < b->len; i++) list_push(l, (unsigned char)b->data[i]);
    GC_UNROOT(1);
    return l;
}

Str *bytes_to_hex(Str *b)
{
    GC_ROOT(&b);
    Str *s = bytes_alloc(b->len * 2);
    for (long i = 0; i < b->len; i++) {
        unsigned char c = (unsigned char)b->data[i];
        s->data[2 * i] = hexd[c >> 4];
        s->data[2 * i + 1] = hexd[c & 15];
    }
    GC_UNROOT(1);
    return s;
}

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static Variant *err_at(char *tmpl, long pos)
{
    return make_result(1, (long)msg(tmpl, int_to_str(pos), 0, 0));
}

/* from_hex: either case; err for a character that is not a hex digit (its position) or an odd count. */
Variant *bytes_from_hex(Str *s)
{
    for (long i = 0; i < s->len; i++)
        if (hex_val(s->data[i]) < 0) return err_at("not hex at position $1", i);
    if (s->len % 2) return make_result(1, (long)str_from_cstr("odd number of hex digits"));
    GC_ROOT(&s);
    Str *b = bytes_alloc(s->len / 2);
    for (long i = 0; i < b->len; i++)
        b->data[i] = (char)(hex_val(s->data[2 * i]) * 16 + hex_val(s->data[2 * i + 1]));
    GC_UNROOT(1);
    return make_result(0, (long)b);
}

/* RFC 4648 base64, standard alphabet, padded. */
Str *bytes_to_base64(Str *b)
{
    GC_ROOT(&b);
    long n = b->len;
    Str *s = bytes_alloc((n + 2) / 3 * 4);
    char *w = s->data;
    const unsigned char *p = (const unsigned char *)b->data;
    long i = 0;
    for (; i + 3 <= n; i += 3) {
        unsigned long v = (unsigned long)p[i] << 16 | (unsigned long)p[i + 1] << 8 | p[i + 2];
        *w++ = b64d[v >> 18];
        *w++ = b64d[(v >> 12) & 63];
        *w++ = b64d[(v >> 6) & 63];
        *w++ = b64d[v & 63];
    }
    if (n - i == 1) {
        unsigned long v = (unsigned long)p[i] << 16;
        *w++ = b64d[v >> 18];
        *w++ = b64d[(v >> 12) & 63];
        *w++ = '=';
        *w++ = '=';
    } else if (n - i == 2) {
        unsigned long v = (unsigned long)p[i] << 16 | (unsigned long)p[i + 1] << 8;
        *w++ = b64d[v >> 18];
        *w++ = b64d[(v >> 12) & 63];
        *w++ = b64d[(v >> 6) & 63];
        *w++ = '=';
    }
    GC_UNROOT(1);
    return s;
}

static int b64_val(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/* from_base64: padded standard base64 only. err for a bad character (its position), padding anywhere
 * but the last two places of the last group, or a length that is not a multiple of 4. */
Variant *bytes_from_base64(Str *s)
{
    long n = s->len, pad = 0;
    if (n >= 1 && s->data[n - 1] == '=') pad++;
    if (n >= 2 && s->data[n - 2] == '=') pad++;
    for (long i = 0; i < n - pad; i++)
        if (b64_val(s->data[i]) < 0) return err_at("not base64 at position $1", i);
    if (n % 4) return make_result(1, (long)str_from_cstr("length is not a multiple of 4"));
    GC_ROOT(&s);
    Str *b = bytes_alloc(n / 4 * 3 - pad);
    long o = 0;
    for (long i = 0; i < n; i += 4) {
        unsigned long v = 0;
        for (int k = 0; k < 4; k++) {
            int d = s->data[i + k] == '=' ? 0 : b64_val(s->data[i + k]);
            v = v << 6 | (unsigned long)d;
        }
        if (o < b->len) b->data[o++] = (char)(v >> 16);
        if (o < b->len) b->data[o++] = (char)(v >> 8);
        if (o < b->len) b->data[o++] = (char)v;
    }
    GC_UNROOT(1);
    return make_result(0, (long)b);
}

/* ---- strict text (spec 021, research R5): every str is well-formed UTF-8 ---- */

/* An ok(str) result whose text is not UTF-8 becomes err(tmpl), $1 the offset of the first bad byte. */
Variant *strict_result(Variant *r, char *tmpl)
{
    if (r->tag != 0 || !r->pay.s) return r;
    long bad = utf8_validate(r->pay.s->data, r->pay.s->len);
    if (bad < 0) return r;
    return make_result(1, (long)msg(tmpl, int_to_str(bad), 0, 0));
}

/* R0007 at node for a str that is not UTF-8 (tmpl: $1 the offset); otherwise s. */
Str *strict_str(Str *s, char *tmpl, Node *node)
{
    long bad = utf8_validate(s->data, s->len);
    if (bad >= 0) rt_raise("R0007", msg(tmpl, int_to_str(bad), 0, 0), node);
    return s;
}

/* args(): R0007 at node naming the first argument that is not UTF-8. */
List *strict_args(List *l, Node *node)
{
    for (long i = 0; i < l->len; i++) {
        Str *a = l->data[i].s;
        long bad = utf8_validate(a->data, a->len);
        if (bad >= 0) {
            Str *k = int_to_str(i);
            GC_ROOT(&k); /* (rt_raise does not return: no unroot) */
            rt_raise("R0007", msg("Argument $1 is not UTF-8 at byte $2.", k, int_to_str(bad), 0), node);
        }
    }
    return l;
}
