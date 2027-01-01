/* Spec 144: machine code for the functions a program runs, made once at the start from their bytecode.
 *
 * Native code works on the interpreter's frames. The slots used most also live in registers; every write
 * goes to the slot as well, so the collector, error reports and the interpreter can read a frame at any
 * time. An instruction has one of three forms: machine code here, a call of a helper below, or neither,
 * and then the interpreter runs it. The interpreter also takes over an instruction that native code finds
 * it can't finish (an overflow, an index outside, a full stack, every 65,536th step), before anything of
 * it is done, and comes back at the next entry (op_enter in src/vm.c). */
#include "vo.h"
#include "native.h"

NativeEntry native_go;
long nx_sp;

#if VO_NATIVE

/* ---- helpers: what the handler in src/vm.c does, as a function of the instruction and the slots ---- */
#define S(off) (*(long *)((char *)s + (off)))
#define HELPER(name) static long name(Instr *pc, W *s)
#define HERE cur_node = (long)pc->node

HELPER(h_builtin)
{
    unsigned long c = pc->c.u;
    long n = (long)(c & 0xFF), sp = nx_sp;
    long a0 = n > 0 ? S(pc->b) : 0;
    long a1 = n > 1 ? S((long)((c << 24) >> 40)) : 0;
    long a2 = n > 2 ? S((long)(c >> 40)) : 0;
    S(pc->a) = builtin_call(pc->node, a0, a1, a2);
    nx_sp = sp; /* vo code that the builtin ran may have ended with an error that jumped past op_enter */
    return 0;
}

HELPER(h_concat)
{
    HERE;
    S(pc->a) = (long)str_concat((Str *)S(pc->b), (Str *)S(pc->c.i));
    return 0;
}

HELPER(h_append)
{
    HERE;
    long r = (long)str_append((Str *)S(pc->a), (Str *)S(pc->c.i), S(pc->b) == S(pc->a));
    S(pc->b) = r;
    S(pc->a) = r;
    return 0;
}

HELPER(h_join)
{
    HERE;
    S(pc->a) = (long)str_join((W *)&S(pc->b), pc->c.i);
    return 0;
}

static int equal(Instr *pc, W *s)
{
    HERE;
    return values_equal(S(pc->b), S(pc->c.i), pc->node->a.n->type) != 0;
}

HELPER(h_eq)
{
    S(pc->a) = equal(pc, s);
    return 0;
}

HELPER(h_ne)
{
    S(pc->a) = !equal(pc, s);
    return 0;
}

/* rc: under, at or over 0. which: <, <=, >, >= */
static long ordered(long rc, long which)
{
    return which == 0 ? rc < 0 : which == 1 ? rc <= 0 : which == 2 ? rc > 0 : rc >= 0;
}

#define H_STR(name, which)                                                          \
    HELPER(name)                                                                    \
    {                                                                               \
        S(pc->a) = ordered(str_cmp((Str *)S(pc->b), (Str *)S(pc->c.i)), which);     \
        return 0;                                                                   \
    }
H_STR(h_lt_str, 0)
H_STR(h_le_str, 1)
H_STR(h_gt_str, 2)
H_STR(h_ge_str, 3)

HELPER(h_cmp_param)
{
    Type *t = pc->node->a.n->type;
    long kind = rt_concrete(t)->kind, x = S(pc->b), y = S(pc->c.i), which = pc->node->d.i - OP_LT_PARAM, r;
    if (kind == TY_RECORD || kind == TY_VARIANT) {
        r = ordered(value_cmp(x, y, rt_concrete(t)), which);
    } else if (kind == TY_FLOAT) { /* (no order for NaN) */
        W a = {.i = x}, b = {.i = y};
        double d = *(double *)&a, e = *(double *)&b;
        r = which == 0 ? d < e : which == 1 ? d <= e : which == 2 ? d > e : d >= e;
    } else if (kind == TY_STR || kind == TY_BYTES) {
        r = ordered(str_cmp((Str *)x, (Str *)y), which);
    } else {
        r = ordered(x < y ? -1 : x > y, which);
    }
    S(pc->a) = r;
    return 0;
}

HELPER(h_new_list)
{
    HERE;
    S(pc->a) = (long)list_new(pc->c.i);
    return 0;
}

HELPER(h_push)
{
    HERE;
    list_push((List *)S(pc->a), S(pc->b));
    return 0;
}

HELPER(h_new_map)
{
    HERE;
    S(pc->a) = (long)map_new();
    return 0;
}

HELPER(h_new_record)
{
    HERE;
    S(pc->a) = (long)alloc_obj(OBJ_RECORD, pc->c.i * 8);
    return 0;
}

HELPER(h_new_variant)
{
    HERE;
    Variant *v = alloc_obj(OBJ_VARIANT, VARIANT_SIZE);
    *(uint32_t *)&v->tag = (uint32_t)pc->c.i;
    S(pc->a) = (long)v;
    return 0;
}

HELPER(h_index_map)
{
    Map *m = (Map *)S(pc->b);
    Type *key = pc->node->a.n->type->a.t;
    long e = map_find(m, S(pc->c.i), key);
    if (e < 0) rt_key_error(pc->node, S(pc->c.i), key); /* (does not return) */
    S(pc->a) = m->entries[e].val.i;
    return 0;
}

HELPER(h_set_index_map)
{
    HERE;
    map_set((Map *)S(pc->a), S(pc->b), S(pc->c.i), pc->node->a.n->a.n->type->a.t);
    return 0;
}

HELPER(h_has)
{
    HERE;
    S(pc->a) = map_find((Map *)S(pc->b), S(pc->c.i), pc->node->b.v->data[0].n->type->a.t) >= 0;
    return 0;
}

HELPER(h_index_coll)
{
    HERE;
    S(pc->a) = coll_index((Coll *)S(pc->b), S(pc->c.i), pc->node);
    return 0;
}

HELPER(h_set_index_coll)
{
    HERE;
    coll_set_index((Coll *)S(pc->a), S(pc->b), S(pc->c.i), pc->node);
    return 0;
}

HELPER(h_snapshot)
{
    HERE;
    int map = pc->node->kind == N_FOR && pc->node->b.n->type->kind == TY_MAP;
    S(pc->a) = map ? (long)map_keys((Map *)S(pc->b)) : (long)coll_snapshot((Coll *)S(pc->b));
    return 0;
}

HELPER(h_new_coll)
{
    HERE;
    S(pc->a) = (long)coll_new(rt_concrete(pc->node->type), 0);
    return 0;
}

HELPER(h_closure)
{
    HERE;
    S(pc->a) = (long)make_closure(pc->node);
    return 0;
}

HELPER(h_fnval)
{
    HERE;
    Vec *t = pc->node->e.v;
    S(pc->a) = (long)(t ? fn_closure_with(pc->c.n, rt_targs(t, (Frame *)cur_frame)) : fn_closure(pc->c.n));
    return 0;
}

#ifdef GC_STRESS_BUILD
HELPER(h_get_field)
{
    char *rec = gc_check((void *)S(pc->b), OBJ_RECORD);
    S(pc->a) = *(long *)(rec + pc->c.i);
    return 0;
}
#endif

/* 1 when the text is the literal */
HELPER(h_eq_literal)
{
    HERE;
    POLL(1);
    return str_eq((Str *)S(pc->a), pc->node->b.n->a.s);
}

/* the next character of a text loop, when it isn't ASCII */
HELPER(h_wide_char)
{
    HERE;
    Str *t = (Str *)S(pc->b);
    long x = S(pc->b + 8), lead = (unsigned char)t->data[x], n = lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
    S(pc->b + 8) = x + n;
    S(pc->a) = (long)str_new(t->data + x, n);
    return 0;
}

/* the value of a two-variable loop over a map: 0 when the key is gone */
HELPER(h_for_value)
{
    HERE;
    return vm_for_value(pc, s);
}

/* map, filter, fold, any and all: the callee's code for the first and the next call, or 0 at the end */
HELPER(h_hof_init)
{
    HERE;
    Frame *f = vm_hof(pc + 1, s, 1);
    return f ? (long)f->code->entry : 0;
}

HELPER(h_hof_step)
{
    Frame *f = vm_hof(pc, s, 0);
    return f ? (long)f->code->entry : 0;
}

/* the callee's code, its frame made; or 0, for the interpreter */
HELPER(h_generic)
{
    (void)s;
    Frame *f = vm_generic(pc);
    return f ? (long)f->code->entry : 0;
}

HELPER(h_value)
{
    Closure *f = (Closure *)S(pc->c.i);
#ifdef GC_STRESS_BUILD
    gc_check(f, OBJ_CLOSURE);
#endif
    CompiledFn *callee = f->fn->a.n->b.fx->code;
    if (!callee) return 0;
    Frame *frame = vm_push(callee, f->fn, pc->node, &S(pc->b), f);
    frame->rpc = pc;
    frame->rdst = pc->a;
    return (long)callee->entry;
}

static const void *helper_of(int op)
{
    switch (op) {
    case OPC_CALL_BUILTIN: return (void *)h_builtin;
    case OPC_ADD_INT + OP_CONCAT - OP_ADD_INT: return (void *)h_concat;
    case OPC_ADD_INT + OP_EQ - OP_ADD_INT: return (void *)h_eq;
    case OPC_ADD_INT + OP_NE - OP_ADD_INT: return (void *)h_ne;
    case OPC_ADD_INT + OP_LT_STR - OP_ADD_INT: return (void *)h_lt_str;
    case OPC_ADD_INT + OP_LE_STR - OP_ADD_INT: return (void *)h_le_str;
    case OPC_ADD_INT + OP_GT_STR - OP_ADD_INT: return (void *)h_gt_str;
    case OPC_GE_STR: return (void *)h_ge_str;
    case OPC_CMP_PARAM: return (void *)h_cmp_param;
    case OPC_NEW_LIST: return (void *)h_new_list;
    case OPC_NEW_MAP: return (void *)h_new_map;
    case OPC_NEW_RECORD: return (void *)h_new_record;
    case OPC_NEW_VARIANT: return (void *)h_new_variant;
    case OPC_INDEX_MAP: return (void *)h_index_map;
    case OPC_SET_INDEX_MAP: return (void *)h_set_index_map;
    case OPC_HAS: return (void *)h_has;
    case OPC_INDEX_COLL: return (void *)h_index_coll;
    case OPC_SET_INDEX_COLL: return (void *)h_set_index_coll;
    case OPC_SNAPSHOT: return (void *)h_snapshot;
    case OPC_NEW_COLL: return (void *)h_new_coll;
    case OPC_CLOSURE: return (void *)h_closure;
    case OPC_FNVAL: return (void *)h_fnval;
    case OPC_APPEND: return (void *)h_append;
    case OPC_JOIN: return (void *)h_join;
#ifdef GC_STRESS_BUILD
    case OPC_GET_FIELD: return (void *)h_get_field; /* (these check that the object is alive) */
    case OPC_LIST_PUSH:
    case OPC_PUSH: return (void *)h_push;
#endif
    }
    return 0;
}

/* ---- what an instruction does to the slots ---- */
#define OP(name) (OPC_ADD_INT + OP_##name - OP_ADD_INT)
#define MAX_PARAMS 32 /* a call with more is the interpreter's (bounds the code of one instruction) */

enum {
    HAND,   /* the interpreter runs it */
    INLINE, /* machine code */
    MIXED,  /* machine code with a helper on some paths, which reload the registers themselves */
    CALLS,  /* a helper, or a native call: the registers are read again after it */
};
typedef struct Uses {
    int16_t form;
    int16_t jumps; /* c is an instruction */
    int read[3];   /* slot offsets read from registers, -1: none */
    int wrote[2];
} Uses;

static Uses uses(const Instr *i, int op)
{
#define U(form, jumps, r0, r1, r2, w0, w1) ((Uses){form, jumps, {r0, r1, r2}, {w0, w1}})
    int a = i->a, b = i->b, c = (int)i->c.i; /* (c: only used where it is a slot) */
    if (helper_of(op)) return U(CALLS, 0, -1, -1, -1, -1, -1);
    if (op >= OP(ADD_INT) && op <= OP(GE_FLOAT)) return U(INLINE, 0, b, c, -1, a, -1);
    if (op >= OPC_ADD_INT_K && op <= OPC_REM_INT_K) return U(INLINE, 0, b, -1, -1, a, -1);
    if (op >= OPC_JLT && op <= OPC_JNE) return U(INLINE, 1, a, b, -1, -1, -1);
    if (op >= OPC_JLT_K && op <= OPC_JNE_K) return U(INLINE, 1, a, -1, -1, -1, -1);
    switch (op) {
    case OPC_LOADK: return U(INLINE, 0, -1, -1, -1, a, -1);
    case OPC_MOV:
    case OPC_NOT:
    case OPC_NEG_INT:
    case OPC_NEG_FLOAT:
    case OPC_LEN:
    case OPC_PAYLOAD:
    case OPC_TRY:
    case OPC_GET_FIELD: return U(INLINE, 0, b, -1, -1, a, -1);
    case OPC_EQ_INT:
    case OPC_NE_INT:
    case OPC_INDEX_LIST:
    case OPC_INDEX_BYTES: return U(INLINE, 0, b, c, -1, a, -1);
    case OPC_SET_FIELD:
    case OPC_SET_PAYLOAD: return U(INLINE, 0, a, b, -1, -1, -1);
    case OPC_LIST_PUSH:
    case OPC_PUSH: return U(MIXED, 0, a, b, -1, -1, -1);
    case OPC_SET_INDEX_LIST: return U(INLINE, 0, a, b, c, -1, -1);
    case OPC_INC: return U(INLINE, 0, a, -1, -1, a, -1);
    case OPC_TICK: return U(INLINE, 0, -1, -1, -1, -1, -1);
    case OPC_RET:
    case OPC_RET_PURE: return U(INLINE, 0, b, -1, -1, -1, -1); /* (b may be -1: returns 0) */
    case OPC_JMP: return U(INLINE, 1, -1, -1, -1, -1, -1);
    case OPC_JT:
    case OPC_JF:
    case OPC_JTAG_NE: return U(INLINE, 1, b, -1, -1, -1, -1);
    case OPC_FOR_RANGE:
    case OPC_FOR_LIST: return U(INLINE, 1, b, b + 8, -1, a, -1);
    case OPC_FOR_STEP: return U(INLINE, 1, b, b + 8, -1, a, b);
    case OPC_FOR_LIST_STEP: return U(INLINE, 1, b, b + 8, -1, a, b + 8);
    case OPC_FOR_STR:
    case OPC_FOR_STR_STEP: return U(MIXED, 1, b, b + 8, -1, -1, -1);
    case OPC_JEQ_STR_K:
    case OPC_JNE_STR_K: return U(MIXED, 1, a, -1, -1, -1, -1);
    case OPC_FOR_VALUE:
        if (!FOR_KEYS(i->node)) return U(INLINE, 1, b, a - 8, -1, a, -1);
        return U(MIXED, 1, -1, -1, -1, -1, -1);
    case OPC_HOF_INIT:
    case OPC_HOF_STEP:
    case OPC_CALL_GENERIC:
    case OPC_CALL_VALUE: return U(CALLS, 0, -1, -1, -1, -1, -1);
    case OPC_CALL_FAST:
    case OPC_CALL_PURE: /* (its arguments: arg_mask) */
        return U(((CompiledFn *)i->c.p)->nparams > MAX_PARAMS ? HAND : CALLS, 0, -1, -1, -1, -1, -1);
    }
    return U(HAND, 0, -1, -1, -1, -1, -1);
}

static int calls_native(int op)
{
    return op == OPC_CALL_FAST || op == OPC_CALL_PURE;
}

/* ---- the function being made ---- */
static CompiledFn *F;
static unsigned char *way_out, *limit;
static signed char *op_of;       /* per instruction: its opcode */
static Uses *uses_of;            /* and what it does to the slots */
static unsigned *live;           /* per instruction: the registers read before they are written, from there on */
static unsigned char *is_target; /* per instruction: something jumps there */
static unsigned char **at;       /* per instruction: its code */
static signed char *reg_index;   /* per slot: its register's index in nx_slot_regs, or -1 */
static long reg_slot[NX_REGS];   /* and the other way */
static int nregs;                /* registers in use */
static long *score;              /* per slot: its uses, by how often they run */

typedef struct Place {
    unsigned char *at;
    Instr *to;
    int kind;
} Place;
enum { TO, GIVE, GIVE_STEP }; /* to the code of an instruction; give it to the interpreter; and take back the
                                 step that was counted */
static Place *fixes;
static long nfixes;

static void fix(unsigned char *place, int kind, Instr *to)
{
    fixes[nfixes++] = (Place){place, to, kind};
}

/* ---- slots and their registers ---- */
static unsigned mask_of(long off)
{
    return off >= 0 && reg_index[off / 8] >= 0 ? 1u << reg_index[off / 8] : 0;
}

static int reg_of(long off)
{
    return reg_index[off / 8] >= 0 ? nx_slot_regs[reg_index[off / 8]] : -1;
}

/* A slot's value: in its register, or read into t. */
static int use(int t, long off)
{
    int r = reg_of(off);
    if (r >= 0) return r;
    nx_ld(t, SLOTS, off);
    return t;
}

static void load(int t, long off)
{
    nx_mov(t, use(t, off));
}

static void store(int r, long off)
{
    nx_st(r, SLOTS, off);
    if (reg_of(off) >= 0) nx_mov(reg_of(off), r);
}

static void reload(unsigned regs)
{
    for (int r = 0; r < nregs; r++)
        if (regs & 1u << r) nx_ld(nx_slot_regs[r], SLOTS, reg_slot[r] * 8);
}

static unsigned live_at(const Instr *i)
{
    return live[i - F->code];
}

/* ---- machine code, one instruction at a time ---- */
static void step(Instr *pc)
{
    fix(nx_step(), GIVE_STEP, pc);
}

static void give_if(int cond, Instr *pc)
{
    fix(nx_jcc(cond), GIVE, pc);
}

static void call_helper(const void *fn, Instr *pc)
{
    nx_stg(STEPS, &steps);
    nx_lea(T0, SLOTS, -FR_SLOTS);
    nx_stg(T0, &cur_frame);
    nx_lea(T0, SLOTS, F->slots * 8);
    nx_stg(T0, &vsp);
    nx_helper(fn, pc);
    nx_ldg(STEPS, &steps); /* (vo code that a builtin ran counts too) */
}

/* a = b / k or b % k, by multiplying with the reciprocal. k isn't 0; -1 only for the remainder. */
static void divide_by(Instr *pc, long k, int remainder)
{
    long d = k < 0 ? -k : k;
    if (d == 1) {
        if (remainder) nx_imm(T0, 0);
        else load(T0, pc->b);
        store(T0, pc->a);
        return;
    }
    int shift = 0; /* 2^shift < d <= 2^(shift + 1) */
    while (2L << shift < d) shift++;
    unsigned long reciprocal = (unsigned long)(((unsigned __int128)1 << (64 + shift)) / (unsigned long)d) + 1;
    load(T1, pc->b);
    nx_imm(T0, (long)reciprocal); /* (at least 2^63, so read as itself less 2^64: x is added back) */
    nx_mulh();
    nx_add(T2, T1);
    if (shift) nx_sari(T2, shift);
    nx_mov(T0, T1);
    nx_shri(T0, 63);
    nx_add(T2, T0); /* the quotient, towards zero */
    if (!remainder) {
        if (k < 0) nx_neg(T2);
        store(T2, pc->a);
        return;
    }
    nx_imm(T0, d);
    nx_mul(T0, T2);
    nx_sub(T1, T0);
    store(T1, pc->a);
}

static void divide(Instr *pc, int remainder)
{
    load(T1, pc->c.i);
    nx_test(T1);
    give_if(NX_EQ, pc);
    nx_cmpi(T1, -1);
    give_if(NX_EQ, pc);
    load(T0, pc->b);
    nx_div();
    store(remainder ? T2 : T0, pc->a);
}

static void arithmetic(Instr *pc, int (*op)(int, int))
{
    load(T0, pc->b);
    give_if(op(T0, use(T1, pc->c.i)), pc);
    store(T0, pc->a);
}

static void compare(long x, long y)
{
    int r = use(T0, x);
    nx_cmp(r, use(T1, y));
}

static void set_bool(int cond, long to)
{
    nx_set(T0, cond);
    store(T0, to);
}

/* T0 = the element of a list (in slot xs) at the index in slot i; `past` when there is none */
static void element(long xs, long i, unsigned char **past)
{
    int l = use(T0, xs), x = use(T1, i);
    nx_ld(T2, l, L_LEN);
    nx_cmp(x, T2);
    *past = nx_jcc(NX_AE);
    nx_ld(T0, l, L_DATA);
    nx_lda(T0, T0, x);
}

/* A direct call: the frame op_call_fast makes, then the callee's code. */
static void call(Instr *pc)
{
    CompiledFn *callee = pc->c.p;
    long frame = F->slots * 8, slots = frame + FR_SLOTS;
    nx_lea(T0, SLOTS, slots + callee->slots * 8);
    nx_ldg(T1, &vstack_end);
    nx_cmp(T0, T1);
    give_if(NX_AE, pc);
    step(pc);
    for (long i = 0; i < callee->nparams; i++) nx_st(use(T0, pc->b + i * 8), SLOTS, slots + i * 8);
    long rest = callee->slots - callee->nparams;
    nx_imm(T0, 0);
    if (rest <= 16) {
        for (long i = callee->nparams; i < callee->slots; i++) nx_st(T0, SLOTS, slots + i * 8);
    } else {
        nx_lea(T2, SLOTS, slots + callee->nparams * 8 - 8);
        nx_imm(T1, rest);
        unsigned char *again = nx_p;
        nx_sta(T0, T2, T1);
        nx_subi(T1, 1);
        nx_patch(nx_jcc(NX_NE), again);
    }
    nx_st(T0, SLOTS, frame + FR_TARGS);
    nx_lea(T0, SLOTS, -FR_SLOTS);
    nx_st(T0, SLOTS, frame + FR_PARENT);
    if (callee->declared) nx_imm(T0, (long)callee->declared);
    else nx_ld(T0, SLOTS, FR_EFFECTS - FR_SLOTS);
    nx_st(T0, SLOTS, frame + FR_EFFECTS);
    nx_imm(T0, (long)callee->decl);
    nx_st(T0, SLOTS, frame + FR_FN);
    nx_imm(T0, (long)pc->node);
    nx_st(T0, SLOTS, frame + FR_CALL);
    nx_imm(T0, (long)pc);
    nx_st(T0, SLOTS, frame + FR_RPC);
    nx_sti(SLOTS, frame + FR_RDST, pc->a);
    nx_imm(T0, (long)callee);
    nx_st(T0, SLOTS, frame + FR_CODE);
    nx_addi(SLOTS, (int)slots);
    nx_callm(T0, CF_ENTRY);
    nx_subi(SLOTS, (int)slots);
    nx_st(T0, SLOTS, pc->a);
}

/* A call whose frame a helper makes. */
static void call_made(const void *helper, Instr *pc)
{
    long slots = F->slots * 8 + FR_SLOTS;
    step(pc);
    call_helper(helper, pc);
    nx_test(T0);
    fix(nx_jcc(NX_EQ), GIVE_STEP, pc);
    nx_addi(SLOTS, (int)slots);
    nx_callr(T0);
    nx_subi(SLOTS, (int)slots);
    nx_st(T0, SLOTS, pc->a);
}

/* map, filter, fold, any and all, back from f with its result in T0, also in its slot: what vm_hof does, when nothing
 * is unusual and there is a next element. Nothing has touched the frame f returned from but f, so its header
 * and captured values are still right: only the parameters are written. Otherwise to the helper, before
 * anything is done. pc: HOF_STEP. */
static void hof_again(Instr *pc, long slots)
{
    const int from = nx_slot_regs[0], i = nx_slot_regs[1], to = nx_slot_regs[2], n = nx_slot_regs[3], x = nx_slot_regs[4];
    long st = pc->b, op = pc->c.i;
    unsigned char *none = 0;
    if (pc->node->kind == N_CALL && pc->node->e.v) { /* (f is generic) */
        fix(nx_jmp(), TO, pc);
        return;
    }
    nx_ldg(T1, &fx_nacts);
    nx_test(T1);
    fix(nx_jcc(NX_NE), TO, pc);
    nx_ld(T2, SLOTS, st + 8);
    nx_ld(T1, T2, CL_TARGS);
    nx_test(T1);
    fix(nx_jcc(NX_NE), TO, pc);
    nx_ld(T1, T2, __builtin_offsetof(Closure, owner));
    nx_test(T1);
    fix(nx_jcc(NX_NE), TO, pc);
    nx_ld(T1, SLOTS, slots - FR_SLOTS + FR_CODE);
    nx_ld(x, T1, CF_AGAIN);
    nx_test(x);
    fix(nx_jcc(NX_EQ), TO, pc);

    nx_ld(from, SLOTS, st);
    if (op == B_MAP) {
        nx_ld(to, SLOTS, st + 16);
        nx_ld(i, to, L_LEN);
        nx_ld(T2, to, L_CAP);
        nx_cmp(i, T2);
        fix(nx_jcc(NX_GE), TO, pc);
    } else {
        nx_ld(i, SLOTS, st + 16);
    }
    if (op >= B_ANY) { /* decided: true for any, false for all */
        nx_test(T0);
        fix(nx_jcc(op == B_ANY ? NX_NE : NX_EQ), TO, pc);
    }
    nx_addi(i, 1);
    nx_ld(T2, from, L_LEN);
    nx_cmp(i, T2);
    fix(nx_jcc(NX_GE), TO, pc); /* that was the last */
    if (op == B_FILTER) {
        nx_test(T0);
        none = nx_jcc(NX_EQ);
        nx_ld(to, SLOTS, st + 24);
        nx_ld(n, to, L_LEN);
        nx_ld(T2, to, L_CAP);
        nx_cmp(n, T2);
        fix(nx_jcc(NX_GE), TO, pc);
        nx_patch(none, nx_p);
    }
    step(pc);
    if (op == B_MAP) {
        nx_ld(T2, to, L_DATA);
        nx_lea(T2, T2, -8);
        nx_sta(T0, T2, i);
        nx_st(i, to, L_LEN);
    } else {
        nx_st(i, SLOTS, st + 16);
    }
    if (op == B_FILTER) {
        nx_test(T0);
        none = nx_jcc(NX_EQ);
        nx_ld(T0, SLOTS, st + 32);
        nx_ld(T2, to, L_DATA);
        nx_sta(T0, T2, n);
        nx_addi(n, 1);
        nx_st(n, to, L_LEN);
        nx_patch(none, nx_p);
    }
    nx_ld(T2, from, L_DATA);
    nx_lda(T2, T2, i);
    if (op == B_FILTER || op == B_FOLD) nx_st(T2, SLOTS, st + 32);
    if (op == B_FOLD) nx_st(T0, SLOTS, slots);
    nx_st(T2, SLOTS, slots + (op == B_FOLD ? 8 : 0));
    nx_mov(T0, x);
}

/* map, filter, fold, any and all: this instruction and the next, HOF_STEP, where the interpreter can come back */
static void hof(Instr *pc)
{
    long slots = F->slots * 8 + FR_SLOTS;
    call_helper((void *)h_hof_init, pc);
    unsigned char *first = nx_jmp();
    at[pc + 1 - F->code] = nx_p;
    call_helper((void *)h_hof_step, pc + 1);
    nx_patch(first, nx_p);
    nx_test(T0);
    unsigned char *done = nx_jcc(NX_EQ), *next = nx_p;
    nx_addi(SLOTS, (int)slots);
    nx_callr(T0);
    nx_subi(SLOTS, (int)slots);
    nx_st(T0, SLOTS, pc->b + (pc->c.i == B_FILTER ? 40 : 24)); /* (vm_hof's rdst) */
    hof_again(pc + 1, slots);
    nx_patch(nx_jmp(), next);
    nx_patch(done, nx_p);
}

/* for c in text: the next character, then to `more`; `end` when there is none */
static void next_char(Instr *pc, Instr *more, unsigned char **end)
{
    int text = use(T0, pc->b), x = use(T1, pc->b + 8);
    nx_ld(T2, text, STR_LEN);
    nx_cmp(x, T2);
    *end = nx_jcc(NX_GE);
    step(pc);
    nx_mov(T2, text);
    nx_add(T2, x);
    nx_ldb(T2, T2, STR_DATA);
    nx_cmpi(T2, 0x80);
    unsigned char *wide = nx_jcc(NX_GE);
    nx_lea(T1, x, 1);
    store(T1, pc->b + 8);
    nx_imm(T0, (long)str_ones);
    nx_lda(T0, T0, T2);
    store(T0, pc->a);
    fix(nx_jmp(), TO, more);
    nx_patch(wide, nx_p);
    call_helper((void *)h_wide_char, pc);
    reload(live_at(more));
    fix(nx_jmp(), TO, more);
}

/* if a == the literal (or !=): to c */
static void jump_literal(Instr *pc, int when_equal)
{
    Str *y = pc->node->b.n->a.s;
    int x = use(T0, pc->a);
    unsigned char *differ = 0;
    nx_ld(T1, x, STR_LEN);
    nx_cmpi(T1, (int)y->len);
    if (when_equal) differ = nx_jcc(NX_NE);
    else fix(nx_jcc(NX_NE), TO, pc->c.p);
    if (!y->len) {
        if (when_equal) fix(nx_jmp(), TO, pc->c.p);
    } else if (y->len == 1) {
        nx_ldb(T1, x, STR_DATA);
        nx_cmpi(T1, (unsigned char)y->data[0]);
        fix(nx_jcc(when_equal ? NX_EQ : NX_NE), TO, pc->c.p);
    } else {
        call_helper((void *)h_eq_literal, pc);
        reload(live_at(pc->c.p) | live_at(pc + 1));
        nx_test(T0);
        fix(nx_jcc(when_equal ? NX_NE : NX_EQ), TO, pc->c.p);
    }
    if (differ) nx_patch(differ, nx_p);
}

static void emit(Instr *pc, int op)
{
    static const signed char order[] = {NX_LT, NX_LE, NX_GT, NX_GE, NX_EQ, NX_NE};
    Instr *to = pc->c.p;
    unsigned char *skip;
    int r;
    if (helper_of(op)) {
        call_helper(helper_of(op), pc);
        return;
    }
    switch (op) {
    case OPC_MOV: store(use(T0, pc->b), pc->a); return;
    case OPC_LOADK:
        nx_imm(T0, pc->c.i);
        store(T0, pc->a);
        return;

    case OP(ADD_INT): arithmetic(pc, nx_add); return;
    case OP(SUB_INT): arithmetic(pc, nx_sub); return;
    case OP(MUL_INT): arithmetic(pc, nx_mul); return;
    case OP(DIV_INT): divide(pc, 0); return;
    case OP(REM_INT): divide(pc, 1); return;
    case OPC_ADD_INT_K:
        load(T0, pc->b);
        give_if(nx_addi(T0, (int)pc->c.i), pc);
        store(T0, pc->a);
        return;
    case OPC_SUB_INT_K:
        load(T0, pc->b);
        give_if(nx_subi(T0, (int)pc->c.i), pc);
        store(T0, pc->a);
        return;
    case OPC_MUL_INT_K:
        give_if(nx_muli(T0, use(T0, pc->b), (int)pc->c.i), pc);
        store(T0, pc->a);
        return;
    case OPC_DIV_INT_K: divide_by(pc, pc->c.i, 0); return;
    case OPC_REM_INT_K: divide_by(pc, pc->c.i, 1); return;
    case OPC_NEG_INT:
        load(T0, pc->b);
        give_if(nx_neg(T0), pc);
        store(T0, pc->a);
        return;
    case OPC_NOT:
        load(T0, pc->b);
        nx_xori(T0, 1);
        store(T0, pc->a);
        return;
    case OPC_INC: /* (a loop's counter: can't overflow) */
        load(T0, pc->a);
        nx_addi(T0, 1);
        store(T0, pc->a);
        return;

    case OP(ADD_FLOAT):
    case OP(SUB_FLOAT):
    case OP(MUL_FLOAT):
    case OP(DIV_FLOAT):
        nx_float(op - OP(ADD_FLOAT), pc->a, pc->b, pc->c.i);
        if ((r = reg_of(pc->a)) >= 0) nx_ld(r, SLOTS, pc->a);
        return;
    case OPC_NEG_FLOAT:
        load(T0, pc->b);
        nx_flip(T0);
        store(T0, pc->a);
        return;
    case OP(LT_FLOAT): set_bool(nx_fless(pc->b, pc->c.i, 0), pc->a); return;
    case OP(LE_FLOAT): set_bool(nx_fless(pc->b, pc->c.i, 1), pc->a); return;
    case OP(GT_FLOAT): set_bool(nx_fless(pc->c.i, pc->b, 0), pc->a); return;
    case OP(GE_FLOAT): set_bool(nx_fless(pc->c.i, pc->b, 1), pc->a); return;

    case OP(LT_INT):
    case OP(LE_INT):
    case OP(GT_INT):
    case OP(GE_INT):
        compare(pc->b, pc->c.i);
        set_bool(order[op - OP(LT_INT)], pc->a);
        return;
    case OPC_EQ_INT:
    case OPC_NE_INT:
        compare(pc->b, pc->c.i);
        set_bool(op == OPC_EQ_INT ? NX_EQ : NX_NE, pc->a);
        return;
    case OPC_JLT:
    case OPC_JLE:
    case OPC_JGT:
    case OPC_JGE:
    case OPC_JEQ:
    case OPC_JNE:
        compare(pc->a, pc->b);
        fix(nx_jcc(order[op - OPC_JLT]), TO, to);
        return;
    case OPC_JLT_K:
    case OPC_JLE_K:
    case OPC_JGT_K:
    case OPC_JGE_K:
    case OPC_JEQ_K:
    case OPC_JNE_K:
        nx_cmpi(use(T0, pc->a), pc->b);
        fix(nx_jcc(order[op - OPC_JLT_K]), TO, to);
        return;
    case OPC_JMP: fix(nx_jmp(), TO, to); return;
    case OPC_JT:
    case OPC_JF:
        nx_test(use(T0, pc->b));
        fix(nx_jcc(op == OPC_JT ? NX_NE : NX_EQ), TO, to);
        return;
    case OPC_JTAG_NE:
        nx_ld32(T0, use(T0, pc->b), V_TAG);
        nx_cmpi(T0, pc->a);
        fix(nx_jcc(NX_NE), TO, to);
        return;

    case OPC_TICK: step(pc); return;
    case OPC_FOR_RANGE:
        r = use(T0, pc->b);
        nx_cmp(r, use(T1, pc->b + 8));
        fix(nx_jcc(NX_GE), TO, to);
        step(pc);
        store(r, pc->a);
        return;
    case OPC_FOR_STEP:
        load(T0, pc->b);
        nx_addi(T0, 1);
        nx_cmp(T0, use(T1, pc->b + 8));
        skip = nx_jcc(NX_GE);
        step(pc);
        store(T0, pc->b);
        store(T0, pc->a);
        fix(nx_jmp(), TO, to);
        nx_patch(skip, nx_p);
        store(T0, pc->b);
        return;
    case OPC_FOR_LIST:
        element(pc->b, pc->b + 8, &skip);
        fix(skip, TO, to);
        step(pc);
        store(T0, pc->a);
        return;
    case OPC_FOR_LIST_STEP:
        load(T1, pc->b + 8);
        nx_addi(T1, 1);
        r = use(T0, pc->b);
        nx_ld(T2, r, L_LEN);
        nx_cmp(T1, T2);
        skip = nx_jcc(NX_GE);
        step(pc);
        nx_ld(T0, r, L_DATA);
        nx_lda(T0, T0, T1);
        store(T1, pc->b + 8);
        store(T0, pc->a);
        fix(nx_jmp(), TO, to);
        nx_patch(skip, nx_p);
        store(T1, pc->b + 8);
        return;
    case OPC_FOR_STR: /* its character, then the next instruction; at the end: to c */
        next_char(pc, pc + 1, &skip);
        fix(skip, TO, to);
        return;
    case OPC_FOR_STR_STEP: /* its character, then to c; at the end: the next instruction */
        next_char(pc, to, &skip);
        nx_patch(skip, nx_p);
        return;
    case OPC_FOR_VALUE:
        if (!FOR_KEYS(pc->node)) {
            element(pc->b, pc->a - 8, &skip);
            fix(skip, TO, to);
            store(T0, pc->a);
            return;
        }
        call_helper((void *)h_for_value, pc);
        reload(live_at(to) | live_at(pc + 1));
        nx_test(T0);
        fix(nx_jcc(NX_EQ), TO, to);
        return;

    case OPC_LEN: /* (a str, a list and a map have it at the same place) */
        nx_ld(T0, use(T0, pc->b), L_LEN);
        store(T0, pc->a);
        return;
    case OPC_GET_FIELD:
        nx_ld(T0, use(T0, pc->b), pc->c.i);
        store(T0, pc->a);
        return;
    case OPC_SET_FIELD:
        r = use(T0, pc->a);
        nx_st(use(T1, pc->b), r, pc->c.i);
        return;
    case OPC_PAYLOAD:
        nx_ld(T0, use(T0, pc->b), V_PAY);
        store(T0, pc->a);
        return;
    case OPC_SET_PAYLOAD:
        r = use(T0, pc->a);
        nx_st(use(T1, pc->b), r, V_PAY);
        return;
    case OPC_INDEX_LIST:
        element(pc->b, pc->c.i, &skip);
        fix(skip, GIVE, pc);
        store(T0, pc->a);
        return;
    case OPC_SET_INDEX_LIST: {
        int l = use(T0, pc->a), x = use(T1, pc->b);
        nx_ld(T2, l, L_LEN);
        nx_cmp(x, T2);
        give_if(NX_AE, pc);
        nx_ld(T0, l, L_DATA);
        nx_sta(use(T2, pc->c.i), T0, x);
        return;
    }
    case OPC_LIST_PUSH:
    case OPC_PUSH:
        r = use(T0, pc->a);
        nx_ld(T1, r, L_LEN);
        nx_ld(T2, r, L_CAP);
        nx_cmp(T1, T2);
        skip = nx_jcc(NX_GE);
        nx_addi(T1, 1);
        nx_st(T1, r, L_LEN);
        nx_ld(T2, r, L_DATA);
        nx_lea(T2, T2, -8);
        nx_sta(use(T0, pc->b), T2, T1);
        fix(nx_jmp(), TO, pc + 1);
        nx_patch(skip, nx_p); /* full: it grows */
        call_helper((void *)h_push, pc);
        reload(live_at(pc + 1));
        return;
    case OPC_INDEX_BYTES: {
        int bytes = use(T0, pc->b), x = use(T1, pc->c.i);
        nx_ld(T2, bytes, STR_LEN);
        nx_cmp(x, T2);
        give_if(NX_AE, pc);
        nx_mov(T2, bytes);
        nx_add(T2, x);
        nx_ldb(T0, T2, STR_DATA);
        store(T0, pc->a);
        return;
    }
    case OPC_JEQ_STR_K: jump_literal(pc, 1); return;
    case OPC_JNE_STR_K: jump_literal(pc, 0); return;

    case OPC_CALL_PURE: /* while its results are remembered: the interpreter's; then a plain call */
        nx_imm(T0, (long)&((CompiledFn *)pc->c.p)->credit);
        nx_ld(T0, T0, 0);
        nx_cmpi(T0, 0);
        give_if(NX_GT, pc);
        call(pc);
        return;
    case OPC_CALL_FAST: call(pc); return;
    case OPC_CALL_GENERIC: call_made((void *)h_generic, pc); return;
    case OPC_CALL_VALUE: call_made((void *)h_value, pc); return;
    case OPC_TRY: /* an err is the function's result */
        load(T0, pc->b);
        nx_ld32(T1, T0, V_TAG);
        nx_test(T1);
        skip = nx_jcc(NX_EQ);
        nx_ret();
        nx_patch(skip, nx_p);
        nx_ld(T0, T0, V_PAY);
        store(T0, pc->a);
        return;
    case OPC_RET_PURE: /* a tagged frame's result is remembered: the interpreter's */
        nx_ld(T0, SLOTS, FR_RDST - FR_SLOTS);
        nx_cmpi(T0, -1);
        give_if(NX_LT, pc);
        /* fallthrough */
    case OPC_RET:
        if (pc->b < 0) nx_imm(T0, 0);
        else load(T0, pc->b);
        nx_ret();
        return;
    case OPC_HOF_INIT: hof(pc); return;
    case OPC_HOF_STEP: return; /* (made with HOF_INIT) */
    default: fix(nx_jmp(), GIVE, pc); return;
    }
}

/* ---- one function ---- */

/* The opcode of a handler. */
static int opcode(void *handler)
{
    static signed char seen[1024]; /* opcode + 1, by the handler's address */
    unsigned long h = (unsigned long)handler, k = (h ^ h >> 10) & 1023;
    if (seen[k] && vm_ops[seen[k] - 1] == handler) return seen[k] - 1;
    for (int o = 0; o < OPC_COUNT; o++)
        if (vm_ops[o] == handler) {
            seen[k] = (signed char)(o + 1);
            return o;
        }
    return OPC_CALL; /* (none: left to the interpreter) */
}

static long target(long i)
{
    return (Instr *)F->code[i].c.p - F->code;
}

/* The slots used most get the registers, a use in a loop counting eight times per loop. */
static void choose_registers(void)
{
    long n = F->n;
    for (long i = 0; i < F->slots; i++) score[i] = 0, reg_index[i] = -1;
    /* depth, by where the backward jumps go: live[] is free until the liveness pass */
    for (long i = 0; i <= n; i++) live[i] = 0, is_target[i] = 0;
    for (long i = 0; i < n; i++)
        if (uses_of[i].jumps) {
            is_target[target(i)] = 1;
            if (target(i) <= i) live[target(i)]++, live[i + 1]--; /* (unsigned: goes round and back) */
        }
    unsigned depth = 0;
    for (long i = 0; i < n; i++) {
        depth += live[i];
        const Uses *u = uses_of + i;
        if (u->form != INLINE && u->form != MIXED) continue;
        for (int k = 0; k < 3; k++)
            if (u->read[k] >= 0) score[u->read[k] / 8] += 1L << 3 * (depth < 10 ? depth : 10);
    }
    for (nregs = 0; nregs < NX_REGS; nregs++) {
        long best = -1;
        for (long i = 0; i < F->slots; i++)
            if (reg_index[i] < 0 && score[i] > 1 && (best < 0 || score[i] > score[best])) best = i;
        if (best < 0) return;
        reg_index[best] = (signed char)nregs;
        reg_slot[nregs] = best;
    }
}

/* live[i]: the registers whose values are still read from instruction i on, before a helper or a call. */
static void find_live(void)
{
    for (long i = 0; i <= F->n; i++) live[i] = 0;
    for (int again = 1; again;) {
        again = 0;
        for (long i = F->n - 1; i >= 0; i--) {
            int op = op_of[i];
            const Uses *u = uses_of + i;
            unsigned m = 0;
            if (u->form == INLINE || u->form == MIXED) {
                if (op != OPC_JMP && op != OPC_RET && op != OPC_RET_PURE) m = live[i + 1];
                if (u->jumps) m |= live[target(i)];
                for (int k = 0; k < 2; k++) m &= ~mask_of(u->wrote[k]);
                /* a jump out of a loop's instruction leaves what it would have written as it was */
                if (u->jumps && u->wrote[0] >= 0) m |= (live[i + 1] | live[target(i)]) & (mask_of(u->wrote[0]) | mask_of(u->wrote[1]));
                for (int k = 0; k < 3; k++) m |= mask_of(u->read[k]);
            } else if (u->form == CALLS && calls_native(op)) {
                for (long k = 0; k < ((CompiledFn *)F->code[i].c.p)->nparams; k++) m |= mask_of(F->code[i].b + k * 8);
            }
            if (m != live[i]) live[i] = m, again = 1;
        }
    }
}

/* Makes F's code at nx_p. 0 when there is no room, or when a conditional jump might not reach its target. */
static int make(void)
{
    long n = F->n;
    const unsigned char *end = limit - nx_p < NX_REACH - 0x4000 ? limit : nx_p + NX_REACH - 0x4000;
    for (long i = 0; i < n; i++) {
        op_of[i] = (signed char)opcode(F->code[i].handler);
        uses_of[i] = uses(F->code + i, op_of[i]);
    }
    for (long i = 0; i < n; i++)
        if (uses_of[i].jumps && (target(i) < 0 || target(i) >= n)) return 0;
    choose_registers();
    find_live();
    nfixes = 0;
    for (long i = 0; i < n; i++) {
        if (nx_p > end) return 0;
        if (op_of[i] != OPC_HOF_STEP) at[i] = nx_p;
        emit(F->code + i, op_of[i]);
        if (uses_of[i].form == CALLS && op_of[i] != OPC_HOF_INIT) reload(live[i + 1]);
    }
    /* out of the way: what gives an instruction to the interpreter */
    unsigned char *last = 0;
    for (long k = 0; k < nfixes; k++) {
        Place *f = fixes + k;
        if (nx_p > end) return 0;
        if (f->kind == TO) {
            nx_patch(f->at, at[f->to - F->code]);
            continue;
        }
        if (!k || f[-1].kind != f->kind || f[-1].to != f->to) { /* (one for neighbours that do the same) */
            last = nx_p;
            if (f->kind == GIVE_STEP) nx_subi(STEPS, 1);
            nx_imm(T0, (long)f->to);
            nx_patch(nx_jmp(), way_out);
        }
        nx_patch(f->at, last);
    }
    /* where the interpreter can come in: the first instruction, the targets of jumps, and after what it
       ran itself */
    for (long i = 0; i < n; i++) {
        F->nat[i] = 0;
        int last_op = i ? op_of[i - 1] : 0;
        int after = i && (uses_of[i - 1].form == HAND || calls_native(last_op) || last_op == OPC_CALL_GENERIC ||
                          last_op == OPC_CALL_VALUE || op_of[i] == OPC_HOF_STEP);
        if (uses_of[i].form == HAND || !(!i || is_target[i] || after)) continue;
        if (nx_p > end) return 0;
        F->nat[i] = nx_p;
        reload(live[i]);
        nx_patch(nx_jmp(), at[i]);
    }
    return 1;
}

/* F's code for hof_again. */
static void enter_again(void)
{
    if (F->decl->kind != N_LAMBDA || F->slots > 64 || nx_p > limit) return;
    Vec *caps = F->decl->a.n->b.fx->caps;
    F->again = nx_p;
    for (long i = F->nparams; i < F->slots; i++) {
        long k = 0;
        while (caps && k < caps->n && ((Capture *)caps->data[k].p)->inner != i) k++;
        if (!caps || k == caps->n) nx_sti(SLOTS, i * 8, 0);
    }
    nx_patch(nx_jmp(), F->entry);
}

static long native_from, native_to; /* the functions' code, without the way in and out */

/* The running frame when the signal whose ucontext this is came in native code, else 0: there cur_frame is
 * only right at a call of a helper, and the frame is in a register. */
long native_frame(void *context)
{
    long pc = *(long *)((char *)context + UC_PC);
    return pc >= native_from && pc < native_to ? *(long *)((char *)context + UC_SLOTS) - FR_SLOTS : 0;
}

/* Makes native code for every function, and puts `enter`, the handler that goes there, where the
 * interpreter can. Without effect when the system refuses to make memory executable. */
void native_start(CompiledFn *fns, void *enter)
{
    if (tr_on || cov_on || opt_mutate) return; /* these watch each instruction */
    long most = 0, most_slots = 0, total = 0, count = 0;
    for (CompiledFn *f = fns; f; f = f->next) {
        count++;
        total += f->n;
        if (f->n > most) most = f->n;
        if (f->slots > most_slots) most_slots = f->slots;
    }
    if (!count || most_slots > 1 << 24) return;
    /* an average of 192 bytes an instruction (measured: about 80), 32 for a function left out; pages
       that are not written cost nothing */
    long size = (total * 192 + count * 32 + 0x20000) & ~0xFFFL;
    long scratch_size = (most + 2) * (long)(1 + sizeof *uses_of + sizeof *live + 1 + sizeof *at + 6 * sizeof *fixes) + most_slots * 9 + 64;
    if (size > NX_SPAN) return; /* (a program of 700,000 instructions on ARM64) */
    unsigned char *code = sys_map(size), *scratch = code ? sys_map(scratch_size) : 0;
    if (!scratch) {
        if (code) sys_unmap(code, size);
        return;
    }
    at = (unsigned char **)scratch;
    fixes = (Place *)(at + most + 2);
    score = (long *)(fixes + 6 * (most + 2));
    live = (unsigned *)(score + most_slots);
    uses_of = (Uses *)(live + most + 2);
    op_of = (signed char *)(uses_of + most + 2);
    is_target = (unsigned char *)op_of + most + 2;
    reg_index = (signed char *)is_target + most + 2;

    str_one(0); /* (makes str_ones) */
    nx_p = code;
    way_out = nx_entry(FR_SLOTS);
    unsigned char *first = nx_p;
    limit = code + size - count * 32 - 0x4000; /* (more than any one instruction takes) */
    for (F = fns; F; F = F->next) {
        F->orig = c_code_alloc(F->n * 8);
        F->nat = c_code_alloc(F->n * 8);
        for (long i = 0; i < F->n; i++) F->orig[i] = F->code[i].handler;
        unsigned char *start = nx_p;
        if (make()) {
            F->entry = F->nat[0];
        } else {
            nx_p = start;
            for (long i = 0; i < F->n; i++) F->nat[i] = 0;
        }
        if (!F->entry) { /* native calls of it go to the interpreter */
            F->entry = nx_p;
            nx_imm(T0, (long)F->code);
            nx_patch(nx_jmp(), way_out);
        }
        enter_again();
    }
    sys_unmap(scratch, scratch_size);
    long used = (nx_p - code + 0xFFF) & ~0xFFFL;
    if (used < size) sys_unmap(code + used, size - used);
    __builtin___clear_cache((char *)code, (char *)nx_p); /* (nothing to do on x86-64) */
    if (!sys_make_executable(code, used)) { /* never writable and executable at once */
        sys_unmap(code, used);
        return;
    }
    native_go = (NativeEntry)(void *)code;
    native_from = (long)first;
    native_to = (long)nx_p;
    for (CompiledFn *f = fns; f; f = f->next)
        for (long i = 0; i < f->n; i++)
            if (f->nat[i]) f->code[i].handler = enter;
}
#else
long native_frame(void *context)
{
    (void)context;
    return 0;
}

void native_start(CompiledFn *fns, void *enter)
{
    (void)fns;
    (void)enter;
}
#endif
