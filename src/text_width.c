/* Spec 088: std.text.display_width, the columns a text takes in a terminal (research R5). Per code
 * point from the generated tables (src/text_width_table.c, Unicode 16): zero width, else 2 when wide,
 * else 1. Sequences: after a zero-width joiner an Extended_Pictographic code point joins the previous
 * cell (0); VS16 makes a 1-column Emoji 2; VS15 makes a 2-column one 1. Regional indicators count 1
 * each, so a flag is 2. Every str is UTF-8, so decoding cannot fail.
 * Spec 114: the same walk also gives the cells, the units display_width counts as one (a character with
 * its marks, variation selectors and modifiers, an emoji ZWJ sequence, a flag; a control character is a
 * cell of its own), so std.text.truncate and wrap never split one; and is_letter (general category L). */
#include "vo.h"

extern const unsigned tw_zero[], tw_wide[], tw_emoji[], tw_pict[], tw_letter[];
extern const long tw_zero_n, tw_wide_n, tw_emoji_n, tw_pict_n, tw_letter_n;

/* Whether c lies in one of the n sorted [first, last] ranges of t. */
static int in_ranges(const unsigned *t, long n, unsigned c)
{
    long lo = 0, hi = n - 1;
    while (lo <= hi) {
        long mid = (lo + hi) / 2;
        if (c < t[2 * mid]) hi = mid - 1;
        else if (c > t[2 * mid + 1]) lo = mid + 1;
        else return 1;
    }
    return 0;
}

typedef void (*cell_fn)(void *ctx, Str *s, long start, long end);

/* The columns of s; with f, f(ctx, s, start, end) for each cell, in order, the cells' columns summing to
 * the total. A joining character with no open cell (at the start, or after a control) opens one. */
static long tw_walk(Str *s, cell_fn f, void *ctx)
{
    long total = 0, cell = -1; /* cell: the open cell's first byte, -1 when none */
    int after_zwj = 0, prev_width = 0, prev_emoji = 0, ri_open = 0;
    long at = 0;
    for (long i = 0; i < s->len;) {
        unsigned char b = (unsigned char)s->data[i];
        unsigned c;
        int n = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
        c = n == 1 ? b : n == 2 ? b & 0x1F : n == 3 ? b & 0x0F : b & 0x07;
        for (int k = 1; k < n && i + k < s->len; k++) c = c << 6 | ((unsigned char)s->data[i + k] & 0x3F);
        at = i;
        i += n;
        if (c == 0xFE0F || c == 0xFE0E || c == 0x200D || (after_zwj && in_ranges(tw_pict, tw_pict_n, c))) {
            if (cell < 0) cell = at;
            if (c == 0xFE0F) { /* VS16: emoji presentation */
                if (prev_emoji && prev_width == 1) total++, prev_width = 2;
            } else if (c == 0xFE0E) { /* VS15: text presentation */
                if (prev_emoji && prev_width == 2) total--, prev_width = 1;
            } else {
                after_zwj = c == 0x200D; /* a ZWJ waits for a pictograph, which joins into the cell */
            }
            continue;
        }
        after_zwj = 0;
        if (c < 0x20 || (c >= 0x7F && c <= 0x9F)) { /* a control character: a cell of its own, 0 columns */
            if (f && cell >= 0) f(ctx, s, cell, at);
            if (f) f(ctx, s, at, i);
            cell = -1;
            prev_width = prev_emoji = 0; /* (a VS after it has no character to widen) */
            continue;
        }
        if (in_ranges(tw_zero, tw_zero_n, c)) { /* (marks keep the previous cell's state) */
            if (cell < 0) cell = at;
            continue;
        }
        int ri = c >= 0x1F1E6 && c <= 0x1F1FF;
        int w = in_ranges(tw_wide, tw_wide_n, c) ? 2 : 1;
        if (!(ri && ri_open && cell >= 0)) { /* a new cell, but the second regional indicator of a flag */
            if (f && cell >= 0) f(ctx, s, cell, at);
            cell = at;
            ri_open = ri;
        } else {
            ri_open = 0;
        }
        total += w;
        prev_width = w;
        prev_emoji = !ri && in_ranges(tw_emoji, tw_emoji_n, c); /* (a flag is 2 columns already) */
    }
    if (f && cell >= 0) f(ctx, s, cell, s->len);
    return total;
}

long rt_text_width(Str *s)
{
    return tw_walk(s, 0, 0);
}

static void tw_push(void *ctx, Str *s, long start, long end)
{
    list_push(*(List **)ctx, (long)str_new(s->data + start, end - start));
}

/* Spec 114: __text_cells(s), the cells of s in order (joined, they are s). */
List *rt_text_cells(Str *s)
{
    List *l = list_new(4);
    GC_ROOT(&s);
    GC_ROOT(&l);
    tw_walk(s, tw_push, &l);
    GC_UNROOT(2);
    return l;
}

/* Spec 114: __text_letter(c), whether code point c is a letter (general category L). */
long rt_text_letter(long c)
{
    return c >= 0 && c <= 0x10FFFF && in_ranges(tw_letter, tw_letter_n, (unsigned)c);
}
