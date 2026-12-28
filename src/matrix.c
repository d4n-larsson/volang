/* Spec 115: std.matrix's kernels, behind the std-only intrinsic __matrix(op, a, b) (plan R1).
 *
 * a and b are a Matrix record, a list[float], a list[list[float]] or an int, by op; std/matrix.vo
 * declares the public types and checks every shape with a `requires` (R3). This file checks again in
 * O(1) before it touches memory (R4): a failure here is a bug in std/matrix.vo, R0007.
 *
 * A Matrix is a record { rows, cols, data } laid out in declaration order (src/compile.c, the
 * OPC_SET_FIELD of N_NEW_RECORD stores field i at fields[i]); std/matrix.vo says so beside the record.
 * A list[float] holds its doubles unboxed in List.data, so the loops read it in place.
 *
 * Every result is defined to the bit (R5): sums start at 0.0 and add in increasing index order, each
 * operation a separate double operation (no contraction: -ffp-contract=off), so a plain-vo version
 * of each kernel gives the same bits (tests/cases/library/matrix_reference.vo).
 *
 * Memory (R6): the collector does not move objects, so a double * into a rooted list stays valid.
 * Each op roots its arguments, allocates everything first, then loops without allocating, charging
 * the --timeout budget (POLL) per inner loop; scratch space is ordinary lists, counted against
 * --max-memory and left to the collector when a call ends early. */
#include "vo.h"

/* R5 allows the compiler to vectorize a loop whose iterations are independent sums (matmul's and the
 * eliminations' inner j loops): each lane does the same operations in the same order as the scalar
 * loop, so the bits do not change; -ffp-contract=off still forbids contraction and nothing here allows
 * reassociation. -O2 does not vectorize, so this file asks for it. */
#pragma GCC optimize("tree-vectorize")

enum {
    MX_FILL = 1, /* fill(rows, cols): zeros */
    MX_EYE,      /* eye(n): the identity */
    MX_FLATTEN,  /* flatten(rows: list[list[float]]): result[list[float]], ragged: */
    MX_TRANSPOSE,
    MX_MATMUL,
    MX_MAT_VEC,
    MX_DOT,    /* float */
    MX_NORM,   /* float */
    MX_SCORES, /* scores(m, q): list[float], cosine per row */
    MX_TOP,    /* top(scores, k): list[int], the order of R5 */
    MX_SOLVE,  /* result[list[float]] */
    MX_LSQ,    /* least_squares: result[list[float]] */
};

#define D(list) ((double *)(list)->data)

static long mx_bits(double d)
{
    Bits b = {.d = d};
    return b.i;
}

static int mx_finite(double d)
{
    Bits b = {.d = d};
    return (b.i & 0x7FF0000000000000L) != 0x7FF0000000000000L;
}

static void mx_bug(Node *call) NORETURN;
static void mx_bug(Node *call)
{
    rt_raise_c("R0007", "Internal: std.matrix wrapper passed an invalid argument.", call);
}

/* R4: the data of a valid Matrix, with its sizes. */
static List *mat_data(long m, long *rows, long *cols, Node *call)
{
    if (!m) mx_bug(call);
    Record *r = (Record *)m;
    long n;
    *rows = r->fields[0].i;
    *cols = r->fields[1].i;
    List *data = r->fields[2].p;
    if (*rows < 0 || *cols < 0 || __builtin_mul_overflow(*rows, *cols, &n) || !data || data->len != n) mx_bug(call);
    return data;
}

/* A new list of n doubles, all 0.0. */
static List *floats(long n)
{
    List *l = list_new(n);
    for (long i = 0; i < n; i++) l->data[i].i = 0;
    l->len = n;
    return l;
}

/* err(tmpl with $1..$3 as the numbers a, b, c; n of them), every string rooted while the next allocates. */
static Variant *mx_err(char *tmpl, int n, long a, long b, long c)
{
    Str *s1 = 0, *s2 = 0, *s3 = 0, *text = 0;
    GC_ROOT(&s1);
    GC_ROOT(&s2);
    GC_ROOT(&s3);
    GC_ROOT(&text);
    s1 = int_to_str(a);
    if (n > 1) s2 = int_to_str(b);
    if (n > 2) s3 = int_to_str(c);
    text = msg(tmpl, s1, s2, s3);
    Variant *r = make_result(1, (long)text);
    GC_UNROOT(4);
    return r;
}

/* ok(l), l rooted while the result is allocated. */
static long mx_ok(List *l)
{
    GC_ROOT(&l);
    Variant *r = make_result(0, (long)l);
    GC_UNROOT(1);
    return (long)r;
}

static double dot_of(double *x, double *y, long n)
{
    double s = 0.0;
    for (long k = 0; k < n; k++) s = s + x[k] * y[k];
    return s;
}

static long mx_fill(long rows, long cols, Node *call)
{
    long n;
    if (rows < 0 || cols < 0 || __builtin_mul_overflow(rows, cols, &n)) mx_bug(call);
    return (long)floats(n);
}

static long mx_eye(long n, Node *call)
{
    long nn;
    if (n < 0 || __builtin_mul_overflow(n, n, &nn)) mx_bug(call);
    List *l = floats(nn);
    for (long i = 0; i < n; i++) D(l)[i * n + i] = 1.0;
    return (long)l;
}

static long mx_flatten(List *rows, Node *call)
{
    if (!rows) mx_bug(call);
    for (long i = 0; i < rows->len; i++)
        if (!rows->data[i].p) mx_bug(call);
    long n = rows->len, cols = n ? ((List *)rows->data[0].p)->len : 0, total;
    for (long i = 0; i < n; i++) {
        long len = ((List *)rows->data[i].p)->len;
        if (len != cols) return (long)mx_err("ragged: row $1 has $2 values, row 0 has $3", 3, i, len, cols);
    }
    if (__builtin_mul_overflow(n, cols, &total)) return (long)make_err("ragged: too many values");
    GC_ROOT(&rows);
    List *out = floats(total);
    GC_UNROOT(1);
    for (long i = 0; i < n; i++) {
        List *r = rows->data[i].p;
        for (long j = 0; j < cols; j++) out->data[i * cols + j] = r->data[j];
        POLL(cols);
    }
    return mx_ok(out);
}

static long mx_transpose(long m, Node *call)
{
    long rows, cols;
    List *a = mat_data(m, &rows, &cols, call);
    GC_ROOT(&a);
    List *out = floats(rows * cols);
    GC_UNROOT(1);
    if (!cols) return (long)out; /* (the rows may be any number) */
    for (long i = 0; i < rows; i++) {
        for (long j = 0; j < cols; j++) out->data[j * rows + i] = a->data[i * cols + j];
        POLL(cols);
    }
    return (long)out;
}

/* ponytail: plain loops, about 5-20x slower than tuned BLAS on large matrices; cache blocking that
 * keeps R5's per-element order (each c[i][j] summed in k order from 0.0) is the upgrade. */
static long mx_matmul(long ma, long mb, Node *call)
{
    long n, inner, inner2, p, size;
    List *a = mat_data(ma, &n, &inner, call), *b = mat_data(mb, &inner2, &p, call);
    if (inner != inner2 || __builtin_mul_overflow(n, p, &size)) mx_bug(call);
    GC_ROOT(&a);
    GC_ROOT(&b);
    List *c = floats(size);
    GC_UNROOT(2);
    if (!inner || !p) return (long)c;
    double *x = D(a), *y = D(b), *z = D(c);
    for (long i = 0; i < n; i++)
        for (long k = 0; k < inner; k++) {
            double aik = x[i * inner + k];
            double *brow = y + k * p, *crow = z + i * p;
            for (long j = 0; j < p; j++) crow[j] = crow[j] + aik * brow[j];
            POLL(p + 1);
        }
    return (long)c;
}

static long mx_mat_vec(long m, List *v, Node *call)
{
    long rows, cols;
    List *a = mat_data(m, &rows, &cols, call);
    if (!v || v->len != cols) mx_bug(call);
    GC_ROOT(&a);
    GC_ROOT(&v);
    List *y = floats(rows);
    GC_UNROOT(2);
    for (long i = 0; i < rows; i++) {
        D(y)[i] = dot_of(D(a) + i * cols, D(v), cols);
        POLL(cols + 1);
    }
    return (long)y;
}

static long mx_dot(List *x, List *y, Node *call)
{
    if (!x || !y || x->len != y->len) mx_bug(call);
    POLL(x->len);
    return mx_bits(dot_of(D(x), D(y), x->len));
}

static long mx_norm(List *x)
{
    POLL(x->len);
    return mx_bits(__builtin_sqrt(dot_of(D(x), D(x), x->len)));
}

static long mx_scores(long m, List *q, Node *call)
{
    long rows, cols;
    List *a = mat_data(m, &rows, &cols, call);
    if (!q || q->len != cols) mx_bug(call);
    GC_ROOT(&a);
    GC_ROOT(&q);
    List *s = floats(rows);
    GC_UNROOT(2);
    double *A = D(a), *S = D(s), *Q = D(q), nq = __builtin_sqrt(dot_of(Q, Q, cols));
    long i = 0;
    /* R5's option for speed: four rows at a time, each row's dot(r, q) and dot(r, r) in the same pass. Every
       one of the eight sums still starts at 0.0 and adds its terms in k order, so the bits are those of
       the one-row loop below. */
    for (; i + 4 <= rows; i += 4) {
        double *r0 = A + i * cols, *r1 = r0 + cols, *r2 = r1 + cols, *r3 = r2 + cols;
        double d0 = 0.0, d1 = 0.0, d2 = 0.0, d3 = 0.0, s0 = 0.0, s1 = 0.0, s2 = 0.0, s3 = 0.0;
        for (long k = 0; k < cols; k++) {
            double qk = Q[k], x0 = r0[k], x1 = r1[k], x2 = r2[k], x3 = r3[k];
            d0 = d0 + x0 * qk;
            s0 = s0 + x0 * x0;
            d1 = d1 + x1 * qk;
            s1 = s1 + x1 * x1;
            d2 = d2 + x2 * qk;
            s2 = s2 + x2 * x2;
            d3 = d3 + x3 * qk;
            s3 = s3 + x3 * x3;
        }
        double d[4] = {d0, d1, d2, d3}, n[4] = {__builtin_sqrt(s0), __builtin_sqrt(s1), __builtin_sqrt(s2), __builtin_sqrt(s3)};
        for (int t = 0; t < 4; t++) S[i + t] = (n[t] == 0.0 || nq == 0.0) ? 0.0 : d[t] / (n[t] * nq);
        POLL(8 * cols + 4);
    }
    for (; i < rows; i++) {
        double *r = A + i * cols;
        double d = dot_of(r, Q, cols);
        double nr = __builtin_sqrt(dot_of(r, r, cols));
        S[i] = (nr == 0.0 || nq == 0.0) ? 0.0 : d / (nr * nq);
        POLL(2 * cols + 1);
    }
    return (long)s;
}

/* R5: whether row i comes before row j: NaN after every number, then by score, highest first, then
 * the lower row (0.0 and -0.0 are equal). A total order, so the result does not depend on the heap. */
static int mx_before(double *s, long i, long j)
{
    int ni = s[i] != s[i], nj = s[j] != s[j];
    if (ni != nj) return nj;
    if (!ni && s[i] != s[j]) return s[i] > s[j];
    return i < j;
}

/* Sifts heap[at] down a heap of n rows whose top is the row that comes last. */
static void mx_sift(long *heap, long n, long at, double *s)
{
    for (;;) {
        long l = 2 * at + 1, r = l + 1, worst = at;
        if (l < n && mx_before(s, heap[worst], heap[l])) worst = l;
        if (r < n && mx_before(s, heap[worst], heap[r])) worst = r;
        if (worst == at) return;
        long t = heap[at];
        heap[at] = heap[worst];
        heap[worst] = t;
        at = worst;
    }
}

static long mx_top(List *scores, long k, Node *call)
{
    if (!scores || k < 0) mx_bug(call);
    long n = scores->len, kk = k < n ? k : n;
    GC_ROOT(&scores);
    List *out = list_new(kk);
    GC_UNROOT(1);
    long *heap = (long *)out->data;
    double *s = D(scores);
    long size = 0;
    for (long i = 0; i < n && kk > 0; i++) {
        if (size < kk) { /* grow: put it at the end, then rebuild once full */
            heap[size++] = i;
            if (size == kk)
                for (long at = kk / 2 - 1; at >= 0; at--) mx_sift(heap, kk, at, s);
        } else if (mx_before(s, i, heap[0])) {
            heap[0] = i;
            mx_sift(heap, kk, 0, s);
        }
        if ((i & 1023) == 1023) POLL(1024);
    }
    /* heap sort: the row that comes last moves to the end each time, so the list ends best-first */
    for (long end = kk - 1; end > 0; end--) {
        long t = heap[0];
        heap[0] = heap[end];
        heap[end] = t;
        mx_sift(heap, end, 0, s);
    }
    out->len = kk;
    return (long)out;
}

/* err("not_finite: ...") for the first NaN or infinity of a (na values, cols per row) or b, or 0; nothing
 * is allocated before an err, so a and b need no roots here. */
static Variant *mx_not_finite(double *a, long na, long cols, double *b, long nb)
{
    for (long i = 0; i < na; i++) {
        if (cols > 0 && i % cols == 0) POLL(cols);
        if (!mx_finite(a[i]))
            return mx_err("not_finite: a holds NaN or an infinity at row $1, column $2", 2, i / cols, i % cols, 0);
    }
    POLL(nb);
    for (long i = 0; i < nb; i++)
        if (!mx_finite(b[i]))
            return mx_err("not_finite: b holds NaN or an infinity at index $1", 1, i, 0, 0);
    return 0;
}

static long mx_solve(long ma, List *vb, Node *call)
{
    long n, cols;
    List *src = mat_data(ma, &n, &cols, call);
    if (cols != n || !vb || vb->len != n) mx_bug(call);
    Variant *bad = mx_not_finite(D(src), n * n, n, D(vb), n); /* before any allocation */
    if (bad) return (long)bad;
    List *a = 0, *b = 0, *x = 0;
    GC_ROOT(&src);
    GC_ROOT(&vb);
    GC_ROOT(&a);
    GC_ROOT(&b);
    GC_ROOT(&x);
    a = floats(n * n);
    b = floats(n);
    x = floats(n);
    GC_UNROOT(5);
    for (long i = 0; i < n; i++) {
        for (long j = 0; j < n; j++) a->data[i * n + j] = src->data[i * n + j];
        POLL(n);
    }
    for (long i = 0; i < n; i++) b->data[i] = vb->data[i];
    double *A = D(a), *B = D(b), *X = D(x);
    for (long c = 0; c < n; c++) {
        long p = c;
        double big = __builtin_fabs(A[c * n + c]);
        for (long r = c + 1; r < n; r++)
            if (__builtin_fabs(A[r * n + c]) > big) big = __builtin_fabs(A[r * n + c]), p = r;
        if (A[p * n + c] == 0.0)
            return (long)mx_err("singular: column $1 has no non-zero pivot", 1, c, 0, 0);
        if (p != c) {
            for (long j = 0; j < n; j++) {
                double t = A[p * n + j];
                A[p * n + j] = A[c * n + j];
                A[c * n + j] = t;
            }
            double t = B[p];
            B[p] = B[c];
            B[c] = t;
        }
        for (long r = c + 1; r < n; r++) {
            double f = A[r * n + c] / A[c * n + c];
            double *__restrict__ to = A + r * n; /* rows r and c never overlap */
            const double *__restrict__ from = A + c * n;
            for (long j = c + 1; j < n; j++) to[j] = to[j] - f * from[j];
            B[r] = B[r] - f * B[c];
            POLL(n - c);
        }
    }
    for (long i = n - 1; i >= 0; i--) {
        double s = B[i];
        for (long j = i + 1; j < n; j++) s = s - A[i * n + j] * X[j];
        X[i] = s / A[i * n + i];
        POLL(n - i);
    }
    return mx_ok(x);
}

static long mx_lsq(long ma, List *vb, Node *call)
{
    long m, n;
    List *src = mat_data(ma, &m, &n, call);
    if (m < n || !vb || vb->len != m) mx_bug(call);
    Variant *bad = mx_not_finite(D(src), m * n, n, D(vb), m); /* before any allocation */
    if (bad) return (long)bad;
    List *a = 0, *b = 0, *v = 0, *x = 0;
    GC_ROOT(&src);
    GC_ROOT(&vb);
    GC_ROOT(&a);
    GC_ROOT(&b);
    GC_ROOT(&v);
    GC_ROOT(&x);
    a = floats(m * n);
    b = floats(m);
    v = floats(m);
    x = floats(n);
    GC_UNROOT(6);
    for (long i = 0; i < m; i++) {
        for (long j = 0; j < n; j++) a->data[i * n + j] = src->data[i * n + j];
        POLL(n + 1);
    }
    for (long i = 0; i < m; i++) b->data[i] = vb->data[i];
    double *A = D(a), *B = D(b), *V = D(v), *X = D(x);
    for (long k = 0; k < n; k++) {
        double s = 0.0;
        for (long i = k; i < m; i++) s = s + A[i * n + k] * A[i * n + k];
        if (s == 0.0)
            return (long)mx_err("rank_deficient: column $1 is zero below the diagonal", 1, k, 0, 0);
        double alpha = __builtin_sqrt(s);
        if (A[k * n + k] >= 0.0) alpha = -alpha;
        long len = m - k;
        V[0] = A[k * n + k] - alpha;
        for (long i = 1; i < len; i++) V[i] = A[(k + i) * n + k];
        double vv = 0.0;
        for (long i = 0; i < len; i++) vv = vv + V[i] * V[i];
        for (long j = k + 1; j <= n; j++) { /* the columns right of k, then b as column n */
            double *col = j < n ? A + k * n + j : B + k;
            long stride = j < n ? n : 1;
            double t = 0.0;
            for (long i = 0; i < len; i++) t = t + V[i] * col[i * stride];
            double f = (2.0 * t) / vv;
            for (long i = 0; i < len; i++) col[i * stride] = col[i * stride] - f * V[i];
            POLL(2 * len);
        }
        A[k * n + k] = alpha;
    }
    for (long i = n - 1; i >= 0; i--) {
        double s = B[i];
        for (long j = i + 1; j < n; j++) s = s - A[i * n + j] * X[j];
        X[i] = s / A[i * n + i];
        POLL(n - i);
    }
    return mx_ok(x);
}

long matrix_op(long op, long a, long b, Node *call)
{
    switch (op) {
    case MX_FILL: return mx_fill(a, b, call);
    case MX_EYE: return mx_eye(a, call);
    case MX_FLATTEN: return mx_flatten((List *)a, call);
    case MX_TRANSPOSE: return mx_transpose(a, call);
    case MX_MATMUL: return mx_matmul(a, b, call);
    case MX_MAT_VEC: return mx_mat_vec(a, (List *)b, call);
    case MX_DOT: return mx_dot((List *)a, (List *)b, call);
    case MX_NORM: return mx_norm((List *)a);
    case MX_SCORES: return mx_scores(a, (List *)b, call);
    case MX_TOP: return mx_top((List *)a, b, call);
    case MX_SOLVE: return mx_solve(a, (List *)b, call);
    case MX_LSQ: return mx_lsq(a, (List *)b, call);
    default: rt_raise_c("R0007", "Unknown matrix operation.", call);
    }
}
