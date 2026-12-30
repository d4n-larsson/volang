/* Spec 144: the x86-64 encoder (src/native.h says what each function emits). Checked against the
 * assembler, form by form, by tests/native.py (tests/native/encoder_x86_64.c). */
#include "native.h"

#if VO_NATIVE && defined(__x86_64__)
enum { AX, CX, DX, BX, SP, BP, SI, DI, R8, R9, R10, R11, R12, R13, R14, R15 };
const unsigned char nx_slot_regs[NX_REGS] = {SI, DI, R8, R9, R10, R11, R12, R13, BP};
unsigned char *nx_p;

/* The lowest n bytes of v, at most 8. (Writes all 8, for speed: what follows is written later.) */
static void le(unsigned long v, int n)
{
    __builtin_memcpy(nx_p, &v, 8);
    nx_p += n;
}

static void b1(int x)
{
    le((unsigned long)x, 1);
}

static void b2(int x, int y)
{
    le((unsigned long)(x | y << 8), 2);
}

static void b3(int x, int y, int z)
{
    le((unsigned long)(x | y << 8 | z << 16), 3);
}

static int is8(long v)
{
    return v >= -128 && v < 128;
}

/* ---- operands: r is the register field, b the register or base ---- */
static void rex(int r, int b)
{
    b1(0x48 | (r >> 3) << 2 | b >> 3);
}

/* [b + off]. A base of rsp or r12 needs a second byte; one of rbp or r13 needs an offset, which is always
 * there. */
static void mem(int r, int b, long off)
{
    b1((is8(off) ? 0x40 : 0x80) | (r & 7) << 3 | (b & 7));
    if ((b & 7) == SP) b1(0x24);
    le((unsigned long)off, is8(off) ? 1 : 4);
}

static void rr(int op, int r, int b)
{
    rex(r, b);
    b2(op, 0xC0 | (r & 7) << 3 | (b & 7));
}

static void rm(int op, int r, int b, long off)
{
    rex(r, b);
    b1(op);
    mem(r, b, off);
}

/* [b + i * 8] */
static void rx(int op, int r, int b, int i)
{
    b2(0x48 | (r >> 3) << 2 | (i >> 3) << 1 | b >> 3, op);
    b2(0x44 | (r & 7) << 3, 0xC0 | (i & 7) << 3 | (b & 7));
    b1(0);
}

/* [global]: a 32-bit address (vo is linked at a fixed address, -fno-pie, so its globals lie below 2 GiB) */
static void rg(int op, int r, const void *global)
{
    rex(r, 0);
    b3(op, 0x04 | (r & 7) << 3, 0x25);
    le((unsigned long)global, 4);
}

/* the group of add, and, sub, xor and cmp with a constant */
static void ri(int ext, int r, int v)
{
    rex(0, r);
    b2(is8(v) ? 0x83 : 0x81, 0xC0 | ext << 3 | (r & 7));
    le((unsigned long)v, is8(v) ? 1 : 4);
}

/* ---- moves ---- */
void nx_mov(int d, int s)
{
    if (d != s) rr(0x8B, d, s);
}

void nx_imm(int d, long v)
{
    if (!v) { /* xor d, d */
        if (d > 7) b1(0x45);
        b2(0x31, 0xC0 | (d & 7) * 9);
    } else if (v > 0 && v <= 0xFFFFFFFFL) { /* the upper half becomes 0 */
        if (d > 7) b1(0x41);
        b1(0xB8 | (d & 7));
        le((unsigned long)v, 4);
    } else if (v == (int)v) {
        rex(0, d);
        b2(0xC7, 0xC0 | (d & 7));
        le((unsigned long)v, 4);
    } else {
        rex(0, d);
        b1(0xB8 | (d & 7));
        le((unsigned long)v, 8);
    }
}

void nx_ld(int d, int b, long off)
{
    rm(0x8B, d, b, off);
}

void nx_st(int s, int b, long off)
{
    rm(0x89, s, b, off);
}

void nx_sti(int b, long off, int v)
{
    rm(0xC7, 0, b, off);
    le((unsigned long)v, 4);
}

void nx_ld32(int d, int b, long off)
{
    if (d > 7 || b > 7) b1(0x40 | (d >> 3) << 2 | b >> 3);
    b1(0x8B);
    mem(d, b, off);
}

void nx_ldb(int d, int b, long off)
{
    if (d > 7 || b > 7) b1(0x40 | (d >> 3) << 2 | b >> 3);
    b2(0x0F, 0xB6);
    mem(d, b, off);
}

void nx_lda(int d, int b, int i)
{
    rx(0x8B, d, b, i);
}

void nx_sta(int s, int b, int i)
{
    rx(0x89, s, b, i);
}

void nx_lea(int d, int b, long off)
{
    rm(0x8D, d, b, off);
}

void nx_ldg(int d, const void *global)
{
    rg(0x8B, d, global);
}

void nx_stg(int s, const void *global)
{
    rg(0x89, s, global);
}

/* ---- arithmetic ---- */
#define OVERFLOW 0
int nx_add(int d, int s)
{
    rr(0x03, d, s);
    return OVERFLOW;
}

int nx_sub(int d, int s)
{
    rr(0x2B, d, s);
    return OVERFLOW;
}

int nx_mul(int d, int s)
{
    rex(d, s);
    b3(0x0F, 0xAF, 0xC0 | (d & 7) << 3 | (s & 7));
    return OVERFLOW;
}

int nx_addi(int d, int v)
{
    ri(0, d, v);
    return OVERFLOW;
}

int nx_subi(int d, int v)
{
    ri(5, d, v);
    return OVERFLOW;
}

int nx_muli(int d, int s, int v)
{
    rr(0x69, d, s);
    le((unsigned long)v, 4);
    return OVERFLOW;
}

int nx_neg(int d)
{
    rr(0xF7, 3, d);
    return OVERFLOW;
}

void nx_xori(int d, int v)
{
    ri(6, d, v);
}

void nx_shri(int d, int n)
{
    rr(0xC1, 5, d);
    b1(n);
}

void nx_sari(int d, int n)
{
    rr(0xC1, 7, d);
    b1(n);
}

void nx_flip(int d) /* btc d, 63 */
{
    rex(0, d);
    b3(0x0F, 0xBA, 0xF8 | (d & 7));
    b1(63);
}

void nx_mulh(void)
{
    rr(0xF7, 5, CX); /* imul rcx */
}

void nx_div(void)
{
    /* both from 0 to 2^31: the short division, several times faster on older processors */
    nx_mov(DX, AX);
    rr(0x0B, DX, CX);
    nx_shri(DX, 31);
    unsigned char *wide = nx_jcc(NX_NE);
    nx_imm(DX, 0);
    b2(0xF7, 0xF1); /* div ecx */
    unsigned char *done = nx_jmp();
    nx_patch(wide, nx_p);
    b2(0x48, 0x99);  /* cqo */
    rr(0xF7, 7, CX); /* idiv rcx */
    nx_patch(done, nx_p);
}

/* ---- comparisons ---- */
void nx_cmp(int a, int b)
{
    rr(0x3B, a, b);
}

void nx_cmpi(int a, int v)
{
    ri(7, a, v);
}

void nx_test(int a)
{
    rr(0x85, a, a);
}

void nx_set(int d, int cond) /* setcc, then movzx; d is one of T0, T1 and T2 */
{
    b3(0x0F, 0x90 | cond, 0xC0 | d);
    b3(0x0F, 0xB6, 0xC0 | d * 9);
}

static void sse(int prefix, int op, long off) /* xmm0 and [slots + off] */
{
    b3(prefix, 0x0F, op);
    mem(0, SLOTS, off);
}

void nx_float(int op, long d, long a, long b)
{
    static const unsigned char ops[] = {0x58, 0x5C, 0x59, 0x5E};
    sse(0xF2, 0x10, a);
    sse(0xF2, ops[op], b);
    sse(0xF2, 0x11, d);
}

int nx_fless(long a, long b, int or_equal)
{
    sse(0xF2, 0x10, b);
    sse(0x66, 0x2E, a);        /* ucomisd: b with a, where a NaN reads as below */
    return or_equal ? 3 : 7; /* above or equal, above */
}

/* ---- jumps and calls ---- */
unsigned char *nx_jcc(int cond)
{
    b2(0x0F, 0x80 | cond);
    le(0, 4);
    return nx_p - 4;
}

unsigned char *nx_jmp(void)
{
    b1(0xE9);
    le(0, 4);
    return nx_p - 4;
}

void nx_patch(unsigned char *at, const unsigned char *to)
{
    int distance = (int)(to - at - 4);
    __builtin_memcpy(at, &distance, 4);
}

unsigned char *nx_step(void)
{
    rr(0xFF, 0, R15);        /* inc r15 */
    b2(0x66, 0x45);          /* test r15w, r15w */
    b2(0x85, 0xFF);
    return nx_jcc(NX_EQ);
}

void nx_callm(int b, long off)
{
    if (b > 7) b1(0x41);
    b1(0xFF);
    mem(2, b, off);
}

void nx_callr(int r)
{
    if (r > 7) b1(0x41);
    b2(0xFF, 0xD0 | (r & 7));
}

void nx_ret(void)
{
    b1(0xC3);
}

void nx_helper(const void *fn, const void *pc)
{
    nx_mov(R14, SP); /* native calls leave rsp at any multiple of 8; C wants 16 */
    ri(4, SP, -16);
    nx_imm(DI, (long)pc);
    nx_mov(SI, SLOTS);
    nx_imm(AX, (long)fn);
    nx_callr(AX);
    nx_mov(SP, R14);
}

unsigned char *nx_entry(int header)
{
    static const unsigned char push[] = {0x55, 0x53, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};
    static const unsigned char pop[] = {0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5B, 0x5D};
    for (int i = 0; i < 10; i++) b1(push[i]);
    nx_stg(SP, &nx_sp);
    nx_mov(SLOTS, SI);
    nx_ldg(STEPS, &steps);
    nx_callr(DI);
    nx_mov(DX, AX); /* the frame returned: NativeOut is in rax and rdx */
    nx_imm(AX, 0);
    unsigned char *out = nx_p;
    nx_stg(STEPS, &steps);
    nx_lea(CX, SLOTS, -header);
    nx_stg(CX, &cur_frame);
    nx_ldg(SP, &nx_sp);
    for (int i = 0; i < 10; i++) b1(pop[i]);
    nx_ret();
    return out;
}
#endif
