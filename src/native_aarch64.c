/* Spec 144: the ARM64 encoder (src/native.h says what each function emits). Checked against the assembler,
 * form by form, by tests/native.py (tests/native/encoder_aarch64.c). x16 and x17 are its own: constants and
 * offsets that don't fit in an instruction. */
#include "native.h"

#if VO_NATIVE && defined(__aarch64__)
enum { X16 = 16, X17 = 17, KEPT = 21 /* the return address, during a helper */, LR = 30, SP = 31, ZR = 31 };
const unsigned char nx_slot_regs[NX_REGS] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
unsigned char *nx_p;

static void word(unsigned long op)
{
    unsigned w = (unsigned)op;
    __builtin_memcpy(nx_p, &w, 4);
    nx_p += 4;
}

/* op d, n, m */
static void r3(unsigned long op, int d, int n, int m)
{
    word(op | (unsigned long)m << 16 | (unsigned long)n << 5 | (unsigned long)d);
}

/* ---- moves ---- */
void nx_mov(int d, int s)
{
    if (d != s) r3(0xAA000000, d, ZR, s);
}

void nx_imm(int d, long v)
{
    int zeros = 0, ones = 0, first = 1;
    for (int i = 0; i < 64; i += 16) {
        long part = v >> i & 0xFFFF;
        zeros += part == 0;
        ones += part == 0xFFFF;
    }
    long skip = ones > zeros ? 0xFFFF : 0; /* what movn or movz puts in the parts that aren't given */
    for (int i = 0; i < 64; i += 16) {
        long part = v >> i & 0xFFFF;
        if (part == skip && !(first && i == 48)) continue;
        unsigned long op = !first ? 0xF2800000 : skip ? 0x92800000 : 0xD2800000;
        word(op | (unsigned long)i << 17 | (unsigned long)(first ? part ^ skip : part) << 5 | (unsigned long)d);
        first = 0;
    }
}

/* A load or store of 2^size bytes at b + off. */
enum { STORE = 0, LOAD = 0x00400000, FLOAT = 0x04000000 };
static void mem(unsigned long op, int size, int r, int b, long off)
{
    op |= (unsigned long)size << 30;
    if (off >= 0 && !(off & ((1L << size) - 1)) && off >> size < 4096) {
        r3(op | 0x39000000 | (unsigned long)(off >> size) << 10, r, b, 0);
    } else if (off >= -256 && off < 256) {
        r3(op | 0x38000000 | (unsigned long)(off & 0x1FF) << 12, r, b, 0);
    } else {
        nx_imm(X17, off);
        r3(op | 0x38206800, r, b, X17);
    }
}

void nx_ld(int d, int b, long off)
{
    mem(LOAD, 3, d, b, off);
}

void nx_st(int s, int b, long off)
{
    mem(STORE, 3, s, b, off);
}

void nx_sti(int b, long off, int v)
{
    if (v) nx_imm(X16, v);
    mem(STORE, 3, v ? X16 : ZR, b, off);
}

void nx_ld32(int d, int b, long off)
{
    mem(LOAD, 2, d, b, off);
}

void nx_ldb(int d, int b, long off)
{
    mem(LOAD, 0, d, b, off);
}

void nx_lda(int d, int b, int i)
{
    r3(0xF8607800, d, b, i);
}

void nx_sta(int s, int b, int i)
{
    r3(0xF8207800, s, b, i);
}

/* d = a + v, setting the conditions when asked to */
enum { KEEP = 0, SET = 1 };
static void add(int set, int d, int a, long v)
{
    unsigned long op = (unsigned long)set << 29 | (v < 0 ? 0x40000000UL : 0);
    if (v < 0) v = -v;
    if (v < 4096) {
        r3(op | 0x91000000 | (unsigned long)v << 10, d, a, 0);
    } else if (!(v & 4095) && v < 1L << 24) {
        r3(op | 0x91400000 | (unsigned long)(v >> 12) << 10, d, a, 0);
    } else {
        nx_imm(X16, v);
        r3(op | 0x8B000000, d, a, X16);
    }
}

void nx_lea(int d, int b, long off)
{
    add(KEEP, d, b, off);
}

static void global_mem(unsigned long op, int r, const void *global)
{
    long low = (long)global & 0x7FF8; /* (what a load of 8 bytes reaches) */
    nx_imm(X17, (long)global - low);
    mem(op, 3, r, X17, low);
}

void nx_ldg(int d, const void *global)
{
    global_mem(LOAD, d, global);
}

void nx_stg(int s, const void *global)
{
    global_mem(STORE, s, global);
}

/* ---- arithmetic ---- */
#define OVERFLOW 6
int nx_add(int d, int s)
{
    r3(0xAB000000, d, d, s);
    return OVERFLOW;
}

int nx_sub(int d, int s)
{
    r3(0xEB000000, d, d, s);
    return OVERFLOW;
}

/* It overflowed when the upper half isn't the lower one's sign. */
static int mul(int d, int a, int b)
{
    r3(0x9B407C00, X16, a, b); /* smulh */
    r3(0x9B007C00, d, a, b);
    r3(0xEB80FC00, ZR, X16, d); /* cmp x16, d, asr 63 */
    return NX_NE;
}

int nx_mul(int d, int s)
{
    return mul(d, d, s);
}

int nx_addi(int d, int v)
{
    add(SET, d, d, v);
    return OVERFLOW;
}

int nx_subi(int d, int v)
{
    add(SET, d, d, -(long)v);
    return OVERFLOW;
}

int nx_muli(int d, int s, int v)
{
    nx_imm(X17, v);
    return mul(d, s, X17);
}

int nx_neg(int d)
{
    r3(0xEB000000, d, ZR, d);
    return OVERFLOW;
}

void nx_xori(int d, int v)
{
    nx_imm(X16, v);
    r3(0xCA000000, d, d, X16);
}

void nx_shri(int d, int n)
{
    r3(0xD340FC00, d, d, n);
}

void nx_sari(int d, int n)
{
    r3(0x9340FC00, d, d, n);
}

void nx_flip(int d) /* eor d, d, 1 << 63 */
{
    r3(0xD2410000, d, d, 0);
}

void nx_mulh(void)
{
    r3(0x9B407C00, T2, T0, T1);
}

void nx_div(void)
{
    r3(0x9AC00C00, X16, T0, T1);                           /* sdiv */
    r3(0x9B008000 | (unsigned long)T0 << 10, T2, X16, T1); /* msub: T2 = T0 - x16 * T1 */
    nx_mov(T0, X16);
}

/* ---- comparisons ---- */
void nx_cmp(int a, int b)
{
    r3(0xEB000000, ZR, a, b);
}

void nx_cmpi(int a, int v)
{
    if (v) add(SET, ZR, a, -(long)v);
    else r3(0xF1000000, ZR, a, 0); /* (subtracting: adding 0 sets the carry otherwise) */
}

void nx_test(int a)
{
    nx_cmpi(a, 0);
}

void nx_set(int d, int cond)
{
    r3(0x9A800400 | (unsigned long)(cond ^ 1) << 12, d, ZR, ZR); /* csinc: 0 or 0 + 1 */
}

void nx_float(int op, long d, long a, long b)
{
    static const unsigned long ops[] = {0x1E602800, 0x1E603800, 0x1E600800, 0x1E601800};
    mem(LOAD | FLOAT, 3, 0, SLOTS, a);
    mem(LOAD | FLOAT, 3, 1, SLOTS, b);
    r3(ops[op], 0, 0, 1);
    mem(STORE | FLOAT, 3, 0, SLOTS, d);
}

int nx_fless(long a, long b, int or_equal)
{
    mem(LOAD | FLOAT, 3, 0, SLOTS, a);
    mem(LOAD | FLOAT, 3, 1, SLOTS, b);
    r3(0x1E602000, 0, 0, 1);  /* fcmp */
    return or_equal ? 9 : 4; /* ls, mi: neither holds for a NaN */
}

/* ---- jumps and calls ---- */
unsigned char *nx_jcc(int cond)
{
    word(0x54000000 | (unsigned long)cond);
    return nx_p - 4;
}

unsigned char *nx_jmp(void)
{
    word(0x14000000);
    return nx_p - 4;
}

/* (A conditional jump reaches 1 MB, NX_REACH; the other one 128 MB, NX_SPAN.) */
void nx_patch(unsigned char *at, const unsigned char *to)
{
    long distance = (to - at) >> 2;
    unsigned op;
    __builtin_memcpy(&op, at, 4);
    if (op >> 26 == 5) op = 0x14000000 | (unsigned)(distance & 0x3FFFFFF);
    else op = (op & 0xFF00001F) | (unsigned)(distance & 0x7FFFF) << 5;
    __builtin_memcpy(at, &op, 4);
}

unsigned char *nx_step(void)
{
    add(KEEP, STEPS, STEPS, 1);
    r3(0x72003C00, ZR, STEPS, 0); /* tst w, 0xFFFF */
    return nx_jcc(NX_EQ);
}

/* A call leaves its return address in a register, so the caller keeps its own on the stack meanwhile. */
void nx_callr(int r)
{
    word(0xF81F0FFE); /* str x30, [sp, -16]! */
    r3(0xD63F0000, 0, r, 0);
    word(0xF84107FE); /* ldr x30, [sp], 16 */
}

void nx_callm(int b, long off)
{
    nx_ld(X16, b, off);
    nx_callr(X16);
}

void nx_ret(void)
{
    word(0xD65F03C0);
}

void nx_helper(const void *fn, const void *pc)
{
    nx_mov(KEPT, LR); /* (C keeps this register, and nx_entry does for vo code that a helper runs) */
    nx_imm(0, (long)pc);
    nx_mov(1, SLOTS);
    nx_imm(X16, (long)fn);
    r3(0xD63F0000, 0, X16, 0); /* blr */
    nx_mov(LR, KEPT);
}

unsigned char *nx_entry(int header)
{
    word(0xA9BD7BFD);     /* stp x29, x30, [sp, -48]! */
    word(0xA90153F3);     /* stp x19, x20, [sp, 16] */
    word(0xF90013F5);     /* str x21, [sp, 32] */
    add(KEEP, X16, SP, 0); /* mov x16, sp */
    nx_stg(X16, &nx_sp);
    nx_mov(SLOTS, 1);
    nx_ldg(STEPS, &steps);
    nx_callr(0);
    nx_mov(1, 0); /* the frame returned: NativeOut is in x0 and x1 */
    nx_imm(0, 0);
    unsigned char *out = nx_p;
    nx_stg(STEPS, &steps);
    nx_lea(X16, SLOTS, -header);
    nx_stg(X16, &cur_frame);
    nx_ldg(X16, &nx_sp);
    add(KEEP, SP, X16, 0);
    word(0xF94013F5);
    word(0xA94153F3);
    word(0xA8C37BFD);
    nx_ret();
    return out;
}
#endif
