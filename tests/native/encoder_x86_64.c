/* Spec 144: every form the x86-64 encoder can emit, next to its text in the assembler's Intel syntax.
 * tests/native.py assembles the texts and compares. Each form is on lines of its own:
 *     hex bytes <tab> text
 * Jumps are written as the distance from the instruction's own start. */
#include <stdio.h>
#undef VO_NATIVE
#define VO_NATIVE 1
#include "../../src/native_x86_64.c"

long steps, cur_frame, nx_sp;
static unsigned char buf[4096];
static const char *const r64[] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                                  "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"};
static const char *const r32[] = {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
                                  "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"};

static void line(void)
{
    for (unsigned char *c = buf; c < nx_p; c++) printf("%02x", *c);
    putchar('\t');
    nx_p = buf;
}
#define T(emit, ...) (emit, line(), printf(__VA_ARGS__), putchar('\n'))

int main(void)
{
    static const long offs[] = {0, 8, -8, 120, 127, 128, -128, -129, 4096, 0x7FFFFFF8};
    static const int imms[] = {0, 1, -1, 127, 128, -128, -129, 255, 0x7FFFFFFF, -0x7FFFFFFF - 1};
    static const long wides[] = {1, 127, 0x7FFFFFFF, 0x80000000L, 0xFFFFFFFFL, 0x100000000L, -1, -129, -0x80000000L,
                                 -0x80000001L, 0x7FFFFFFFFFFFFFFFL, (long)(1UL << 63), 0x2800001234L};
    static const char *const cc[] = {"o", "", "b", "ae", "e", "ne", "", "a", "", "", "", "", "l", "ge", "le", "g"};
    static const int conds[] = {0, NX_AE, NX_EQ, NX_NE, 7, NX_LT, NX_GE, NX_LE, NX_GT};
    static const char *const fl[] = {"addsd", "subsd", "mulsd", "divsd"};
#define EACH(x, n) for (int x = 0; x < (int)(n); x++)
#define N(a) (sizeof(a) / sizeof *(a))
    nx_p = buf;
    EACH(d, 16) EACH(s, 16) {
        if (d != s) T(nx_mov(d, s), "mov %s, %s", r64[d], r64[s]);
        T(nx_add(d, s), "add %s, %s", r64[d], r64[s]);
        T(nx_sub(d, s), "sub %s, %s", r64[d], r64[s]);
        T(nx_mul(d, s), "imul %s, %s", r64[d], r64[s]);
        T(nx_cmp(d, s), "cmp %s, %s", r64[d], r64[s]);
        T(nx_muli(d, s, -0x7FFFFFFF - 1), "imul %s, %s, -2147483648", r64[d], r64[s]);
        T(nx_muli(d, s, 3), "imul %s, %s, 3", r64[d], r64[s]);
        EACH(o, N(offs)) {
            T(nx_ld(d, s, offs[o]), "mov %s, [%s%+ld]", r64[d], r64[s], offs[o]);
            T(nx_st(d, s, offs[o]), "mov [%s%+ld], %s", r64[s], offs[o], r64[d]);
            T(nx_ld32(d, s, offs[o]), "mov %s, dword ptr [%s%+ld]", r32[d], r64[s], offs[o]);
            T(nx_ldb(d, s, offs[o]), "movzx %s, byte ptr [%s%+ld]", r32[d], r64[s], offs[o]);
            T(nx_lea(d, s, offs[o]), "lea %s, [%s%+ld]", r64[d], r64[s], offs[o]);
        }
        EACH(i, 16) if (i != SP) {
            T(nx_lda(d, s, i), "mov %s, [%s+%s*8]", r64[d], r64[s], r64[i]);
            T(nx_sta(d, s, i), "mov [%s+%s*8], %s", r64[s], r64[i], r64[d]);
        }
    }
    EACH(d, 16) {
        EACH(i, N(imms)) {
            T(nx_addi(d, imms[i]), "add %s, %d", r64[d], imms[i]);
            T(nx_subi(d, imms[i]), "sub %s, %d", r64[d], imms[i]);
            T(nx_xori(d, imms[i]), "xor %s, %d", r64[d], imms[i]);
            T(nx_cmpi(d, imms[i]), "cmp %s, %d", r64[d], imms[i]);
            EACH(o, N(offs)) T(nx_sti(d, offs[o], imms[i]), "mov qword ptr [%s%+ld], %d", r64[d], offs[o], imms[i]);
        }
        EACH(i, N(wides)) {
            if (wides[i] > 0 && wides[i] <= 0xFFFFFFFFL) T(nx_imm(d, wides[i]), "mov %s, %ld", r32[d], wides[i]);
            else if (wides[i] == (int)wides[i]) T(nx_imm(d, wides[i]), "mov %s, %ld", r64[d], wides[i]);
            else T(nx_imm(d, wides[i]), "movabs %s, %ld", r64[d], wides[i]);
        }
        T(nx_imm(d, 0), "xor %s, %s", r32[d], r32[d]);
        T(nx_neg(d), "neg %s", r64[d]);
        T(nx_shri(d, 63), "shr %s, 63", r64[d]);
        T(nx_sari(d, 5), "sar %s, 5", r64[d]);
        T(nx_flip(d), "btc %s, 63", r64[d]);
        T(nx_test(d), "test %s, %s", r64[d], r64[d]);
        T(nx_ldg(d, (void *)0x7654321), "mov %s, ds:0x7654321", r64[d]);
        T(nx_stg(d, (void *)0x7654321), "mov ds:0x7654321, %s", r64[d]);
        T(nx_callr(d), "call %s", r64[d]);
        EACH(o, N(offs)) T(nx_callm(d, offs[o]), "call qword ptr [%s%+ld]", r64[d], offs[o]);
    }
    T(nx_mulh(), "imul rcx");
    T(nx_ret(), "ret");
    EACH(c, N(conds)) {
        static const char *const low[] = {"al", "cl", "dl"};
        EACH(d, 3) T(nx_set(d, conds[c]), "set%s %s; movzx %s, %s", cc[conds[c]], low[d], r32[d], low[d]);
        T(nx_patch(nx_jcc(conds[c]), buf + 0x1000), "j%s .+0x1000", cc[conds[c]]);
        T(nx_patch(nx_jcc(conds[c]), buf - 0x1000), "j%s .-0x1000", cc[conds[c]]);
    }
    T(nx_patch(nx_jmp(), buf + 0x1000), "jmp .+0x1000");
    T(nx_patch(nx_jmp(), buf - 0x1000), "jmp .-0x1000");
    T(nx_patch(nx_step(), buf + 0x1007), "inc r15; test r15w, r15w; je .+0x1000");
    EACH(o, N(offs)) {
        EACH(f, 4) T(nx_float(f, offs[o], 16, 256),
                     "movsd xmm0, qword ptr [rbx+16]; %s xmm0, qword ptr [rbx+256]; movsd qword ptr [rbx%+ld], xmm0", fl[f], offs[o]);
        T(nx_fless(offs[o], 16, 0), "movsd xmm0, qword ptr [rbx+16]; ucomisd xmm0, qword ptr [rbx%+ld]", offs[o]);
    }
    T(nx_div(), "mov rdx, rax; or rdx, rcx; shr rdx, 31; {disp32} jne 1f; xor edx, edx; div ecx; {disp32} jmp 2f; 1: cqo; idiv rcx; 2:");
    T(nx_helper((void *)0x401000, (void *)0x2800001234),
      "mov r14, rsp; and rsp, -16; movabs rdi, 0x2800001234; mov rsi, rbx; mov eax, 0x401000; call rax; mov rsp, r14");
    return 0;
}
