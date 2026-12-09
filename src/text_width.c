/* Spec 088: std.text.display_width, the columns a text takes in a terminal (research R5). Per code
 * point from the generated tables (src/text_width_table.c, Unicode 16): zero width, else 2 when wide,
 * else 1. Sequences: after a zero-width joiner an Extended_Pictographic code point joins the previous
 * cell (0); VS16 makes a 1-column Emoji 2; VS15 makes a 2-column one 1. Regional indicators count 1
 * each, so a flag is 2. Every str is UTF-8, so decoding cannot fail. */
#include "vo.h"

extern const unsigned tw_zero[], tw_wide[], tw_emoji[], tw_pict[];
extern const long tw_zero_n, tw_wide_n, tw_emoji_n, tw_pict_n;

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

long rt_text_width(Str *s)
{
    long total = 0;
    int after_zwj = 0, prev_width = 0, prev_emoji = 0;
    for (long i = 0; i < s->len;) {
        unsigned char b = (unsigned char)s->data[i];
        unsigned c;
        int n = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
        c = n == 1 ? b : n == 2 ? b & 0x1F : n == 3 ? b & 0x0F : b & 0x07;
        for (int k = 1; k < n && i + k < s->len; k++) c = c << 6 | ((unsigned char)s->data[i + k] & 0x3F);
        i += n;
        if (c == 0xFE0F) { /* VS16: emoji presentation */
            if (prev_emoji && prev_width == 1) total++, prev_width = 2;
            continue;
        }
        if (c == 0xFE0E) { /* VS15: text presentation */
            if (prev_emoji && prev_width == 2) total--, prev_width = 1;
            continue;
        }
        if (c == 0x200D) {
            after_zwj = 1;
            continue;
        }
        if (after_zwj && in_ranges(tw_pict, tw_pict_n, c)) { /* joined into the previous cell */
            after_zwj = 0;
            continue;
        }
        after_zwj = 0;
        if (in_ranges(tw_zero, tw_zero_n, c)) continue; /* (marks keep the previous cell's state) */
        int w = in_ranges(tw_wide, tw_wide_n, c) ? 2 : 1;
        total += w;
        prev_width = w;
        prev_emoji = in_ranges(tw_emoji, tw_emoji_n, c);
    }
    return total;
}
