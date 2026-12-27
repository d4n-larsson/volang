/* Spec 140: results of pure calls remembered. A call of a repeatable function (same arguments, same
 * result, nothing else done) that returned before with these arguments takes the result from a table.
 *
 * Which functions: decided on the compiled code (pure_calls_link), where every call and builtin is an
 * instruction. Whether it pays can't be known in advance, so each function has a budget to lose
 * (CompiledFn.credit): a miss costs, a hit pays back the steps its result took. At 0 its calls are plain
 * calls for the rest of the run.
 *
 * The table is lossy and direct-mapped: a collision costs a recomputation. A hit compares the whole key.
 * It lies in the code region, which the collector never scans: keys and results are numbers and bools, by
 * their bits. (Strings were built and dropped: they cost short programs more than they saved, results.md.) */
#include "vo.h"

#define PC_ENTRIES 65536 /* at most: 64 bytes each, 4 MiB reserved */
#define PC_FIRST 1024 /* at first: a short program would pay more for touching new pages than it saves */
#define PC_CREDIT 4096
#define PC_CREDIT_MAX 16384

typedef struct PureEntry {
    CompiledFn *cf;   /* 0: empty, or the call that will fill it still runs */
    CompiledFn *runs; /* while the call runs: its function */
    long cost;        /* the steps the result took. While the call runs: steps when it started */
    long val;
    long key[PURE_ARGS];
} PureEntry;
_Static_assert(sizeof(PureEntry) == 64, "one cache line");

static PureEntry *pc_tab;
static unsigned long pc_size = PC_FIRST; /* entries in use: four times as many once pc_size / 16 results were lost to another */
static unsigned long pc_lost;

/* ---- at run time ---- */

static inline unsigned long pc_mix(unsigned long h, unsigned long x)
{
    h = (h ^ x) * 0x9E3779B97F4A7C15UL; /* (2^64 / the golden ratio) */
    return h ^ h >> 32;
}

int pure_found;
long pure_val;

/* The call at pc, made from frame, of a function whose results are remembered. A result found: 0, with
 * pure_found 1 and the result in pure_val. Else the callee's frame, set up as OPC_CALL_FAST does, with the
 * entry's index in the upper half of rdst so that its return finds the entry (pure_call_store). A frame
 * that does not fit: 0, with pure_found 0. (Results in globals: an address of a local of vm_run would
 * keep that local in memory for every instruction.) */
__attribute__((noinline))
Frame *pure_call(Instr *pc, Frame *frame)
{
    CompiledFn *cf = pc->c.p;
    long *args = (long *)((char *)frame->slots + pc->b);
    unsigned long h = (unsigned long)cf;
    long n = cf->nparams;
    for (long i = 0; i < n; i++) h = pc_mix(h, (unsigned long)args[i]);
    unsigned long at = h & (pc_size - 1);
    PureEntry *e = &pc_tab[at];
    if (e->cf == cf) {
        long i = 0;
        while (i < n && e->key[i] == args[i]) i++;
        if (i == n) {
            cf->credit += e->cost;
            if (cf->credit > PC_CREDIT_MAX) cf->credit = PC_CREDIT_MAX;
#ifdef VO_PROFILE
            cf->hits++;
#endif
            pure_found = 1;
            pure_val = e->val;
            return 0;
        }
    }
#ifdef VO_PROFILE
    cf->misses++;
#endif
    cf->credit--;
    if (e->cf && ++pc_lost > pc_size / 16 && pc_size < PC_ENTRIES) {
        pc_size *= 4; /* (most entries are no longer found where they are: recomputed, not wrong) */
        pc_lost = 0;
    }
    e->cf = 0;
    e->runs = cf;
    e->cost = steps;
    for (long i = 0; i < n; i++) e->key[i] = args[i];
    pure_found = 0;
    Frame *nf = (Frame *)vsp;
    long *end = (long *)nf->slots + cf->slots;
    if ((unsigned long)end >= (unsigned long)vstack_end) return 0;
    vsp = (long)end;
    for (long i = 0; i < n; i++) nf->slots[i].i = args[i];
    for (long *p = (long *)nf->slots + n; p < end; p++) *p = 0;
    nf->parent = frame;
    nf->fn = cf->decl;
    nf->call = pc->node;
    nf->targs = 0;
    nf->code = cf;
    nf->rpc = pc;
    nf->rdst = pc->a | (long)((0x80000000UL | at) << 32); /* (the top bit: never a slot alone, nor a heap address) */
    nf->effects = cf->declared ? cf->declared : frame->effects;
    return nf;
}

/* A tagged frame returns r: its entry is filled, unless another call has taken it since. */
__attribute__((noinline))
void pure_call_store(Frame *f, long r)
{
    CompiledFn *cf = f->code;
    PureEntry *e = &pc_tab[(unsigned long)f->rdst >> 32 & 0x7FFFFFFF];
    if (e->cf || e->runs != cf) return;
    for (long i = 0; i < cf->nparams; i++)
        if (e->key[i] != f->slots[i].i) return; /* (parameters are read-only: they are still the arguments) */
    e->cost = steps - e->cost + 1;
    e->val = r;
    e->cf = cf;
}

/* ---- which functions (at the end of compile_program) ---- */

static int pc_is(Instr *i, int op)
{
    return i->handler == ((void **)c_ops)[op];
}

/* 1 for a type whose values compare by their bits. */
static int pc_type(Type *t)
{
    return t && (t->kind == TY_INT || t->kind == TY_FLOAT || t->kind == TY_BOOL);
}

/* 0 when f's own code makes it unrepeatable, given what is known of the functions it calls. */
static int pc_code_repeats(CompiledFn *f)
{
    for (Instr *i = f->code; i < f->code + f->n; i++) {
        if (pc_is(i, OPC_CALL_FAST)) {
            if (!((CompiledFn *)i->c.p)->repeats) return 0;
        } else if (pc_is(i, OPC_CALL_GENERIC)) {
            CompiledFn *g = ((GenericSite *)i->c.p)->decl->a.n->b.fx->code;
            if (!g || !g->repeats) return 0;
        } else if (pc_is(i, OPC_CALL_BUILTIN)) {
            if (!builtin_repeats(i->node->d.i)) return 0;
        } else if (pc_is(i, OPC_CALL_VALUE) || pc_is(i, OPC_HOF_INIT) || pc_is(i, OPC_CALL)) {
            return 0; /* a function value: its function is not known; OPC_CALL: a function without code */
        }
    }
    return 1;
}

/* 1 when f may be repeatable before its code is read: a named function without effects, outside the
 * modules that handle secrets (a hit is faster than a miss, so its time would tell what was seen before). */
static int pc_may_repeat(CompiledFn *f)
{
    if (f->decl->kind != N_FN || !f->decl->a.n) return 0;
    Fx *fx = f->decl->a.n->b.fx;
    if (!fx || (fx->declared && fx->declared->mask) || (fx->required && fx->required->mask)) return 0;
    FileRec *file = file_get((int)f->decl->file);
    return !file->std || !(str_eq_cstr(file->path, "std/crypto.vo") || str_eq_cstr(file->path, "std/security.vo"));
}

/* 1 when a call of f costs more than a lookup: its code has a loop or a call. */
static int pc_worth(CompiledFn *f)
{
    for (Instr *i = f->code; i < f->code + f->n; i++)
        if (pc_is(i, OPC_CALL_FAST) || pc_is(i, OPC_CALL_PURE) || pc_is(i, OPC_CALL_GENERIC) ||
            (i->c.i >= (long)f->code && i->c.i <= (long)i))
            return 1;
    return 0;
}

/* The call instruction's callee gets a budget, if its results are to be remembered (decided once). */
static void pc_decide(CompiledFn *f, Type *ret)
{
    if (f->decided) return;
    f->decided = 1;
    Vec *params = f->decl->b.v;
    Fx *fx = f->decl->a.n->b.fx;
    if (!f->repeats || !params->n || params->n > PURE_ARGS || (fx->tparams && fx->tparams->n) || !pc_type(ret)) return;
    for (long i = 0; i < params->n; i++)
        if (!pc_type(((Node *)vec_get(params, i))->type)) return;
    if (!pc_worth(f)) return;
    if (!pc_tab) pc_tab = (PureEntry *)(((unsigned long)c_code_alloc((PC_ENTRIES + 1) * (long)sizeof(PureEntry)) + 63) & ~63UL);
    f->credit = PC_CREDIT;
    for (Instr *i = f->code; i < f->code + f->n; i++)
        if (pc_is(i, OPC_RET)) i->handler = ((void **)c_ops)[OPC_RET_PURE];
}

/* After the direct calls are linked: the calls whose results are remembered become OPC_CALL_PURE.
 * Not when the calls themselves are watched (--trace, coverage, mutation). */
void pure_calls_link(CompiledFn *fns)
{
    if (tr_on || cov_on || opt_mutate) return;
    for (CompiledFn *f = fns; f; f = f->next) f->repeats = pc_may_repeat(f);
    for (int changed = 1; changed;) {
        changed = 0;
        for (CompiledFn *f = fns; f; f = f->next)
            if (f->repeats && !pc_code_repeats(f)) f->repeats = 0, changed = 1;
    }
    for (CompiledFn *f = fns; f; f = f->next)
        for (Instr *i = f->code; i < f->code + f->n; i++)
            if (pc_is(i, OPC_CALL_FAST)) {
                CompiledFn *g = i->c.p;
                pc_decide(g, i->node->type);
                if (g->credit) i->handler = ((void **)c_ops)[OPC_CALL_PURE];
            }
}
