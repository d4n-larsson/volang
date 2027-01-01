/* Spec 144: native code for the functions a program runs. src/native.c chooses what to emit;
 * src/native_<arch>.c writes the bytes. Nothing outside these files knows the machine.
 *
 * The rules are specs/144-native-code/contracts/equivalence.md: an instruction that native code cannot
 * finish is handed to the interpreter before its first effect, native code raises no errors of its own,
 * and every slot holds what the interpreter would have there. */
#ifndef VO_NATIVE_H
#define VO_NATIVE_H
/* (Without vo.h, so that an encoder stays small and knows nothing of vo's structures.) */

#ifndef VO_NATIVE /* make NATIVE=0 sets 0, make PROFILE=1 NATIVE=1 sets 1 */
#if (defined(__x86_64__) || defined(__aarch64__)) && !defined(VO_PROFILE) /* (a profile counts the interpreter's instructions) */
#define VO_NATIVE 1
#else
#define VO_NATIVE 0
#endif
#endif

#if VO_NATIVE
/* Registers. T0, T1 and T2 are scratch; SLOTS is the running frame's slots; STEPS is `steps`. The others
 * (nx_slot_regs) hold slots of the running function. */
#if defined(__x86_64__)
enum { T0 = 0 /* rax */, T1 = 1 /* rcx */, T2 = 2 /* rdx */, SLOTS = 3 /* rbx */, STEPS = 15 /* r15 */ };
#define UC_SLOTS 128 /* rbx and rip in the kernel's ucontext (src/profile.c) */
#define UC_PC 168
enum { NX_EQ = 4, NX_NE = 5, NX_LT = 12, NX_GE = 13, NX_LE = 14, NX_GT = 15, NX_AE = 3 /* unsigned >= */ };
#define NX_REGS 9
#define NX_REACH (1L << 30) /* the bytes a conditional jump can cross; it stays within a function */
#define NX_SPAN (1L << 30)  /* and any other jump */
#elif defined(__aarch64__)
enum { T0 = 0, T1 = 1, T2 = 2, SLOTS = 19, STEPS = 20 };
#define UC_SLOTS 336 /* x19 and pc in the kernel's ucontext (src/profile.c) */
#define UC_PC 440
enum { NX_EQ = 0, NX_NE = 1, NX_LT = 11, NX_GE = 10, NX_LE = 13, NX_GT = 12, NX_AE = 2 /* unsigned >= */ };
#define NX_REGS 13
#define NX_REACH (1L << 20)
#define NX_SPAN (1L << 27)
#endif
extern const unsigned char nx_slot_regs[NX_REGS];
extern long steps, cur_frame, nx_sp; /* (as in vo.h) */

extern unsigned char *nx_p; /* the next byte goes here */

/* moves: d is written; b + off is an address. Conditions survive all of them but nx_imm. */
void nx_mov(int d, int s);
void nx_imm(int d, long v);
void nx_ld(int d, int b, long off);
void nx_st(int s, int b, long off);
void nx_sti(int b, long off, int v);
void nx_ld32(int d, int b, long off); /* 4 bytes, zero-extended */
void nx_ldb(int d, int b, long off);  /* 1 byte, zero-extended */
void nx_lda(int d, int b, int i);     /* d = the word at b + i * 8 */
void nx_sta(int s, int b, int i);
void nx_lea(int d, int b, long off);
void nx_ldg(int d, const void *global);
void nx_stg(int s, const void *global);

/* arithmetic: d = d op s. Those that return a condition can overflow: it holds when they did. */
int nx_add(int d, int s);
int nx_sub(int d, int s);
int nx_mul(int d, int s);
int nx_addi(int d, int v);
int nx_subi(int d, int v);
int nx_muli(int d, int s, int v); /* d = s * v */
int nx_neg(int d);
void nx_xori(int d, int v);
void nx_shri(int d, int n); /* logical */
void nx_sari(int d, int n); /* arithmetic */
void nx_flip(int d);        /* the top bit: a float's sign */
void nx_mulh(void);         /* T2 = the upper half of the signed T0 * T1; T0 is lost */
void nx_div(void);          /* T0 = T0 / T1, T2 = T0 % T1, towards zero; T1 is not 0 or -1 */

/* comparisons set the condition for nx_set (d = 0 or 1) and the jumps */
void nx_cmp(int a, int b);
void nx_cmpi(int a, int v);
void nx_test(int a); /* with 0 */
void nx_set(int d, int cond);
/* floats, in slots: *a op *b into *d, for + - * / (0 to 3); a < b, or a <= b, as a condition */
void nx_float(int op, long d, long a, long b);
int nx_fless(long a, long b, int or_equal);

/* jumps: each returns the place nx_patch fills with its target */
unsigned char *nx_jcc(int cond);
unsigned char *nx_jmp(void);
void nx_patch(unsigned char *at, const unsigned char *to);
unsigned char *nx_step(void); /* counts a step; jumps at every 65,536th */

void nx_callm(int b, long off); /* calls the native code whose address is at b + off */
void nx_callr(int r);
void nx_ret(void);
void nx_helper(const void *fn, const void *pc); /* T0 = fn(pc, slots); the slot registers are lost */
/* The way in from C (a NativeEntry), and the way out, returned: a jump there with an instruction in T0
 * gives it to the interpreter. header: the bytes of a frame before its slots. */
unsigned char *nx_entry(int header);
#endif

#endif
