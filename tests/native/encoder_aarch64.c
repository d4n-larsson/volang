/* Spec 144: every form the ARM64 encoder can emit, next to its text for the assembler. tests/native.py
 * assembles the texts and compares the bytes. Each form is on a line of its own:
 *     hex bytes <tab> text
 * Jumps are written as the distance from the instruction's own start. */
#include <stdio.h>
#undef VO_NATIVE
#define VO_NATIVE 1
#include "../../src/native_aarch64.c"

long steps, cur_frame, nx_sp;
static unsigned char buf[4096];

static void line(void)
{
    for (unsigned char *c = buf; c < nx_p; c++) printf("%02x", *c);
    putchar('\t');
    nx_p = buf;
}
#define T(emit, ...) (emit, line(), printf(__VA_ARGS__), putchar('\n'))
#define EACH(x, n) for (int x = 0; x < (int)(n); x++)
#define N(a) (sizeof(a) / sizeof *(a))

/* An offset: in the instruction (scaled, or "u", unscaled), or put in x17 first. ld32 and ldb are given
 * their own way where it differs from that of 8 bytes. */
static const struct {
    long off;
    const char *w8, *w4, *w1; /* 0: in x17; "": scaled; "u": unscaled */
    const char *set;          /* x17 */
} offs[] = {
    {0, "", "", "", 0},
    {8, "", "", "", 0},
    {-8, "u", "u", "u", 0},
    {1, "u", "u", "", 0},
    {255, "u", "u", "", 0},
    {-256, "u", "u", "u", 0},
    {256, "", "", "", 0},
    {257, 0, 0, "", "movz x17, 257"},
    {-257, 0, 0, 0, "movn x17, 256"},
    {4092, 0, "", "", "movz x17, 4092"},
    {4096, "", "", 0, "movz x17, 4096"},
    {16384, "", 0, 0, "movz x17, 16384"},
    {32760, "", 0, 0, "movz x17, 32760"},
    {32768, 0, 0, 0, "movz x17, 32768"},
    {0x12345678, 0, 0, 0, "movz x17, 0x5678; movk x17, 0x1234, lsl 16"},
};

static void text(const char *how, const char *set, const char *ins, const char *reg, int b, long off)
{
    char name[16], *n = name;
    for (const char *c = ins; *c; c++) { /* ldr -> ldur, ldrb -> ldurb */
        if (how && *how == 'u' && *c == 'r') *n++ = 'u';
        *n++ = *c;
    }
    *n = 0;
    if (how) printf("%s %s, [x%d, %ld]", name, reg, b, off);
    else printf("%s; %s %s, [x%d, x17]", set, name, reg, b);
}
#define M(emit, how, ins, reg, b, o) (emit, line(), text(how, offs[o].set, ins, reg, b, offs[o].off), putchar('\n'))

int main(void)
{
    static const int regs[] = {0, 1, 2, 3, 9, 15, 19, 20};
    static const struct {
        long v;
        const char *set; /* the same number in a register, as what follows the register's name */
    } wides[] = {
        {0, "movz %s, 0, lsl 48"},
        {1, "movz %s, 1"},
        {0xFFFF, "movz %s, 0xFFFF"},
        {0x10000, "movz %s, 1, lsl 16"},
        {0x12345678, "movz %s, 0x5678; movk %s, 0x1234, lsl 16"},
        {0xFFFFFFFFL, "movz %s, 0xFFFF; movk %s, 0xFFFF, lsl 16"},
        {0x2800001234L, "movz %s, 0x1234; movk %s, 0x28, lsl 32"},
        {0x7FFFFFFFFFFFFFFFL, "movn %s, 0x8000, lsl 48"},
        {(long)(1UL << 63), "movz %s, 0x8000, lsl 48"},
        {0x0123456789ABCDEFL, "movz %s, 0xCDEF; movk %s, 0x89AB, lsl 16; movk %s, 0x4567, lsl 32; movk %s, 0x0123, lsl 48"},
        {-1, "movn %s, 0, lsl 48"},
        {-2, "movn %s, 1"},
        {-0x10000, "movn %s, 0xFFFF"},
        {-0x80000000L, "movn %s, 0xFFFF; movk %s, 0x8000, lsl 16"},
        {-0x80000001L, "movn %s, 0x8000, lsl 16"},
        {(long)0xCCCCCCCCCCCCCCCDUL, "movz %s, 0xCCCD; movk %s, 0xCCCC, lsl 16; movk %s, 0xCCCC, lsl 32; movk %s, 0xCCCC, lsl 48"},
    };
    /* constants of add, sub and cmp: in the instruction, shifted, or in x16 */
    static const struct {
        int v, neg;
        const char *in, *set;
    } imms[] = {
        {0, 0, "0", 0},
        {1, 0, "1", 0},
        {4095, 0, "4095", 0},
        {4096, 0, "1, lsl 12", 0},
        {0xFFF000, 0, "4095, lsl 12", 0},
        {4097, 0, "x16", "movz x16, 4097; "},
        {0x7FFFFFFF, 0, "x16", "movz x16, 0xFFFF; movk x16, 0x7FFF, lsl 16; "},
        {-1, 1, "1", 0},
        {-4096, 1, "1, lsl 12", 0},
        {-4097, 1, "x16", "movz x16, 4097; "},
        {-0x7FFFFFFF - 1, 1, "x16", "movz x16, 0x8000, lsl 16; "},
    };
    static const char *const cc[] = {"eq", "ne", "hs", "lo", "mi", "pl", "vs", "vc", "hi", "ls", "ge", "lt", "gt", "le"};
    static const int conds[] = {4, 6, 9, NX_AE, NX_EQ, NX_NE, NX_LT, NX_GE, NX_LE, NX_GT};
    static const char *const fl[] = {"fadd", "fsub", "fmul", "fdiv"};
    char reg[8];
    nx_p = buf;
    EACH(di, N(regs)) EACH(si, N(regs)) {
        int d = regs[di], s = regs[si];
        if (d != s) T(nx_mov(d, s), "mov x%d, x%d", d, s);
        T(nx_add(d, s), "adds x%d, x%d, x%d", d, d, s);
        T(nx_sub(d, s), "subs x%d, x%d, x%d", d, d, s);
        T(nx_mul(d, s), "smulh x16, x%d, x%d; mul x%d, x%d, x%d; cmp x16, x%d, asr 63", d, s, d, d, s, d);
        T(nx_muli(d, s, 3), "movz x17, 3; smulh x16, x%d, x17; mul x%d, x%d, x17; cmp x16, x%d, asr 63", s, d, s, d);
        T(nx_cmp(d, s), "cmp x%d, x%d", d, s);
        EACH(o, N(offs)) {
            snprintf(reg, sizeof reg, "x%d", d);
            M(nx_ld(d, s, offs[o].off), offs[o].w8, "ldr", reg, s, o);
            M(nx_st(d, s, offs[o].off), offs[o].w8, "str", reg, s, o);
            snprintf(reg, sizeof reg, "w%d", d);
            M(nx_ld32(d, s, offs[o].off), offs[o].w4, "ldr", reg, s, o);
            M(nx_ldb(d, s, offs[o].off), offs[o].w1, "ldrb", reg, s, o);
        }
        EACH(i, N(imms)) T(nx_lea(d, s, imms[i].v), "%s%s x%d, x%d, %s", imms[i].set ? imms[i].set : "", imms[i].neg ? "sub" : "add", d, s, imms[i].in);
        EACH(i, N(regs)) {
            T(nx_lda(d, s, regs[i]), "ldr x%d, [x%d, x%d, lsl 3]", d, s, regs[i]);
            T(nx_sta(d, s, regs[i]), "str x%d, [x%d, x%d, lsl 3]", d, s, regs[i]);
        }
    }
    EACH(di, N(regs)) {
        int d = regs[di];
        snprintf(reg, sizeof reg, "x%d", d);
        EACH(i, N(imms)) {
            const char *set = imms[i].set ? imms[i].set : "", *in = imms[i].in;
            T(nx_addi(d, imms[i].v), "%s%s x%d, x%d, %s", set, imms[i].neg ? "subs" : "adds", d, d, in);
            T(nx_subi(d, imms[i].v), "%s%s x%d, x%d, %s", set, imms[i].neg || !imms[i].v ? "adds" : "subs", d, d, in);
            if (imms[i].v) T(nx_cmpi(d, imms[i].v), "%s%s x%d, %s", set, imms[i].neg ? "cmn" : "cmp", d, in);
        }
        T(nx_cmpi(d, 0), "cmp x%d, 0", d);
        T(nx_test(d), "cmp x%d, 0", d);
        EACH(i, N(wides)) T(nx_imm(d, wides[i].v), wides[i].set, reg, reg, reg, reg);
        T(nx_xori(d, 1), "movz x16, 1; eor x%d, x%d, x16", d, d);
        T(nx_neg(d), "negs x%d, x%d", d, d);
        T(nx_shri(d, 63), "lsr x%d, x%d, 63", d, d);
        T(nx_shri(d, 1), "lsr x%d, x%d, 1", d, d);
        T(nx_sari(d, 5), "asr x%d, x%d, 5", d, d);
        T(nx_flip(d), "eor x%d, x%d, 0x8000000000000000", d, d);
        T(nx_ldg(d, (void *)0x765430), "movz x17, 0x76, lsl 16; ldr x%d, [x17, 0x5430]", d);
        T(nx_stg(d, (void *)0x76D430), "movz x17, 0x8000; movk x17, 0x76, lsl 16; str x%d, [x17, 0x5430]", d);
        T(nx_callr(d), "str x30, [sp, -16]!; blr x%d; ldr x30, [sp], 16", d);
        T(nx_callm(d, 80), "ldr x16, [x%d, 80]; str x30, [sp, -16]!; blr x16; ldr x30, [sp], 16", d);
        EACH(o, N(offs)) M(nx_sti(d, offs[o].off, 0), offs[o].w8, "str", "xzr", d, o);
        T(nx_sti(d, 64, -5), "movn x16, 4; str x16, [x%d, 64]", d);
        T(nx_sti(d, 32768, 7), "movz x16, 7; movz x17, 32768; str x16, [x%d, x17]", d);
    }
    T(nx_mulh(), "smulh x2, x0, x1");
    T(nx_div(), "sdiv x16, x0, x1; msub x2, x16, x1, x0; mov x0, x16");
    T(nx_ret(), "ret");
    EACH(c, N(conds)) {
        EACH(d, 3) T(nx_set(d, conds[c]), "cset x%d, %s", d, cc[conds[c]]);
        T(nx_patch(nx_jcc(conds[c]), buf + 0x1000), "b.%s .+0x1000", cc[conds[c]]);
        T(nx_patch(nx_jcc(conds[c]), buf - 0x1000), "b.%s .-0x1000", cc[conds[c]]);
        T(nx_patch(nx_jcc(conds[c]), buf + 0xFFFFC), "b.%s .+0xFFFFC", cc[conds[c]]);
    }
    T(nx_patch(nx_jmp(), buf + 0x1000), "b .+0x1000");
    T(nx_patch(nx_jmp(), buf - 0x1000), "b .-0x1000");
    T(nx_patch(nx_jmp(), buf + 0x7FFFFFC), "b .+0x7FFFFFC");
    T((nx_jmp(), nx_patch(buf, buf + 8), nx_patch(buf, buf - 0x1000)), "b .-0x1000"); /* (patched again) */
    T(nx_patch(nx_step(), buf + 0x1008), "add x20, x20, 1; tst w20, 0xFFFF; b.eq .+0x1000");
    EACH(f, 4) T(nx_float(f, 8, 16, 256), "ldr d0, [x19, 16]; ldr d1, [x19, 256]; %s d0, d0, d1; str d0, [x19, 8]", fl[f]);
    T(nx_float(0, 32768, -8, 32760), "ldur d0, [x19, -8]; ldr d1, [x19, 32760]; fadd d0, d0, d1; movz x17, 32768; str d0, [x19, x17]");
    T(nx_fless(8, 16, 0), "ldr d0, [x19, 8]; ldr d1, [x19, 16]; fcmp d0, d1");
    T(nx_helper((void *)0x401000, (void *)0x2800001234),
      "mov x21, x30; movz x0, 0x1234; movk x0, 0x28, lsl 32; mov x1, x19; movz x16, 0x1000; movk x16, 0x40, lsl 16; blr x16; mov x30, x21");
    return 0;
}
