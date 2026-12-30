/* Spec 151: std.bytes' to_gzip, a gzip (RFC 1952) member of DEFLATE data (RFC 1951). Its reader is inflate.c.
 * Matches are found much as gzip -6 finds them (hash chains, a match given up when the next byte has a longer
 * one), but have at least 4 bytes, not 3: on text that is as small and takes half the time. Each block has
 * the cheapest of its three forms: stored, the fixed codes, or codes of its own.
 * The same bytes give the same result on every platform: nothing but the input decides, and every
 * order that sorting leaves open is settled by the symbol's number. */
#include "vo.h"

#define WINDOW 32768
#define TOKENS 16384 /* a block's: more would share one set of codes among too different data */
#define CHAIN 64     /* places tried for a match; a quarter when the byte before had one of GOOD */
#define GOOD 8
#define LAZY 16  /* a match this long is taken without trying the next byte */
#define NICE 128 /* and one this long without trying older places */
#define LITS 286
#define DISTS 30

typedef struct Df {
    const uint8_t *in;
    long n;
    uint8_t *out;
    long at;
    uint64_t bits;
    int nbits;
    /* Places by the hash of their 4 bytes, the latest first, cut to 32 bits: a wrong one does no harm, since the
     * bytes are compared and the distance must grow. */
    uint32_t head[WINDOW], before[WINDOW];
    uint32_t tokens[TOKENS]; /* a literal, or length << 16 | distance */
    long ntokens, from;      /* the block's first byte */
    long lit[LITS], dist[DISTS]; /* how often each symbol is used */
} Df;

static void put(Df *d, uint32_t v, int n) /* n <= 16 */
{
    d->bits |= (uint64_t)v << d->nbits;
    d->nbits += n;
    while (d->nbits >= 8) {
        d->out[d->at++] = (uint8_t)d->bits;
        d->bits >>= 8;
        d->nbits -= 8;
    }
}

/* The symbol of a length (3 to 258) or distance (1 to 32768), and its extra bits. */
static int length_symbol(int len, int *extra)
{
    int v = len - 3;
    *extra = 0;
    if (v < 8) return 257 + v;
    if (len == 258) return 285;
    int k = 31 - __builtin_clz((unsigned)v);
    *extra = k - 2;
    return 257 + 4 * (k - 1) + ((v >> (k - 2)) & 3);
}

static int distance_symbol(int distance, int *extra)
{
    int v = distance - 1;
    *extra = 0;
    if (v < 4) return v;
    int k = 31 - __builtin_clz((unsigned)v);
    *extra = k - 1;
    return 2 * k + ((v >> (k - 1)) & 1);
}

/* Code lengths of at most max bits for n symbols used freq times; 0 for one that is not used. */
static void code_lengths(const long *freq, int n, int max, uint8_t *len)
{
    int order[LITS], parent[2 * LITS], used = 0, count[2 * LITS] = {0};
    long weight[2 * LITS];
    for (int i = 0; i < n; i++) {
        len[i] = 0;
        long f = freq[i];
        int at = used;
        if (!f) continue;
        for (; at && weight[at - 1] > f; at--) weight[at] = weight[at - 1], order[at] = order[at - 1];
        weight[at] = f;
        order[at] = i;
        used++;
    }
    if (used < 2) { /* a code needs two symbols to be complete: the first one or two stand in */
        int only = used ? order[0] : 0;
        len[only] = 1;
        len[only ? 0 : 1] = 1;
        return;
    }
    int leaf = 0, node = used, end = used;
    for (; end < 2 * used - 1; end++) { /* join the two lightest; the joined ones come in order of weight */
        weight[end] = 0;
        for (int k = 0; k < 2; k++) {
            int pick = leaf < used && (node >= end || weight[leaf] <= weight[node]) ? leaf++ : node++;
            weight[end] += weight[pick];
            parent[pick] = end;
        }
    }
    int depth[2 * LITS];
    depth[end - 1] = 0;
    for (int i = end - 2; i >= 0; i--) {
        depth[i] = depth[parent[i]] + 1;
        if (i < used) count[depth[i] < max ? depth[i] : max]++;
    }
    /* Shortened codes take too much room: lengthen the longest of the others until all fit. */
    long room = 0;
    for (int i = 1; i <= max; i++) room += (long)count[i] << (max - i);
    for (; room > 1L << max; room--) {
        int i = max - 1;
        while (!count[i]) i--;
        count[max]--;
        count[i]--;
        count[i + 1] += 2;
    }
    for (int i = max, at = 0; i > 0; i--)
        for (int k = 0; k < count[i]; k++) len[order[at++]] = (uint8_t)i;
}

/* The codes that go with the lengths, their first bit lowest, as they are written. */
static void codes_of(const uint8_t *len, int n, uint16_t *code)
{
    int next[17] = {0}, count[17] = {0};
    for (int i = 0; i < n; i++) count[len[i]]++;
    count[0] = 0;
    for (int i = 1; i <= 16; i++) next[i] = (next[i - 1] + count[i - 1]) << 1;
    for (int i = 0; i < n; i++) {
        int v = next[len[i]]++, r = 0;
        for (int k = 0; k < len[i]; k++) r = r << 1 | ((v >> k) & 1);
        code[i] = (uint16_t)r;
    }
}

/* The code lengths written in the block's head: 16 repeats the one before, 17 and 18 are runs of 0. Gives the
 * number of items, each symbol | extra << 8. */
static int packed_lengths(const uint8_t *len, int n, uint16_t *item)
{
    int k = 0;
    for (int i = 0; i < n;) {
        int run = 1;
        while (i + run < n && len[i + run] == len[i]) run++;
        i += run;
        int v = len[i - 1];
        if (v) item[k++] = (uint16_t)v, run--;
        while (run >= 3) {
            int most = v ? 6 : 138, take = run < most ? run : most;
            if (v) item[k++] = (uint16_t)(16 | (take - 3) << 8);
            else if (take <= 10) item[k++] = (uint16_t)(17 | (take - 3) << 8);
            else item[k++] = (uint16_t)(18 | (take - 11) << 8);
            run -= take;
        }
        while (run--) item[k++] = (uint16_t)v;
    }
    return k;
}

static int item_extra(int symbol)
{
    return symbol == 16 ? 2 : symbol == 17 ? 3 : symbol == 18 ? 7 : 0;
}

/* The block's symbols with these lengths, in bits. */
static long cost(const Df *d, const uint8_t *lit, const uint8_t *dist)
{
    long bits = 0;
    for (int i = 0; i < LITS; i++) {
        int extra = i < 265 || i == 285 ? 0 : (i - 261) / 4;
        bits += d->lit[i] * (lit[i] + extra);
    }
    for (int i = 0; i < DISTS; i++) bits += d->dist[i] * (dist[i] + (i < 4 ? 0 : i / 2 - 1));
    return bits;
}

/* Writes the block of the tokens so far: the input from `from` to `to`. */
static void block(Df *d, long to, int last)
{
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint8_t lens[LITS + DISTS], head_len[19], fixed[288], fixed_dist[DISTS];
    uint16_t item[LITS + DISTS], head_code[19], lit_code[288], dist_code[DISTS];
    long head_freq[19] = {0};
    d->lit[256]++;
    uint8_t *lit = lens, dist[DISTS];
    code_lengths(d->lit, LITS, 15, lit);
    code_lengths(d->dist, DISTS, 15, dist);
    int nlit = LITS, ndist = DISTS, nhead = 19;
    while (nlit > 257 && !lit[nlit - 1]) nlit--;
    while (ndist > 1 && !dist[ndist - 1]) ndist--;
    long own = cost(d, lit, dist) + 3 + 14;
    mem_copy((char *)lens + nlit, (char *)dist, ndist);
    int items = packed_lengths(lens, nlit + ndist, item);
    for (int i = 0; i < items; i++) head_freq[item[i] & 255]++;
    code_lengths(head_freq, 19, 7, head_len);
    while (nhead > 4 && !head_len[order[nhead - 1]]) nhead--;
    own += 3 * nhead;
    for (int i = 0; i < 19; i++) own += head_freq[i] * (head_len[i] + item_extra(i));
    for (int i = 0; i < 288; i++) fixed[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
    for (int i = 0; i < DISTS; i++) fixed_dist[i] = 5;
    long plain = cost(d, fixed, fixed_dist) + 3, size = to - d->from;
    long stored = 8 * size + (size / 65535 + 1) * 40;
    if (stored <= own && stored <= plain) {
        do {
            long part = to - d->from < 65535 ? to - d->from : 65535;
            put(d, last && d->from + part == to, 3);
            if (d->nbits) put(d, 0, 8 - d->nbits);
            put(d, (uint32_t)part, 16);
            put(d, (uint32_t)part ^ 65535, 16);
            mem_copy((char *)d->out + d->at, (char *)d->in + d->from, part);
            d->at += part;
            d->from += part;
        } while (d->from < to);
    } else {
        const uint8_t *use = lit, *use_dist = dist;
        put(d, (uint32_t)last | (own < plain ? 2 : 1) << 1, 3);
        if (own < plain) {
            put(d, (uint32_t)(nlit - 257), 5);
            put(d, (uint32_t)(ndist - 1), 5);
            put(d, (uint32_t)(nhead - 4), 4);
            for (int i = 0; i < nhead; i++) put(d, head_len[order[i]], 3);
            codes_of(head_len, 19, head_code);
            for (int i = 0; i < items; i++) {
                int s = item[i] & 255;
                put(d, head_code[s], head_len[s]);
                put(d, item[i] >> 8, item_extra(s));
            }
            codes_of(lit, nlit, lit_code);
        } else {
            use = fixed;
            use_dist = fixed_dist;
            codes_of(fixed, 288, lit_code);
        }
        codes_of(use_dist, DISTS, dist_code);
        for (long i = 0; i < d->ntokens; i++) {
            uint32_t t = d->tokens[i];
            int extra, len = (int)(t >> 16), far = (int)(t & 65535);
            if (!len) {
                put(d, lit_code[far], use[far]);
                continue;
            }
            int s = length_symbol(len, &extra);
            put(d, lit_code[s], use[s]);
            put(d, (uint32_t)(len - 3) & ((1u << extra) - 1), extra);
            s = distance_symbol(far, &extra);
            put(d, dist_code[s], use_dist[s]);
            put(d, (uint32_t)(far - 1) & ((1u << extra) - 1), extra);
        }
        put(d, lit_code[256], use[256]);
    }
    if (last && d->nbits) put(d, 0, 8 - d->nbits);
    d->from = to;
    d->ntokens = 0;
    for (int i = 0; i < LITS; i++) d->lit[i] = 0;
    for (int i = 0; i < DISTS; i++) d->dist[i] = 0;
}

/* A literal (len 0) or a match; `to` is the input it ends at. */
static void token(Df *d, int len, int v, long to)
{
    int extra;
    d->tokens[d->ntokens++] = (uint32_t)len << 16 | (uint32_t)v;
    if (len) d->lit[length_symbol(len, &extra)]++, d->dist[distance_symbol(v, &extra)]++;
    else d->lit[v]++;
    if (d->ntokens == TOKENS && to < d->n) block(d, to, 0);
}

static uint32_t hash_at(const Df *d, long i)
{
    uint32_t v;
    __builtin_memcpy(&v, d->in + i, 4);
    return v * 2654435761u >> 17;
}

static void add_place(Df *d, long i)
{
    if (i + 4 > d->n) return;
    uint32_t h = hash_at(d, i);
    d->before[i % WINDOW] = d->head[h];
    d->head[h] = (uint32_t)i;
}

/* How many bytes at p and q are the same, at most `most`. */
static int same(const uint8_t *p, const uint8_t *q, int most)
{
    int len = 0;
    for (; len + 8 <= most; len += 8) {
        uint64_t a, b;
        __builtin_memcpy(&a, p + len, 8);
        __builtin_memcpy(&b, q + len, 8);
        if (a != b) return len + (__builtin_ctzl(a ^ b) >> 3); /* (every platform of vo's is little-endian) */
    }
    while (len < most && q[len] == p[len]) len++;
    return len;
}

/* The longest match at i of more than `least` bytes, or 0; the nearest of equal ones. */
static int longest(const Df *d, long i, int least, int chain, int *distance)
{
    int most = d->n - i < 258 ? (int)(d->n - i) : 258, best = least;
    if (most <= best || most < 4) return 0;
    const uint8_t *p = d->in + i;
    uint32_t place = d->head[hash_at(d, i)], last = 0;
    for (; chain--; place = d->before[place % WINDOW]) {
        uint32_t far = (uint32_t)i - place;
        if (far <= last || far > WINDOW || far > i) break;
        last = far;
        const uint8_t *q = p - far;
        if (q[best] != p[best] || q[0] != p[0]) continue;
        int len = same(p, q, most);
        if (len <= best) continue;
        best = len;
        *distance = (int)far;
        if (len >= NICE || len == most) break;
    }
    return best > least ? best : 0;
}

/* The most bytes a gzip member of n bytes takes: every block may be stored. */
static long gzip_most(long n)
{
    return n + n / 2048 + 64;
}

/* Writes the gzip member of in to out, which has room for gzip_most(n); gives its size. d is zeroed. */
static long gzip_pack(Df *d, const char *in, long n, char *out)
{
    static char head[10] = {31, (char)139, 8, 0, 0, 0, 0, 0, 0, (char)255}; /* no flags, time or system */
    mem_copy(out, head, 10);
    d->in = (const uint8_t *)in;
    d->n = n;
    d->out = (uint8_t *)out;
    d->at = 10;
    int len = 0, far = 0, waiting = 0; /* the match at the byte before, which is not written yet */
    for (long i = 0; i < n;) {
        int now_far = 0, now = len < LAZY ? longest(d, i, len > 3 ? len : 3, len >= GOOD ? CHAIN / 4 : CHAIN, &now_far) : 0;
        add_place(d, i);
        if (len && !now) {
            long to = i - 1 + len;
            token(d, len, far, to);
            while (++i < to) add_place(d, i);
            len = waiting = 0;
            continue;
        }
        if (waiting) token(d, 0, d->in[i - 1], i);
        waiting = 1;
        len = now;
        far = now_far;
        i++;
    }
    if (waiting) token(d, 0, d->in[n - 1], n);
    block(d, n, 1);
    uint32_t crc = gzip_crc(in, n);
    for (int i = 0; i < 4; i++) out[d->at++] = (char)(crc >> 8 * i);
    for (int i = 0; i < 4; i++) out[d->at++] = (char)((uint64_t)n >> 8 * i);
    return d->at;
}

/* Spec 151: std.bytes' to_gzip. */
Str *bytes_to_gzip(Str *b, Node *call)
{
    long room = gzip_most(b->len);
    Df *d = (Df *)map_private(sizeof(Df));
    char *out = map_private(room);
    if (!d || !out) {
        unmap_private((char *)d, sizeof(Df));
        unmap_private(out, room);
        rt_raise("R0006", str_from_cstr("Out of memory: the system refused the memory for compressing."), std_user_call(call));
    }
    long n = gzip_pack(d, b->data, b->len, out); /* allocates nothing on the heap */
    unmap_private((char *)d, sizeof(Df));
    Str *s = str_new(out, n);
    unmap_private(out, room);
    return s;
}
