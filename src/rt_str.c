/* String builtins and conversions (ported from src/rt_str.s, spec 008). Runtime code: a heap
 * reference held across an allocation is registered with GC_ROOT (research R4). */
#include "vo.h"

/* The one-character string of an ASCII byte: one permanent string each, shared by `chars`, `slice`
 * and `chr`, so text read a character at a time allocates nothing per character. */
Str *str_ones[128]; /* (native code reads it: src/native.c) */

Str *str_one(int c)
{
    if (!str_ones[0]) {
        perm_begin();
        for (int i = 0; i < 128; i++) {
            char b = (char)i;
            str_ones[i] = str_new(&b, 1);
        }
        perm_end();
    }
    return str_ones[c & 127];
}

Str *str_concat(Str *a, Str *b)
{
#ifdef GC_STRESS_BUILD
    gc_check(a, OBJ_STR); /* stress build: a live OBJ_STR (spec 003 FR-011) */
    gc_check(b, OBJ_STR);
#endif
    long n = a->len + b->len;
    GC_ROOT(&a);
    GC_ROOT(&b);
    Str *s = alloc_obj(OBJ_STR, n + 9);
    GC_UNROOT(2);
    s->len = n;
    mem_copy(s->data, a->data, a->len);
    mem_copy(s->data + a->len, b->data, b->len);
    return s;
}

/* a + b for `set s = s + b` (OPC_APPEND). owned: a came from here and nothing has read it since, so
 * no other value can show the change: b goes into a's spare room when it fits. Otherwise a new
 * string: with half as much room again when a was owned and outgrown (appending n bytes one at a
 * time then copies about 3n bytes in all, not n * n / 2), with none when it was not, so a loop that
 * reads and appends allocates exactly what str_concat would. */
Str *str_append(Str *a, Str *b, int owned)
{
#ifdef GC_STRESS_BUILD
    gc_check(a, OBJ_STR);
    gc_check(b, OBJ_STR);
#endif
    long n = a->len + b->len;
    if (owned && n + 17 <= (long)a->hdr.size) { /* header 8, length 8, the bytes and their NUL */
        mem_copy(a->data + a->len, b->data, b->len); /* the room beyond was zeroed when a was made */
        a->len = n;
        return a;
    }
    long room = owned ? n + (n >> 1) : n;
    if (room + 17 >= 1L << 31) room = n; /* no header describes more: alloc_obj reports what does not fit */
    GC_ROOT(&a);
    GC_ROOT(&b);
    Str *s = alloc_obj(OBJ_STR, room + 9);
    GC_UNROOT(2);
    s->len = n;
    mem_copy(s->data, a->data, a->len);
    mem_copy(s->data + a->len, b->data, b->len);
    return s;
}

/* The n strings at parts as one (OPC_JOIN): measured, allocated once, each byte copied once. parts
 * is on the value stack, so the pieces are rooted. */
Str *str_join(W *parts, long n)
{
    if (n == 1) return parts[0].s;
    long total = 0;
    for (long i = 0; i < n; i++) total += parts[i].s->len;
    Str *s = alloc_obj(OBJ_STR, total + 9);
    s->len = total;
    char *p = s->data;
    for (long i = 0; i < n; i++) {
        mem_copy(p, parts[i].s->data, parts[i].s->len);
        p += parts[i].s->len;
    }
    return s;
}

/* 1 when byte i of s is a UTF-8 continuation byte (i < len). */
int is_cont(Str *s, long i)
{
    return i < s->len && ((unsigned char)s->data[i] & 0xC0) == 0x80;
}

/* spec 021: bytes a to b - 1 of a bytes value (no character boundaries). */
Str *rt_slice_bytes(Str *s, long a, long b, Node *node)
{
    long len = s->len;
    if (a < 0 || a > len) rt_index_error(node, a, len);
    if (b < a || b > len) rt_index_error(node, b, len);
    return str_new(s->data + a, b - a);
}

Str *rt_slice_str(Str *s, long a, long b, Node *node)
{
    long len = s->len;
    if (a < 0 || a > len) rt_index_error(node, a, len);
    if (b < a || b > len) rt_index_error(node, b, len);
    long split = -1; /* R0007 on the boundary that splits a character */
    if (is_cont(s, a))
        split = a;
    else if (is_cont(s, b))
        split = b;
    if (split >= 0)
        rt_raise("R0007", msg("Slice boundary $1 splits a UTF-8 character.", int_to_str(split), 0, 0), node);
    if (b - a == 1 && !(s->data[a] & 0x80)) return str_one(s->data[a]);
    return str_new(s->data + a, b - a);
}

/* The offset of the first byte c in p[0..n), or n: 8 bytes at a time while none of them is c. */
static long find_byte(const char *p, long n, char c)
{
    const unsigned long ones = 0x0101010101010101UL, highs = 0x8080808080808080UL;
    unsigned long pat = (unsigned char)c * ones;
    long i = 0;
    for (; i + 8 <= n; i += 8) {
        unsigned long x = LD8(p + i) ^ pat; /* a zero byte where p has c */
        if ((x - ones) & ~x & highs) break;
    }
    while (i < n && p[i] != c) i++;
    return i;
}

/* Byte offset of the first occurrence at or after from, or -1. */
long str_find_from(Str *s, Str *sub, long from)
{
    long last = s->len - sub->len; /* last start */
    if (!sub->len) return from <= last ? from : -1;
    for (long i = from; i <= last; i++) {
        if (s->data[i] != sub->data[0]) { /* skip to the next place the first byte occurs */
            long span = last + 1 - i;
            if (span > BUDGET_UNITS) span = BUDGET_UNITS; /* the deadline is still checked on the way */
            long skip = find_byte(s->data + i, span, sub->data[0]);
            POLL(skip);
            i += skip - 1;
            continue;
        }
        long k = 1;
        while (k < sub->len && s->data[i + k] == sub->data[k]) k++;
        if (k >= sub->len) return i;
        POLL(k + 1); /* one work unit per byte compared */
    }
    return -1;
}

long rt_find(Str *s, Str *sub)
{
    return str_find_from(s, sub, 0);
}

List *rt_split(Str *s, Str *sep, Node *node)
{
    if (!sep->len) rt_raise_c("R0007", "`split` needs a non-empty separator.", node);
    GC_ROOT(&s);
    GC_ROOT(&sep);
    List *list = list_new(4);
    GC_ROOT(&list);
    long start = 0; /* piece start */
    for (;;) {
        POLL(1);
        long at = str_find_from(s, sep, start);
        if (at < 0) break;
        list_push(list, (long)str_new(s->data + start, at - start));
        start = at + sep->len;
    }
    list_push(list, (long)str_new(s->data + start, s->len - start));
    GC_UNROOT(3);
    return list;
}

Str *rt_join(List *list, Str *sep)
{
    GC_ROOT(&list);
    GC_ROOT(&sep);
    SB *sb = sb_new();
    GC_ROOT(&sb);
    for (long i = 0;; i++) {
        POLL(1);
        if (i >= list->len) break;
        if (i) sb_str(sb, sep);
        sb_str(sb, list->data[i].s);
    }
    GC_UNROOT(3);
    return sb_finish(sb);
}

int is_space(int c)
{
    return c == ' ' || (c >= 9 && c <= 13);
}

Str *rt_trim(Str *s)
{
    long a = 0, b = s->len;
    while (a < b && is_space((unsigned char)s->data[a])) a++;
    while (b > a && is_space((unsigned char)s->data[b - 1])) b--;
    return str_new(s->data + a, b - a);
}

List *rt_chars(Str *s)
{
    GC_ROOT(&s);
    List *list = list_new(s->len);
    GC_ROOT(&list);
    for (long i = 0; i < s->len;) {
        long k = utf8_seq_len(s->data + i, s->len - i);
        if (!k) k = 1;
        list_push(list, (long)(k == 1 && !(s->data[i] & 0x80) ? str_one(s->data[i]) : str_new(s->data + i, k)));
        i += k;
    }
    GC_UNROOT(2);
    return list;
}

Str *bool_str(long b)
{
    return str_from_cstr(b ? "true" : "false");
}

/* result[int]: ok(value) or err("invalid int: <text>"). */
Variant *rt_parse_int(Str *s)
{
    long v;
    if (!dec_to_int(s->data, s->len, &v)) return make_result(0, v);
    return make_result(1, (long)msg("invalid int: $1", s, 0, 0));
}

Variant *rt_parse_float(Str *s)
{
    long v;
    if (!float_parse(s->data, s->len, &v)) return make_result(0, v);
    return make_result(1, (long)msg("invalid float: $1", s, 0, 0));
}

/* Truncates toward zero; R0007 for NaN, infinities and values outside the int range. */
long rt_int_of_float(long bits, Node *node)
{
    Bits x = {.i = bits};
    if (x.d == x.d && !(9223372036854775808.0 <= x.d) && !(x.d < -9223372036854775808.0)) return (long)x.d;
    rt_raise("R0007", msg("Cannot convert $1 to int.", float_to_str(bits), 0, 0), node);
    return 0;
}

long rt_float_of_int(long i)
{
    Bits x = {.d = (double)i};
    return x.i;
}

long rt_abs(long v, int kind, Node *node)
{
    if (kind == TY_FLOAT) return (long)((unsigned long)v << 1 >> 1); /* clear the sign bit */
    if (v >= 0) return v;
    if (v == (long)(1UL << 63)) { /* abs(MIN) overflows */
        rt_overflow(node);
        return v;
    }
    return -v;
}

long rt_minmax(long a, long b, int kind, int want_max)
{
    int b_less; /* b < a */
    if (kind == TY_FLOAT) {
        Bits x = {.i = a}, y = {.i = b};
        b_less = y.d < x.d;
    } else if (kind == TY_STR) {
        b_less = str_cmp((Str *)b, (Str *)a) < 0;
    } else if (kind == TY_RECORD || kind == TY_VARIANT || kind == TY_BYTES) { /* spec 014; spec 056: variants (and
                                                                                 bytes, byte by byte, not by address) */
        b_less = elem_less(b, a, kind);
    } else {
        b_less = b < a;
    }
    return (b_less ^ want_max) ? b : a; /* min: b when b < a; max: b when not (b < a) */
}

#include "case_table.h"

/* The simple case mapping of code point cp in a generated table (binary search), or cp. */
static unsigned case_lookup(const unsigned (*t)[2], long n, unsigned cp)
{
    long lo = 0, hi = n - 1;
    while (lo <= hi) {
        long mid = (lo + hi) / 2;
        if (t[mid][0] == cp) return t[mid][1];
        if (t[mid][0] < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    return cp;
}

/* cp in lower case, as `lower` gives it (spec 167). */
unsigned lower_cp(unsigned cp)
{
    if (cp < 128) return cp >= 'A' && cp <= 'Z' ? cp + 32 : cp;
    return case_lookup(case_lower, (long)(sizeof case_lower / sizeof case_lower[0]), cp);
}

/* Letters to upper (1) or lower (0) case. ASCII in place; spec 042: Latin, Greek and Cyrillic letters by
 * their simple (one code point) mapping from src/case_table.h, whose UTF-8 length may differ; every
 * other character unchanged. */
Str *rt_case(Str *s, int upper)
{
    long i = 0;
    while (i < s->len && !((unsigned char)s->data[i] & 0x80)) i++;
    if (i == s->len) { /* ASCII only: a byte loop over a copy */
        Str *r = str_new(s->data, s->len);
        for (i = 0; i < r->len; i++) {
            int c = (unsigned char)r->data[i];
            if (upper && c >= 'a' && c <= 'z') c -= 32;
            if (!upper && c >= 'A' && c <= 'Z') c += 32;
            r->data[i] = (char)c;
        }
        return r;
    }
    GC_ROOT(&s);
    SB *sb = sb_new();
    GC_ROOT(&sb);
    const unsigned (*t)[2] = upper ? case_upper : case_lower;
    long tn = (long)(upper ? sizeof case_upper : sizeof case_lower) / (long)sizeof t[0];
    for (i = 0; i < s->len;) {
        int c = (unsigned char)s->data[i];
        if (c < 0x80) {
            if (upper && c >= 'a' && c <= 'z') c -= 32;
            if (!upper && c >= 'A' && c <= 'Z') c += 32;
            sb_byte(sb, c);
            i++;
            continue;
        }
        long k = c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4; /* (a str is valid UTF-8) */
        unsigned cp = 0, to;
        if (k == 2) { /* every table entry is below U+0800 */
            cp = (unsigned)(c & 0x1f) << 6 | ((unsigned char)s->data[i + 1] & 0x3f);
            to = case_lookup(t, tn, cp);
        } else {
            to = cp;
        }
        if (k != 2 || to == cp) {
            sb_bytes(sb, s->data + i, k);
        } else if (to < 0x80) {
            sb_byte(sb, (int)to);
        } else if (to < 0x800) {
            sb_byte(sb, (int)(0xc0 | to >> 6));
            sb_byte(sb, (int)(0x80 | (to & 63)));
        } else {
            sb_byte(sb, (int)(0xe0 | to >> 12));
            sb_byte(sb, (int)(0x80 | (to >> 6 & 63)));
            sb_byte(sb, (int)(0x80 | (to & 63)));
        }
        i += k;
    }
    Str *r = sb_finish(sb);
    GC_UNROOT(2);
    return r;
}

/* The code point of a one-character string (R0007 otherwise). */
long rt_ord(Str *s, Node *node)
{
    long k = utf8_seq_len(s->data, s->len);
    if (k && k == s->len) {
        int c = (unsigned char)s->data[0];
        if (k == 1) return c;
        long cp = c & (k == 2 ? 0x1f : k == 3 ? 0x0f : 0x07);
        for (long i = 1; i < k; i++) cp = cp << 6 | ((unsigned char)s->data[i] & 0x3f); /* continuation bytes */
        return cp;
    }
    GC_ROOT(&s); /* R0007 with the string in vo syntax */
    SB *sb = sb_new();
    GC_ROOT(&sb);
    render_str_lit(sb, s);
    GC_UNROOT(2);
    rt_raise("R0007", msg("`ord` needs exactly one character, found $1.", sb_finish(sb), 0, 0), node);
    return 0;
}

/* Byte i of s, 0 to 255 (R0003 out of range). */
long rt_byte_at(Str *s, long i, Node *node)
{
    if (i < 0 || i >= s->len) rt_index_error(node, i, s->len);
    return (unsigned char)s->data[i];
}

/* The one-character string for a code point (R0007 for negatives, surrogates, > 0x10FFFF). */
Str *rt_chr(long cp, Node *node)
{
    if (cp < 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        rt_raise("R0007", msg("`chr` needs a Unicode code point, found $1.", int_to_str(cp), 0, 0), node);
        return 0;
    }
    char buf[4];
    long n;
    if (cp < 0x80) {
        return str_one((int)cp);
    } else if (cp < 0x800) {
        buf[0] = (char)(cp >> 6 | 0xC0);
        buf[1] = (char)((cp & 0x3f) | 0x80);
        n = 2;
    } else if (cp < 0x10000) {
        buf[0] = (char)(cp >> 12 | 0xE0);
        buf[1] = (char)((cp >> 6 & 0x3f) | 0x80);
        buf[2] = (char)((cp & 0x3f) | 0x80);
        n = 3;
    } else {
        buf[0] = (char)(cp >> 18 | 0xF0);
        buf[1] = (char)((cp >> 12 & 0x3f) | 0x80);
        buf[2] = (char)((cp >> 6 & 0x3f) | 0x80);
        buf[3] = (char)((cp & 0x3f) | 0x80);
        n = 4;
    }
    return str_new(buf, n);
}
