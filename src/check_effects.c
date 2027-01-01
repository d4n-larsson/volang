/* Effect checking per function and test (research §3, §10; ported from src/check_effects.s,
 * spec 008).
 *
 * Each function and test has a side record FX (data-model.md): the declared set (from `uses`),
 * the direct set (builtins called in the body, as "any scope" bits) and the computed requirement.
 * Calls to user functions are recorded as edges while bodies are checked; after a file's bodies,
 * the requirement is the least fixpoint need(f) = direct(f) ∪ ⋃ (declared(g) ∪ need(g)) over its
 * calls f→g. Imports are checked before their importers, so imported requirements are final. */
#include "vo.h"

Fx *ck_fx;             /* FX of the function or test being checked, or 0 */
static Vec *ck_edges;  /* call edges of the current file */
static Vec *all_edges; /* call edges of the whole program */
static Vec *all_passes; /* spec 162: its calls that bind effect parameters */
static Vec *ck_lits;   /* spec 013 (L1): {fx, literal node, bit} for literal targets of the current file */
static EffSet *fx_written(Node *uses, Vec *names, long *sets);

/* A call edge: {caller FX, callee decl, call node}. */
typedef struct Edge {
    Fx *caller;
    Node *callee;
    Node *call;
} Edge;
CHECK_SIZE(Edge, 24);

/* Spec 057 (research R6): for each function and test of the file, the scopes its file effects were
 * needed in for literal paths (a file's directory, a directory as written), and the file effects it
 * needed otherwise (a path known only at run time, a callee declaring the effect unscoped, a library
 * function that is no literal target). E0501's fix scopes an effect needed only for literal paths. */
#define EF_FILES (EF_FREAD | EF_FWRITE | EF_FDELETE)
typedef struct Own {
    Fx *fx;
    EffSet *scopes;
    unsigned long other;
} Own;
static Vec *ck_own;

static Own *own_find(Fx *fx)
{
    for (long i = 0; ck_own && i < ck_own->n; i++) {
        Own *o = vec_get(ck_own, i);
        if (o->fx == fx) return o;
    }
    return 0;
}

static Own *own_of(Fx *fx)
{
    Own *o = own_find(fx);
    if (o) return o;
    if (!ck_own) ck_own = vec_new();
    o = alloc(sizeof(Own));
    o->fx = fx;
    o->scopes = es_new(0);
    vec_push(ck_own, o);
    return o;
}

/* The current function needs these file effects for something other than a literal path. */
static void own_other(unsigned long bits)
{
    if (ck_fx && (bits & EF_FILES)) own_of(ck_fx)->other |= bits & EF_FILES;
}

/* The current function needs bit for the path arg: its scope when arg is a literal a scope can name. */
static void own_literal(Node *arg, long bit, int file_target)
{
    if (!ck_fx) return;
    Own *o = own_of(ck_fx);
    if (arg->kind != N_STR) {
        o->other |= (unsigned long)bit;
        return;
    }
    Str *scope = arg->a.s;
    if (file_target) { /* its directory: "data/a.txt" is "data/", "a.txt" is "./" */
        long slash = scope->len;
        while (slash > 0 && scope->data[slash - 1] != '/') slash--;
        scope = slash ? str_new(scope->data, slash) : str_from_cstr("./");
    } else if (scope->len && scope->data[scope->len - 1] != '/') { /* a directory: shown as one (spec 113) */
        scope = msg("$1/", scope, 0, 0);
    }
    if (!es_add_scope(o->scopes, bit, scope)) o->other |= (unsigned long)bit; /* absolute or "..": unscoped */
}

/* Effect bit per builtin id (check_expr.c builtin_names); 0 = pure. */
const unsigned short builtin_effects[B_LAST + 1] = {
    [1] = EF_CONSOLE, [2] = EF_CONSOLE, [3] = EF_CONSOLE, [4] = EF_INPUT, [5] = EF_INPUT,
    [6] = EF_FREAD,   [7] = EF_FWRITE,  [10] = EF_CLOCK,  [40] = EF_ENV,  [41] = EF_RANDOM,
    [53] = EF_NET, /* __http_exchange */
    [B_HTTPS] = EF_NET, /* spec 019: __https_exchange */
    [56] = EF_SERVE, [57] = EF_SERVE, [58] = EF_SERVE, /* spec 011: __serve_listen, __serve_next, __serve_reply */
    [B_STDIN_BYTES] = EF_INPUT, [B_STDOUT_BYTES] = EF_CONSOLE, [B_RUN_BYTES] = EF_PROCESS, /* spec 021 */
    [B_SLEEP] = EF_CLOCK, /* spec 022 */
    [B_ADVANCE] = EF_CLOCK, /* spec 105 */
    [B_FLUSH] = EF_CONSOLE, /* spec 163 */
    [B_ELAPSED] = EF_CLOCK, [B_STDIN_LINE] = EF_INPUT, /* spec 164 */
    [B_SERVE_WORKERS] = EF_SERVE, /* spec 028 */
    [B_ENTROPY] = EF_ENTROPY, /* spec 035 */
    [B_SEAL] = EF_ENTROPY, /* spec 150 */
    [B_LOCAL_TZ] = EF_CLOCK, /* spec 048 */
    [B_LOG] = EF_LOG, [B_METRIC] = EF_LOG, /* spec 055 */
    [B_SHARED_TAKE] = EF_SHARED, /* spec 149 */
    [B_WINDOW] = EF_WINDOW, /* spec 167 */
    [B_SERVE_TAKE] = EF_SERVE, /* spec 063 */
    [B_SERVE_HOLD] = EF_SERVE, [B_SERVE_BACKGROUND] = EF_SERVE, /* spec 070 */
    [B_SERVE_HELD] = EF_SERVE, /* spec 071 */
    [B_SERVE_TEARDOWN] = EF_SERVE, /* spec 072 (__serve_stopping: by operation) */
    [B_SERVE_ROOMS] = EF_SERVE, /* spec 073 (__room_state: pure) */
    [B_FS_BLOCK] = EF_FREAD, [B_FS_LINES] = EF_FREAD, [B_PROC_START] = EF_PROCESS, /* spec 040 */
    [B_TLS_LOAD] = EF_FREAD, /* spec 083: reads the pair (scoped at run time, as a read) */
    [B_RUN] = EF_PROCESS,
    [B_RUN_DETACHED] = EF_PROCESS, /* spec 087 */ /* spec 017; __fs's effect depends on the operation: checked in src/fs.c */
};

#define M_MISSING "`$1` does not declare $2, which it needs."
#define M_NARROW "`$1` declares too narrow a scope: it needs $2."

/* The FX record of a function or test, or 0 (anything else, or a function without a name). */
Fx *item_fx(Node *item)
{
    if (item->kind == N_FN || item->kind == N_LAMBDA) /* anonymous functions have the same layout */
        return item->a.n ? item->a.n->b.fx : 0;
    if (item->kind != N_TEST) return 0;
    if (!item->d.fx) {
        Fx *fx = alloc(FX_SIZE);
        item->d.fx = fx;
        fx->uses = item->c.n;
    }
    return item->d.fx;
}

/* Builds the declared set from the `uses` clause. */
void fx_declare(Node *item)
{
    Fx *fx = item_fx(item);
    if (!fx) return;
    fx->direct = es_new(0);
    fx->required = 0;
    fx->declared = fx_build_set(fx->uses, fx);
}

/* Spec 086: whether a "home:" scope names nothing under it ("home:", "home:./", "home:."). */
static int is_whole_home(Str *s)
{
    for (long i = 5; i < s->len; i++) /* every component empty or "." */
        if (s->data[i] == '.' ? i + 1 < s->len && s->data[i + 1] != '/' : s->data[i] != '/') return 0;
    return 1;
}

/* The set a `uses` clause (or 0) declares: E0506 for invalid scopes, E0509 for unknown names
 * (and FX_BAD on fx, when given, so its effect reports are skipped). */
EffSet *fx_build_set(Node *uses, Fx *fx)
{
    EffSet *set = es_new(0);
    if (!uses) return set;
    Vec *effects = uses->a.v;
    for (long i = 0; i < effects->n; i++) {
        Node *eff = vec_get(effects, i);
        long bit = eff->a.i;
        if (!bit) {
            if (eff->c.n) { /* an effect parameter or an effect set in scope? */
                Sym *s = scope_find(eff->c.n->a.s);
                if (s && s->kind == SYM_TPARAM && s->type->b.i == TPC_EFFECTS) {
                    es_add_evar(set, s->type);
                    continue;
                }
                if (s && s->kind == SYM_EFFECTS) { /* spec 030: its effects, expanded */
                    eff->e.p = s->decl; /* (vo doc: the clause names a set) */
                    q_note_sym(s, eff->c.n, RR_USE);
                    EffSet *sub = fx_set_of(s->decl, eff);
                    if (s->decl->d.i == 3 && fx) fx->bad = 1; /* errors inside it: reported there */
                    set = es_union(set, sub);
                    continue;
                }
            }
            if (fx) fx->bad = 1;
            fx_unknown_effect(eff);
            continue;
        }
        Vec *scopes = eff->b.v;
        if (!scopes) {
            if (bit == EF_PROCESS && !file_get((int)eff->file)->std) { /* spec 017: every program is too much */
                if (fx) fx->bad = 1;
                ck_err("E0512", eff, str_from_cstr("`process` needs the programs it may run: write `process(\"NAME\")`."));
                continue;
            }
            set->mask |= (unsigned long)bit;
            continue;
        }
        for (long j = 0; j < scopes->n; j++) {
            Node *sc = vec_get(scopes, j);
            if (!const_literal(sc, t_str)) { /* spec 031: a constant expression, reported there */
                if (fx) fx->bad = 1;
                continue;
            }
            if (es_add_scope(set, bit, sc->a.s)) {
                if (!(bit & (EF_FREAD | EF_FWRITE | EF_FDELETE)) || entry_scope_inside(sc->a.s)) continue;
                if (fx) fx->bad = 1; /* spec 109 */
                ck_err1("E0506", sc,
                        "\"$1\" leaves the git repository that holds the entry file: an \"entry:\" scope may go up "
                        "with `..` only inside it.",
                        sc->a.s);
                continue;
            }
            if (fx) fx->bad = 1;
            int control = 0; /* spec 042: a scope is one line of vo.effects */
            for (long k = 0; k < sc->a.s->len; k++) control |= (unsigned char)sc->a.s->data[k] < 0x20 || sc->a.s->data[k] == 0x7f;
            if (control) {
                ck_err("E0506", sc, str_from_cstr("A scope cannot hold a line break or another control character: it is written on one line of vo.effects."));
                continue;
            }
            if (bit == EF_SERVE)
                ck_err1("E0506", sc, "\"$1\" is not a valid serve address: write \"PORT\" or \"0.0.0.0:PORT\".", sc->a.s);
            else if (bit == EF_PROCESS)
                ck_err1("E0506", sc, "\"$1\" is not a valid program: write a name, or a path without `..`.", sc->a.s);
            else if (bit == EF_NET && sc->a.s->len)
                ck_err1("E0506", sc, "\"$1\" is not a valid host: write \"HOST\" or \"HOST:PORT\" with a port from 1 to 65535.", sc->a.s);
            else if (bit & (EF_FREAD | EF_FWRITE | EF_FDELETE) && scope_anchor(sc->a.s, 0) == 1 && is_whole_home(sc->a.s))
                ck_err("E0506", sc, str_from_cstr("\"home:\" grants the whole home directory: name a directory under it, such as \"home:notes/\"."));
            else {
                Diag *d = ck_err1("E0506", sc,
                                  "\"$1\" is not a valid scope: write a relative directory without `..`, a directory under the home or configuration directory (\"home:notes/\", \"config:app/\") or beside the entry file (\"entry:../web/\"), or a non-empty name.",
                                  sc->a.s);
                Str *t = sc->a.s; /* spec 086: "~/x" is "home:x" */
                if (d && bit & (EF_FREAD | EF_FWRITE | EF_FDELETE) && t->len > 2 && t->data[0] == '~' && t->data[1] == '/' &&
                    !(sc->flags & NF_CONST))
                    diag_add_fix(d, (int)sc->file, sc->start + 1, sc->start + 3, str_from_cstr("home:"));
            }
        }
    }
    return set;
}

/* Spec 030: the sets being expanded (cycle check) and the expanded set of an `effects` item: N_C the
 * set, N_D 0 not yet, 1 expanding, 2 done, 3 done with errors inside; N_E 1 once something names it. */
static Vec *fx_expanding;

EffSet *fx_set_of(Node *decl, Node *at)
{
    if (at) decl->e.i = 1;
    if (decl->d.i >= 2) return decl->c.p;
    if (decl->d.i == 1) { /* a cycle: E0513 at the name that closes it */
        SB *sb = sb_new();
        long from = 0;
        while (from < fx_expanding->n && fx_expanding->data[from].n != decl) from++;
        for (long i = from; i < fx_expanding->n; i++) {
            sb_str(sb, ((Node *)vec_get(fx_expanding, i))->a.n->a.s);
            sb_cstr(sb, " -> ");
        }
        sb_str(sb, decl->a.n->a.s);
        ck_err1("E0513", at, "Effect sets include each other in a cycle: $1.", sb_finish(sb));
        decl->d.i = 3;
        return es_new(0);
    }
    if (!fx_expanding) fx_expanding = vec_new();
    decl->d.i = 1;
    vec_push(fx_expanding, decl);
    Fx bad = {0};
    EffSet *set = fx_build_set(decl->b.n, &bad);
    fx_expanding->n--;
    decl->c.p = set;
    if (decl->d.i == 1) decl->d.i = bad.bad ? 3 : 2;
    return set;
}

/* Expands the file's sets once, before any clause names them (their errors reported here, once). */
void fx_expand_sets(Vec *items)
{
    fx_expanding = vec_new();
    for (long i = 0; i < items->n; i++) {
        Node *it = vec_get(items, i);
        if (it->kind == N_EFFECTS && it->a.n && it->b.n) fx_set_of(it, 0);
    }
}

/* Spec 030: 1 when the clause names an effect set. */
int fx_names_set(Node *uses)
{
    for (long i = 0; uses && i < uses->a.v->n; i++)
        if (((Node *)vec_get(uses->a.v, i))->e.p) return 1;
    return 0;
}

/* Spec 030: a valid clause as written, canonical: its effects, then its names (parameters, sets) sorted. */
void fx_render_written(SB *sb, Node *uses)
{
    Vec *names = vec_new();
    long sets;
    EffSet *plain = fx_written(uses, names, &sets);
    if (!es_is_empty(plain)) es_render(plain, sb);
    for (long i = 0; i < names->n; i++) {
        if (i || !es_is_empty(plain)) sb_cstr(sb, ", ");
        sb_str(sb, ((Node *)vec_get(names, i))->d.s);
    }
}

/* E0509, with a fix to the closest effect name within edit distance 2. */
void fx_unknown_effect(Node *eff)
{
    Str *name = eff->d.s;
    if (eff->c.n && str_dot(name) >= 0) { /* spec 058: `store.Scratch`: a module's missing or private item */
        report_undefined(name, eff->c.n);
        return;
    }
    if (eff->c.n) { /* spec 030: a capitalized name; the fix is the nearest effect parameter or set */
        Diag *d = ck_err1("E0509", eff, "`$1` is neither an effect parameter nor an effect set in scope.", name);
        Str *best = 0;
        long dist = 3;
        for (Sym *s = ck_scope; s; s = s->next) {
            if (s->kind != SYM_EFFECTS && !(s->kind == SYM_TPARAM && s->type->b.i == TPC_EFFECTS)) continue;
            long k = levenshtein(name->data, name->len, s->name->data, s->name->len, 2);
            if (k < dist) dist = k, best = s->name;
        }
        if (best) diag_add_fix(d, (int)eff->file, eff->start, eff->end, best);
        return;
    }
    Diag *d = ck_err1(
        "E0509", eff, "`$1` is not an effect: use console, input, file.read, file.write, file.delete, net, clock, random, env, serve, process, entropy, log, shared or window.",
        name);
    char *best = 0;
    unsigned long dist = 3;
    for (unsigned long bit = 1; bit <= EF_ALL; bit <<= 1) {
        char *cand = es_bit_name((long)bit);
        unsigned long k = (unsigned long)levenshtein(name->data, name->len, cand, cstr_len(cand), 2);
        if (k >= dist) continue;
        dist = k;
        best = cand;
    }
    if (best) diag_add_fix(d, (int)eff->file, eff->start, eff->start + eff->d.s->len, str_from_cstr(best));
}

/* Effects found while checking the body go to this function's or test's record. */
void fx_begin(Node *item)
{
    ck_fx = item_fx(item);
}

/* Makes fx the record effects go to (anonymous functions); returns the previous one. */
Fx *fx_swap(Fx *fx)
{
    Fx *old = ck_fx;
    ck_fx = fx;
    return old;
}

/* A call through a function value needs the effects of its type (spec 050: one without scopes, in
 * any scope). */
void fx_value_call(EffSet *effects)
{
    if (!ck_fx || !effects) return;
    Fx *fx = ck_fx;
    fx->direct = es_union(fx->direct, es_requirement(effects));
}

/* Spec 062: marks a call when effects (already in the caller's terms) are effect parameters only. For a
 * call of a function value they are the effects of its type; for a generic function called by name,
 * what its effect parameters are bound to (its own effects apart). own_mask: more effects to count in. */
void fx_mark_param(Node *call, EffSet *effects, unsigned long own_mask)
{
    if (!call || !effects || (call->kind != N_CALL && call->kind != N_CALL_VALUE)) return;
    if (own_mask || effects->mask || effects->any || (effects->scopes && effects->scopes->n) || !es_evar_count(effects))
        call->flags &= (uint16_t)~NF_FX_PARAM; /* (checked again when a file is checked twice) */
    else
        call->flags |= NF_FX_PARAM;
}

void fx_end(void)
{
    ck_fx = 0;
}

/* A builtin call needs its effect in some scope. */
void fx_builtin(long id)
{
    if (!ck_fx || !ck_fx->direct) return;
    ck_fx->direct->any |= builtin_effects[id];
    if (id != 6 && id != 7) own_other(builtin_effects[id]); /* spec 057: read_file, write_file: by path */
}

/* Spec 017: the effect bits of __fs operation op (1-8; 7 is spec 110's set_executable, 8 spec 112's
 * set_mode), or 0. */
long fs_op_effects(long op)
{
    static const unsigned short bits[] = {0, EF_FREAD, EF_FREAD, EF_FWRITE, EF_FWRITE, EF_FDELETE, EF_FWRITE | EF_FDELETE, EF_FWRITE, EF_FWRITE, EF_FREAD, EF_FWRITE | EF_FDELETE, EF_FWRITE, EF_FWRITE};
    return op >= 1 && op <= 12 ? bits[op] : 0; /* spec 114: 9 real_path; spec 123: 10 replace_file; spec 164: 11 truncate, 12 sync */
}

/* Spec 017: __fs(OP, ...) in std/fs.vo needs the effect of its literal operation, in some scope. */
void fx_builtin_fs(Node *call)
{
    if (!ck_fx || !ck_fx->direct || call->b.v->n < 1) return;
    Node *op = vec_get(call->b.v, 0);
    if (op->kind == N_INT) ck_fx->direct->any |= (unsigned long)fs_op_effects(op->a.i);
    if (op->kind == N_INT) own_other((unsigned long)fs_op_effects(op->a.i));
}

/* spec 082: __worker(op, ...): 8 to 10, 12 and 13 read the input or switch the terminal (input); 11 asks
 * the terminal's size (console); the others none. */
void fx_builtin_worker(Node *call)
{
    if (!ck_fx || !ck_fx->direct || call->b.v->n < 1) return;
    Node *op = vec_get(call->b.v, 0);
    if (op->kind != N_INT) return;
    unsigned long bit = op->a.i == 11 ? EF_CONSOLE : (op->a.i >= 8 && op->a.i <= 13) ? EF_INPUT : 0;
    ck_fx->direct->any |= bit;
    own_other(bit);
}

/* spec 021: __fsb(op, ...): 1 reads (file.read), 2 and 3 write (file.write); spec 114: 4 and 5 write atomically. */
void fx_builtin_fsb(Node *call)
{
    if (!ck_fx || !ck_fx->direct || call->b.v->n < 1) return;
    Node *op = vec_get(call->b.v, 0);
    if (op->kind == N_INT) ck_fx->direct->any |= op->a.i == 1 ? EF_FREAD : EF_FWRITE;
    if (op->kind == N_INT) own_other(op->a.i == 1 ? EF_FREAD : EF_FWRITE);
}

/* spec 026: __sql_open(path, mode): 0 read-write (file.read, file.write), 1 read-only (file.read), 2 in
 * memory (none); the effects of using a database come from its type (std.sqlite). */
void fx_builtin_sql_open(Node *call)
{
    if (!ck_fx || !ck_fx->direct || call->b.v->n < 2) return;
    Node *mode = vec_get(call->b.v, 1);
    if (mode->kind == N_INT) ck_fx->direct->any |= mode->a.i == 0 ? EF_FREAD | EF_FWRITE : mode->a.i == 1 ? EF_FREAD : 0;
    own_other(EF_FREAD | EF_FWRITE);
}

/* Spec 057: "./" as a run's working directory: the start directory, allowed without a scope. */
static int start_dir_literal(Node *arg)
{
    return arg->kind == N_STR && str_eq_cstr(arg->a.s, "./");
}

/* Spec 057: __run, __run_bytes and __proc_start take [dir, program, args...] (std.process builds it with
 * dir_argv(dir, ...)): the working directory needs file.read, unless it is the literal "./" (run and
 * run_bytes, which start in the start directory). */
void fx_builtin_run(Node *call)
{
    if (!ck_fx || !ck_fx->direct || call->b.v->n < 1) return;
    Node *argv = vec_get(call->b.v, 0);
    Node *dir = argv->kind == N_CALL && argv->b.v && argv->b.v->n > 0 ? vec_get(argv->b.v, 0) : 0;
    if (!dir || !start_dir_literal(dir)) ck_fx->direct->any |= EF_FREAD;
    if (!dir || !start_dir_literal(dir)) own_other(EF_FREAD);
}

/* spec 039: __tcp(op, a, text): connecting and starting TLS (1, 2, 5; spec 128: 9, pinned) need net; listening, accepting
 * (3, 4) serve; closing (6, 8) needs none (spec 056); using a connection: the effects of its type. Spec 132:
 * a UDP socket, the local address, sending and receiving (10, 11, 13) need net; closing one (12) none. The rest (14 on; spec 133, 153) need net. */
void fx_builtin_tcp(Node *call)
{
    if (!ck_fx || !ck_fx->direct || call->b.v->n < 1) return;
    Node *op = vec_get(call->b.v, 0);
    if (op->kind == N_INT)
        ck_fx->direct->any |= op->a.i <= 2 || op->a.i == 5 || op->a.i == 9 || (op->a.i >= 10 && op->a.i != 12) ? EF_NET
                              : op->a.i <= 4 ? EF_SERVE : 0;
}

/* Spec 072: __serve_stopping needs serve; spec 162: 3, std.time's question, clock. */
void fx_builtin_stopping(Node *call)
{
    if (!ck_fx || !ck_fx->direct || call->b.v->n < 1) return;
    Node *op = vec_get(call->b.v, 0);
    ck_fx->direct->any |= op->kind == N_INT && op->a.i == 3 ? EF_CLOCK : EF_SERVE;
}

/* Spec 013 (L1): a string literal as the target (path, name, address) of an effect: checked against
 * the caller's scopes when the file's effects are reported. */
static void fx_literal_at(Node *call, long index, long bit)
{
    if (!ck_fx || !ck_fx->declared || call->b.v->n <= index) return;
    Node *arg = vec_get(call->b.v, index);
    if (arg->kind != N_STR && arg->kind != N_IDENT && arg->kind != N_BINARY) return; /* spec 031: or a constant expression (folded when reported) */
    if (!ck_lits) ck_lits = vec_new();
    Edge *e = alloc(sizeof(Edge));
    e->caller = ck_fx;
    e->callee = arg;
    e->call = (Node *)bit;
    vec_push(ck_lits, e);
}

static void fx_literal(Node *call, long bit)
{
    fx_literal_at(call, 0, bit);
}

/* Spec 057: what a file target names: a file, a directory, or a run's working directory ("./" is always
 * allowed there, as for run). */
enum { TG_FILE, TG_DIR, TG_RUN_DIR };

/* Spec 017: the library functions whose arguments are effect targets: (module file, name, index, bit,
 * kind). */
static const struct {
    const char *file, *name;
    long index, bit;
    int kind;
} std_targets[] = {
    {"std/fs.vo", "info", 0, EF_FREAD, TG_FILE},
    {"std/fs.vo", "list_dir", 0, EF_FREAD, TG_DIR},
    {"std/fs.vo", "walk", 0, EF_FREAD, TG_DIR},
    {"std/fs.vo", "append_file", 0, EF_FWRITE, TG_FILE},
    {"std/fs.vo", "make_dir", 0, EF_FWRITE, TG_DIR},
    {"std/fs.vo", "delete", 0, EF_FDELETE, TG_FILE},
    {"std/fs.vo", "rename", 0, EF_FDELETE, TG_FILE},
    {"std/fs.vo", "rename", 1, EF_FWRITE, TG_FILE},
    {"std/fs.vo", "replace_file", 0, EF_FDELETE, TG_FILE}, /* spec 123 */
    {"std/fs.vo", "replace_file", 1, EF_FWRITE, TG_FILE},
    {"std/fs.vo", "modified", 0, EF_FREAD, TG_FILE},       /* spec 110 */
    {"std/fs.vo", "executable", 0, EF_FREAD, TG_FILE},     /* spec 110 */
    {"std/fs.vo", "set_executable", 0, EF_FWRITE, TG_FILE}, /* spec 110 */
    {"std/fs.vo", "mode", 0, EF_FREAD, TG_FILE},           /* spec 112 */
    {"std/fs.vo", "set_mode", 0, EF_FWRITE, TG_FILE},      /* spec 112 */
    {"std/fs.vo", "write_atomic", 0, EF_FWRITE, TG_FILE},  /* spec 114 */
    {"std/fs.vo", "write_private", 0, EF_FWRITE, TG_FILE}, /* spec 128 */
    {"std/fs.vo", "delete_tree", 0, EF_FDELETE, TG_DIR},
    {"std/fs.vo", "delete_tree", 0, EF_FREAD, TG_DIR},
    {"std/fs.vo", "copy", 0, EF_FREAD, TG_FILE},
    {"std/fs.vo", "copy", 1, EF_FWRITE, TG_FILE},
    {"std/fs.vo", "copy_tree", 0, EF_FREAD, TG_DIR},
    {"std/fs.vo", "copy_tree", 1, EF_FWRITE, TG_DIR},
    {"std/fs.vo", "walk_relative", 0, EF_FREAD, TG_DIR},
    {"std/fs.vo", "real_path", 0, EF_FREAD, TG_FILE},
    {"std/process.vo", "run", 0, EF_PROCESS, TG_FILE},
    {"std/process.vo", "run_with", 0, EF_PROCESS, TG_FILE},
    {"std/process.vo", "run_bytes", 0, EF_PROCESS, TG_FILE},      /* spec 057 */
    {"std/process.vo", "run_with_bytes", 0, EF_PROCESS, TG_FILE}, /* spec 057 */
    {"std/process.vo", "run_lines", 0, EF_PROCESS, TG_FILE},      /* spec 057 */
    {"std/process.vo", "run_with", 4, EF_FREAD, TG_RUN_DIR},      /* spec 057: the working directory */
    {"std/process.vo", "run_with_bytes", 4, EF_FREAD, TG_RUN_DIR},
    {"std/process.vo", "run_lines", 4, EF_FREAD, TG_RUN_DIR},
};

/* Spec 057: the file effects of a call of a std function: by the literal targets of its rows, else other. */
static void own_std_call(Node *call, Node *decl, unsigned long mask)
{
    Str *path = file_get((int)decl->file)->path;
    for (long bit = 1; bit <= EF_ALL; bit <<= 1) {
        if (!(mask & (unsigned long)bit & EF_FILES)) continue;
        int found = 0;
        for (unsigned long i = 0; i < sizeof std_targets / sizeof std_targets[0]; i++)
            if (std_targets[i].bit == bit && call->b.v->n > std_targets[i].index &&
                str_eq_cstr(path, (char *)std_targets[i].file) && str_eq_cstr(decl->a.n->a.s, (char *)std_targets[i].name)) {
                own_literal(vec_get(call->b.v, std_targets[i].index), bit, std_targets[i].kind == TG_FILE);
                found = 1;
            }
        if (!found) own_other((unsigned long)bit);
    }
}

static void fx_std_literals(Node *call, Node *decl)
{
    Str *path = file_get((int)decl->file)->path;
    for (unsigned long i = 0; i < sizeof std_targets / sizeof std_targets[0]; i++) {
        if (!str_eq_cstr(path, (char *)std_targets[i].file) || !str_eq_cstr(decl->a.n->a.s, (char *)std_targets[i].name))
            continue;
        if (std_targets[i].kind == TG_RUN_DIR && call->b.v->n > std_targets[i].index &&
            start_dir_literal(vec_get(call->b.v, std_targets[i].index)))
            continue;
        fx_literal_at(call, std_targets[i].index, std_targets[i].bit);
    }
}

/* The literal targets of builtins: read_file, write_file, env. */
void fx_builtin_literal(Node *call, long id)
{
    if (id == 6 || id == 7 || id == 40) fx_literal(call, builtin_effects[id]);
    if ((id == 6 || id == 7) && call->b.v->n > 0) own_literal(vec_get(call->b.v, 0), builtin_effects[id], 1);
}

/* E0503 on each literal target outside the scopes its function declares for that effect. */
static void fx_report_literals(Vec *items)
{
    for (long i = 0; ck_lits && i < ck_lits->n; i++) {
        Edge *e = vec_get(ck_lits, i);
        Fx *fx = e->caller;
        long bit = (long)e->call;
        EffSet *d = fx->declared;
        if (fx->bad || !(d->mask & (unsigned long)bit) || !es_scoped(d, bit)) continue; /* E0501, or any scope */
        if (e->callee->kind != N_STR && !const_fold(e->callee, 0)) continue; /* spec 031: not a constant expression */
        if (e->callee->kind != N_STR) continue;
        Str *lit = e->callee->a.s;
        if (bit & (EF_FREAD | EF_FWRITE | EF_FDELETE)) {
            /* resolved as the run-time check does (links followed, from the working directory), so a
               path the run would allow is never refused here; spec 112: nor one inside as written,
               which a link leading out makes an err at run time, not R0010 */
            Str *real = rt_resolve_for(bit, lit), *written = rt_resolve_written(bit, lit);
            int inside = !real || !written;
            for (long k = 0; !inside && k < d->scopes->n; k++) {
                EffScope *sc = vec_get(d->scopes, k);
                if (sc->bit != bit || scope_anchor(sc->str, 0)) continue; /* (spec 086: an anchor is no directory here) */
                Str *dir = rt_resolve(sc->str), *dir_written = rt_resolve_written(0, sc->str);
                inside = (dir && path_under(real, dir)) || (dir_written && path_under(written, dir_written));
            }
            if (inside) continue;
        } else if (bit == EF_PROCESS) { /* spec 017: programs, exactly after process_name */
            Str *norm = process_name(lit);
            if (norm && es_has_pair(d, bit, norm)) continue;
        } else if (es_has_pair(d, bit, lit)) { /* env names, serve addresses: exact */
            continue;
        }
        EffSet *r = es_new(0); /* shown as written */
        es_put_pair(r, bit, lit);
        for (long k = 0; k < items->n; k++) {
            Node *item = vec_get(items, k);
            if (item_fx(item) != fx) continue;
            Str *m = msg(M_NARROW, fx_item_name(item), fx_render(r), 0);
            diag_add("E0503", SEV_ERROR, (int)e->callee->file, e->callee->start, e->callee->end, m);
            break;
        }
    }
    ck_lits = 0;
}

/* Records a call from the current function or test to a user function. */
void fx_call(Node *call, Node *decl)
{
    if (!ck_fx || !decl) return;
    Fx *callee = item_fx(decl);
    if (file_get((int)decl->file)->std) { /* spec 007: a standard-library callee counts like a builtin */
        if (!callee || !callee->declared || !ck_fx->direct) return;
        if (str_eq_cstr(decl->a.n->a.s, "serve")) fx_literal(call, EF_SERVE); /* std.http.serve's address */
        fx_std_literals(call, decl);                                             /* spec 017 */
        ck_fx->direct->any |= callee->declared->mask; /* its effects, needed in any scope */
        own_std_call(call, decl, callee->declared->mask);                         /* spec 057 */
        return;
    }
    if (!callee) return;
    if (callee->declared && es_evar_count(callee->declared)) return; /* check_generic_call adds them */
    if (!ck_fx->declared) { /* an anonymous function takes the callee's declaration directly */
        fx_value_call(callee->declared);
        return;
    }
    if (!ck_edges) ck_edges = vec_new();
    Edge *e = alloc(sizeof(Edge));
    e->caller = ck_fx;
    e->callee = decl;
    e->call = call;
    vec_push(ck_edges, e);
    if (all_edges) vec_push(all_edges, e);
}

/* A new program: forget the call edges of the previous one. */
void fx_program_begin(void)
{
    all_edges = vec_new();
    all_passes = vec_new();
}

/* The program's call edges: {caller FX, callee decl, call node}. */
Vec *fx_edges(void)
{
    return all_edges;
}

/* Spec 162: a call outside the tests of a function of the program with type parameters, and what they are
 * bound to: {call, callee decl, arguments}, for the budgets (src/spec.c). */
void fx_passed(Node *call, Node *decl, Vec *targs)
{
    if (!all_passes || ck_in_test) return;
    W *w = alloc(3 * sizeof(W));
    w[0].n = call;
    w[1].n = decl;
    w[2].v = targs;
    vec_push(all_passes, w);
}

Vec *fx_passes(void)
{
    return all_passes;
}

void fx_file_begin(void)
{
    ck_lits = 0;
    ck_own = 0; /* spec 057 */
    ck_edges = vec_new();
}

/* Spec 057: what each call of a user function brings to its caller's literal scopes: the callee's
 * declared scopes of a file effect, or, where it declares none, what it needs itself; an effect it
 * declares unscoped, or one needed by a callee of another file that declares none, counts as other. */
static void own_propagate(void)
{
    int changed;
    do {
        changed = 0;
        for (long i = 0; ck_edges && i < ck_edges->n; i++) {
            Edge *e = vec_get(ck_edges, i);
            Fx *callee = item_fx(e->callee);
            if (!callee || !callee->declared) continue;
            Own *to = own_of(e->caller), *from = own_find(callee);
            unsigned long other = to->other;
            EffSet *scopes = to->scopes;
            for (long bit = 1; bit <= EF_ALL; bit <<= 1) {
                if (!(bit & EF_FILES)) continue;
                EffSet *src = 0;
                if (callee->declared->mask & (unsigned long)bit) {
                    if (es_scoped(callee->declared, bit)) src = callee->declared;
                    else other |= (unsigned long)bit;
                } else if (from) {
                    other |= from->other & (unsigned long)bit;
                    src = from->scopes;
                } else if (callee->required && ((callee->required->mask | callee->required->any) & (unsigned long)bit)) {
                    other |= (unsigned long)bit;
                }
                if (src && es_scoped(src, bit)) {
                    EffSet *only = es_new(0);
                    for (long k = 0; k < src->scopes->n; k++) {
                        EffScope *sc = vec_get(src->scopes, k);
                        if (sc->bit == bit) es_put_scope(only, sc);
                    }
                    scopes = es_union(scopes, only);
                }
            }
            if (other != to->other || !es_equal(scopes, to->scopes)) {
                to->other = other;
                to->scopes = scopes;
                changed = 1;
            }
        }
    } while (changed);
}

/* Spec 057 (R6): what E0501's fix declares: the declaration and the requirement, with each lacking file
 * effect needed only for literal paths scoped to them instead of unscoped. */
static EffSet *fix_set(Fx *fx)
{
    EffSet *set = es_union(fx->declared, fx->required);
    Own *o = own_find(fx);
    for (long bit = 1; o && bit <= EF_ALL; bit <<= 1) {
        if (!(bit & EF_FILES) || (fx->declared->mask & (unsigned long)bit) || (o->other & (unsigned long)bit)) continue;
        if (!((set->mask | set->any) & (unsigned long)bit) || es_scoped(set, bit) || !es_scoped(o->scopes, bit)) continue;
        EffSet *scoped = es_new((long)(set->mask & ~(unsigned long)bit));
        for (long k = 0; set->scopes && k < set->scopes->n; k++) {
            EffScope *sc = vec_get(set->scopes, k);
            if (sc->bit != bit) es_put_scope(scoped, sc);
        }
        for (long k = 0; k < o->scopes->scopes->n; k++) {
            EffScope *sc = vec_get(o->scopes->scopes, k);
            if (sc->bit == bit) es_put_scope(scoped, sc);
        }
        scoped->evars = set->evars;
        scoped->any = set->any & ~(unsigned long)bit;
        set = scoped;
    }
    return set;
}

/* The requirement fixpoint for this file's functions and tests, then their effect diagnostics. */
void fx_file_end(Vec *items)
{
    for (long i = 0; i < items->n; i++) { /* requirement starts as the direct set */
        Fx *fx = item_fx(vec_get(items, i));
        if (fx && fx->direct) fx->required = fx->direct;
    }
    int changed;
    do {
        changed = 0;
        Vec *edges = ck_edges;
        for (long i = 0; i < edges->n; i++) {
            Edge *e = vec_get(edges, i);
            Fx *callee = item_fx(e->callee);
            if (!callee || !callee->declared) continue;
            Fx *caller = e->caller;
            if (!caller->required) continue;
            EffSet *need = callee->required ? callee->required : callee->direct ? callee->direct : callee->declared;
            /* spec 050: a callee's effect without scopes is needed in any scope; what it needs
               itself (its callees' scopes) still reaches this caller */
            EffSet *r = es_union(caller->required, es_union(es_requirement(callee->declared), es_requirement(need)));
            if (es_equal(r, caller->required)) continue;
            caller->required = r;
            changed = 1;
        }
    } while (changed);
    own_propagate(); /* spec 057 */
    for (long i = 0; i < items->n; i++) fx_report(vec_get(items, i)); /* report */
    fx_report_literals(items);
    for (long i = 0; i < items->n; i++) { /* spec 030: W0505, a private set nothing names */
        Node *it = vec_get(items, i);
        if (it->kind != N_EFFECTS || (it->flags & NF_EXPORT) || it->e.i || !it->a.n) continue;
        Diag *d = ck_warn("W0505", it->a.n, msg("Effect set `$1` is declared but no clause uses it.", it->a.n->a.s, 0, 0));
        FileRec *f = file_get((int)it->file);
        long end = it->end;
        if (end < f->len && f->text[end] == '\n') end++;
        diag_add_fix(d, (int)it->file, it->start, end, str_from_cstr(""));
    }
}

/* `name` for a function, `test "name"` for a test, as a str. */
Str *fx_item_name(Node *item)
{
    if (item->kind == N_FN) return item->a.n->a.s;
    SB *sb = sb_new();
    sb_cstr(sb, (item->flags & NF_EXAMPLE) ? "example \"" : (item->flags & NF_PROP) ? "prop \"" : "test \"");
    if (item->a.s) sb_str(sb, item->a.s);
    sb_cstr(sb, "\"");
    return sb_finish(sb);
}

/* The canonical text of a set as a str. */
Str *fx_render(EffSet *set)
{
    SB *sb = sb_new();
    es_render(set, sb);
    return sb_finish(sb);
}

/* A diagnostic on the item's name (functions) or `test` keyword (tests): "$1" the item, "$2" the set. */
Diag *fx_diag(char *code, int sev, Node *item, char *tmpl, EffSet *set)
{
    Str *rendered = fx_render(set);
    Str *m = msg(tmpl, fx_item_name(item), rendered, 0);
    long start, end;
    if (item->kind == N_FN) {
        start = item->a.n->start;
        end = item->a.n->end;
    } else {
        start = item->start;
        end = start + 4;
    }
    return diag_add(code, sev, (int)item->file, start, end, m);
}

static void fx_fix_text(Diag *d, Node *item, EffSet *set, Vec *names);

/* A fix that makes the item's `uses` clause declare exactly set (removing the clause when empty). */
void fx_fix_clause(Diag *d, Node *item, EffSet *set)
{
    fx_fix_text(d, item, set, 0);
}

/* Spec 030: a clause's written parts: the set of its effects written directly (returned) and, in names,
 * its capitalized names (effect parameters and sets) sorted; *sets counts the sets among them. */
static EffSet *fx_written(Node *uses, Vec *names, long *sets)
{
    Node *tmp = alloc(NODE_SIZE);
    tmp->kind = N_USES;
    tmp->a.v = vec_new();
    *sets = 0;
    for (long i = 0; uses && i < uses->a.v->n; i++) {
        Node *e = vec_get(uses->a.v, i);
        if (!e->c.n) {
            vec_push(tmp->a.v, e);
            continue;
        }
        Sym *s = scope_find(e->c.n->a.s);
        if (s && s->kind == SYM_EFFECTS) (*sets)++;
        long j = names->n;
        vec_push(names, e);
        while (j > 0 && str_cmp(((Node *)names->data[j - 1].p)->d.s, e->d.s) > 0) {
            names->data[j] = names->data[j - 1];
            j--;
        }
        names->data[j].p = e;
    }
    return fx_build_set(tmp, 0);
}

/* `uses SET, Name, ...` (names: N_EFFECT nodes) as the item's clause, or no clause when both are empty. */
static void fx_fix_text(Diag *d, Node *item, EffSet *set, Vec *names)
{
    Node *uses = item_fx(item)->uses;
    Node *body = item->kind == N_FN ? item->d.n : item->b.n; /* N_D of a function, N_B of a test */
    if (!body) return;
    long at = body->start;
    long clause_at = item_fx(item)->clause_at; /* contract clauses follow `uses`: it ends before them */
    if (clause_at) at = clause_at;
    SB *sb = sb_new();
    Node *ret = item->kind == N_FN ? item->c.n : 0;
    long from = uses ? (long)uses->start : at;
    if (!uses && !es_is_empty(set) && ret && ret->kind == N_TYPE_NODE && ret->a.i == TY_FUNC && !ret->d.n) {
        sb_byte(sb, '('); /* a returned function type without its own `uses` would take the clause */
        sb_str(sb, src_text(ret));
        sb_cstr(sb, ") ");
        from = ret->start;
    }
    long nn = names ? names->n : 0;
    if (!es_is_empty(set) || nn) {
        sb_cstr(sb, "uses ");
        if (!es_is_empty(set)) es_render(set, sb);
        for (long i = 0; i < nn; i++) {
            if (i || !es_is_empty(set)) sb_cstr(sb, ", ");
            sb_str(sb, ((Node *)vec_get(names, i))->d.s);
        }
        sb_cstr(sb, " ");
    }
    diag_add_fix(d, (int)item->file, from, at, sb_finish(sb));
}

/* Spec 026: 1 when t carries effect parameter ev as an effect argument of a record or variant
 * (`Database[E]`), at any depth of lists, maps, results and instances. */
static int ty_carries_evar(Type *t, Type *ev)
{
    if (!t) return 0;
    switch (t->kind) {
    case TY_PARAM: return t == ev;
    case TY_EFFSET: return es_has_evar(t->decl.es, ev); /* `Database[E]` */
    case TY_LIST:
    case TY_RESULT: return ty_carries_evar(t->a.t, ev) || (t->b.t && ty_carries_evar(t->b.t, ev));
    case TY_MAP: return ty_carries_evar(t->a.t, ev) || ty_carries_evar(t->b.t, ev);
    case TY_RECORD:
    case TY_VARIANT:
        for (long i = 0; t->b.v && i < t->b.v->n; i++)
            if (ty_carries_evar(t->b.v->data[i].p, ev)) return 1;
        return 0;
    default: return 0;
    }
}

/* The effect parameters of unused that a parameter of item carries in its type: the effects come
 * with the value (a database opened with them), so declaring them is the point, not a waste. */
static EffSet *carried_evars(Node *item, EffSet *unused)
{
    EffSet *keep = es_new(0);
    Vec *params = item->b.v;
    for (long i = 0; unused->evars && i < unused->evars->n; i++) {
        Type *ev = unused->evars->data[i].p;
        for (long j = 0; params && j < params->n; j++) {
            Node *p = vec_get(params, j);
            if (p && p->type && ty_carries_evar(p->type, ev)) {
                es_add_evar(keep, ev);
                break;
            }
        }
    }
    return keep;
}

/* E0501 / E0503 when the declaration does not cover the requirement, W0501 for unused effects. */
void fx_report(Node *item)
{
    Fx *fx = item_fx(item);
    if (!fx || fx->bad || !fx->declared || !fx->required) return;
    Vec *names = vec_new();
    long sets = 0;
    EffSet *written = fx_written(fx->uses, names, &sets); /* spec 030: a clause naming sets keeps them */
    EffSet *missing = es_missing(fx->declared, fx->required);
    int example = item->kind == N_TEST && (item->flags & NF_EXAMPLE); /* spec 066: its clause is its function's */
    if (!es_is_empty(missing)) {
        int lacks = es_lacks_bits(fx->declared, missing);
        Diag *d = fx_diag(lacks ? "E0501" : "E0503", SEV_ERROR, item, lacks ? M_MISSING : M_NARROW, missing);
        if (example)
            ; /* no fix: an example shows its own function and may use that function's effects only */
        else if (sets)
            fx_fix_text(d, item, es_union(written, missing), names);
        else
            fx_fix_clause(d, item, lacks ? fix_set(fx) : es_union(fx->declared, fx->required)); /* spec 057 */
        fx_related(d, fx);
        return;
    }
    if (fx->holes || example) return; /* an unfinished body: its effects are not known yet */
    EffSet *unused = es_unused(fx->declared, fx->required);
    if (es_is_empty(unused)) return;
    if (item->kind == N_FN || item->kind == N_LAMBDA) unused = es_minus(unused, carried_evars(item, unused));
    if (es_is_empty(unused)) return;
    if (sets) { /* W0501 for effects written directly, and for sets (and parameters) nothing needs at all */
        EffSet *direct = es_unused(written, fx->required);
        if (item->kind == N_FN || item->kind == N_LAMBDA) direct = es_minus(direct, carried_evars(item, direct));
        Vec *keep = vec_new();
        SB *dropped = sb_new();
        if (!es_is_empty(direct)) es_render(direct, dropped);
        for (long i = 0; i < names->n; i++) {
            Node *e = vec_get(names, i);
            Sym *s = scope_find(e->c.n->a.s);
            int none = s && s->kind == SYM_EFFECTS ? es_is_empty(es_minus(fx_set_of(s->decl, 0), unused))
                                                   : s && s->kind == SYM_TPARAM && es_has_evar(unused, s->type);
            if (!none) {
                vec_push(keep, e);
                continue;
            }
            if (dropped->len) sb_cstr(dropped, ", ");
            sb_str(dropped, e->d.s);
        }
        if (!dropped->len) return;
        Str *m = msg("`$1` declares $2, which it never needs.", fx_item_name(item), sb_finish(dropped), 0);
        Diag *d = fx_diag("W0501", SEV_WARNING, item, "$1", es_new(0));
        d->msg = m;
        fx_fix_text(d, item, es_minus(written, direct), keep);
        return;
    }
    Diag *d = fx_diag("W0501", SEV_WARNING, item, "`$1` declares $2, which it never needs.", unused);
    fx_fix_clause(d, item, es_minus(fx->declared, unused));
}

/* One related note per distinct callee whose declaration the caller does not cover. */
void fx_related(Diag *d, Fx *fx)
{
    Vec *edges = ck_edges;
    if (!edges) return;
    for (long i = 0; i < edges->n; i++) {
        Edge *e = vec_get(edges, i);
        if (e->caller != fx) continue;
        Node *callee = e->callee;
        int seen = 0; /* seen before in this caller's edges? */
        for (long j = 0; j < i && !seen; j++) {
            Edge *o = edges->data[j].p;
            seen = o->caller == fx && o->callee == callee;
        }
        if (seen) continue;
        Fx *cf = item_fx(callee);
        if (!cf || !cf->uses || !cf->declared || es_covers(fx->declared, es_requirement(cf->declared))) continue;
        Str *rendered = fx_render(cf->declared);
        Str *m = msg("`$1` declares $2 here.", fx_item_name(callee), rendered, 0);
        Node *u = cf->uses;
        diag_add_related(d, (int)u->file, u->start, u->end, m);
    }
}
