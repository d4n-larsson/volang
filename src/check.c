/* Checker: types, scopes, declarations, statements and control flow (check_expr.s: expressions;
 * ported from src/check.s, spec 008).
 *
 * Types are interned (ty_make), so equal types are the same pointer. Scopes are one chain of
 * symbols through SY_NEXT from ck_scope; leaving a scope pops back to a saved symbol. */
#include "vo.h"

Type *t_int;
Type *t_float;
Type *t_bool;
Type *t_str;
Type *t_bytes;
Type *t_void;
Type *t_error;
static Vec *type_tab; /* interned types */
Sym *ck_scope;        /* innermost symbol */
Type *ck_ret;         /* return type of the function being checked (0 in tests) */
static struct Type collect_type = {.kind = -1}; /* spec 059: kind -1, which no check matches */
Type *t_collect = &collect_type; /* ck_ret while an anonymous function's return type comes from its body */

/* A return type an anonymous function's body still decides: all of it, or (`fn() -> result[T]` with T open)
 * the value of a result whose error type is known, so that `try` and `err(...)` in the body have their types. */
int ty_open_ret(Type *t)
{
    return t == t_collect || (ty_is(t, TY_RESULT) && t->a.t == t_collect);
}

long ck_in_test;
long ck_test_checks; /* spec 018: expect/expect_eq calls in the test being checked (W0602) */
long ck_test_holes;  /* and its holes */
long ck_loops;
long ck_locals;
long ck_mode;
long ck_broke; /* a `break` was seen in the innermost loop */
Node *ck_fn;
Vec *ck_blk;     /* the statements of the innermost block being checked */
long ck_blk_idx; /* the index after the statement being checked */

#define B_EXIT 9 /* builtin id of exit() */
#define M_UNHANDLED "The `$1` returned here is ignored. Handle it with `try` or `match`."

void ck_init(void)
{
    if (type_tab) return;
    type_tab = vec_new();
    t_int = ty_basic(TY_INT);
    t_float = ty_basic(TY_FLOAT);
    t_bool = ty_basic(TY_BOOL);
    t_str = ty_basic(TY_STR);
    t_bytes = ty_basic(TY_BYTES);
    t_void = ty_basic(TY_VOID);
    t_error = ty_basic(TY_ERROR);
}

Type *ty_basic(long kind)
{
    return ty_make(kind, 0, 0, 0);
}

/* Interned types by hash of their fields (type_tab keeps them all, in order). Effect arguments are
 * matched by their effects, not by pointer, so they stay on a list of their own: there are few. */
static Type **ty_idx; /* open addressing; ty_cap is a power of two, more than twice ty_n */
static long ty_cap;
static long ty_n;
static Vec *ty_effsets;

static Type **ty_slot(long kind, void *a, void *b, void *decl)
{
    unsigned long h = (unsigned long)kind * 0x9E3779B97F4A7C15UL;
    h = (h ^ (unsigned long)a) * 0x9E3779B97F4A7C15UL;
    h = (h ^ (unsigned long)b) * 0x9E3779B97F4A7C15UL;
    h = (h ^ (unsigned long)decl) * 0x9E3779B97F4A7C15UL;
    unsigned long mask = (unsigned long)ty_cap - 1;
    for (unsigned long at = (h >> 32) & mask;; at = (at + 1) & mask) {
        Type *t = ty_idx[at];
        if (!t || (t->kind == kind && t->a.p == a && t->b.p == b && t->decl.p == decl)) return &ty_idx[at];
    }
}

/* Room for one more type: twice the slots when half are used. */
static void ty_idx_grow(void)
{
    if (ty_n * 2 + 2 <= ty_cap) return;
    Type **old = ty_idx;
    long old_cap = ty_cap;
    long cap = old_cap ? old_cap * 2 : 256;
    Type **idx = alloc(cap * 8); /* the old index stays reachable from ty_idx meanwhile */
    for (long i = 0; i < cap; i++) idx[i] = 0;
    ty_idx = idx;
    ty_cap = cap;
    for (long i = 0; i < old_cap; i++)
        if (old[i]) *ty_slot(old[i]->kind, old[i]->a.p, old[i]->b.p, old[i]->decl.p) = old[i];
}

/* The interned type with these fields (also used while programs run: generic instances). */
Type *ty_make(long kind, void *a, void *b, void *decl)
{
    if (kind == TY_EFFSET) {
        if (!ty_effsets) ty_effsets = vec_new();
        for (long i = 0; i < ty_effsets->n; i++) {
            Type *t = ty_effsets->data[i].t;
            if (t->a.p == a && t->b.p == b && t->decl.p == decl) return t;
            /* spec 026: an effect argument is interned by its effects, so Conn[uses console] is one type */
            if (decl && t->decl.p && es_equal(t->decl.es, decl)) return t;
        }
    } else if (ty_cap) {
        Type *t = *ty_slot(kind, a, b, decl);
        if (t) return t;
    }
    GC_ROOT(&a);
    GC_ROOT(&b);
    GC_ROOT(&decl);
    Type *t = alloc(TYPE_SIZE);
    t->kind = kind;
    t->a.p = a;
    t->b.p = b;
    t->decl.p = decl;
    GC_ROOT(&t);
    vec_push(type_tab, t);
    if (kind == TY_EFFSET) {
        vec_push(ty_effsets, t);
    } else {
        ty_idx_grow();
        *ty_slot(kind, a, b, decl) = t;
        ty_n++;
    }
    GC_UNROOT(4);
    return t;
}

Type *ty_list(Type *elem)
{
    return ty_make(TY_LIST, elem, 0, 0);
}

Type *ty_result(Type *inner)
{
    return ty_make(TY_RESULT, inner, 0, 0);
}

/* Spec 032: result[inner, err]; a `str` error (or none) is plain result[inner], so the two are one type. */
Type *ty_result_e(Type *inner, Type *err)
{
    if (!err || err == t_str) return ty_result(inner);
    return ty_make(TY_RESULT, inner, err, 0);
}

/* The error type of a result type: `str` unless written. */
Type *err_type(Type *result)
{
    return result->b.t ? result->b.t : t_str;
}

void ty_name_into(SB *sb, Type *t)
{
    switch (t->kind) {
    case TY_INT: sb_cstr(sb, "int"); return;
    case TY_FLOAT: sb_cstr(sb, "float"); return;
    case TY_BOOL: sb_cstr(sb, "bool"); return;
    case TY_STR: sb_cstr(sb, "str"); return;
    case TY_BYTES: sb_cstr(sb, "bytes"); return;
    case TY_VOID: sb_cstr(sb, "void"); return;
    case TY_LIST:
        sb_cstr(sb, "list[");
        ty_name_into(sb, t->a.t);
        break;
    case TY_MAP:
        sb_cstr(sb, "map[");
        ty_name_into(sb, t->a.t);
        sb_cstr(sb, ", ");
        ty_name_into(sb, t->b.t);
        break;
    case TY_RESULT:
        sb_cstr(sb, "result[");
        ty_name_into(sb, t->a.t);
        if (t->b.t) { /* spec 032 */
            sb_cstr(sb, ", ");
            ty_name_into(sb, t->b.t);
        }
        break;
    case TY_OMAP:
    case TY_OSET:
    case TY_PQUEUE:
    case TY_DEQUE: /* spec 014 */
        sb_cstr(sb, t->kind == TY_OMAP ? "ordered_map[" : t->kind == TY_OSET ? "ordered_set[" : t->kind == TY_PQUEUE ? "priority_queue[" : "deque[");
        ty_name_into(sb, t->a.t);
        if (t->b.t) {
            sb_cstr(sb, ", ");
            ty_name_into(sb, t->b.t);
        }
        break;
    case TY_RECORD:
    case TY_VARIANT:
        ty_module_prefix(sb, t->decl.n); /* spec 058: `json.Json` where the file writes that */
        if (t->b.v && case_record(t->decl.n)) { /* spec 060: `Tree[int].node` */
            Str *name = t->decl.n->a.n->a.s;
            long dot = str_find_from(name, str_from_cstr("."), 0);
            sb_str(sb, str_new(name->data, dot));
            ty_args_into(sb, t->b.v);
            sb_str(sb, str_new(name->data + dot, name->len - dot));
            return;
        }
        sb_str(sb, t->decl.n->a.n->a.s);
        if (t->b.v) ty_args_into(sb, t->b.v); /* an instance: Name[args] */
        return;
    case TY_FUNC: ty_func_name_into(sb, t); return;
    case TY_EFFSET: /* spec 026: an effect argument of a type */
        sb_cstr(sb, "uses ");
        es_render(t->decl.es, sb);
        return;
    case TY_PARAM: sb_str(sb, ty_param_name(t)); return;
    default: sb_cstr(sb, "<error>"); return;
    }
    sb_byte(sb, ']');
}

/* Spec 058 (research R7): the file whose source a type name is printed for (messages, fixes, hover), or -1.
 * A record or variant of another file is written as that file writes it: `m.Name` through a module
 * import, `Name` through a 0.3 import of the item, `std.m.Name` for a std type it does not import. */
long ty_name_file = -1;

void ty_module_prefix(SB *sb, Node *decl)
{
    long cur = ty_name_file;
    if (cur < 0 || !decl || decl->file == cur || cur >= file_count) return;
    FileRec *f = file_get((int)cur);
    if (!f->ast) return;
    Vec *items = f->ast->a.v;
    for (long i = 0; i < items->n; i++) {
        Node *imp = vec_get(items, i);
        if (imp->kind != N_IMPORT || !imp->d.i || imp->d.i - 1 != decl->file || !imp->b.n) continue;
        if (imp->c.i) {
            if (str_eq(imp->b.n->a.s, decl->a.n->a.s)) return; /* the 0.3 form binds the bare name */
            continue;
        }
        sb_str(sb, imp->b.n->a.s);
        sb_byte(sb, '.');
        return;
    }
    FileRec *df = file_get((int)decl->file);
    if (df->std) {
        sb_cstr(sb, "std.");
        sb_bytes(sb, df->path->data + 4, df->path->len - 7);
        sb_byte(sb, '.');
    }
}

Str *ty_name(Type *t)
{
    SB *sb = sb_new();
    GC_ROOT(&sb); /* run-time callers (a trace's `name: type = value`): rendering a name allocates */
    ty_name_into(sb, t);
    GC_UNROOT(1);
    return sb_finish(sb);
}

int ty_is(Type *t, long kind)
{
    return t && t->kind == kind;
}

/* 1 when the type is the error type (or missing): no further diagnostics. */
int ty_bad(Type *t)
{
    return !t || t->kind == TY_ERROR;
}

Diag *ck_err(char *code, Node *node, Str *message)
{
    return diag_add(code, SEV_ERROR, (int)node->file, node->start, node->end, message);
}

Diag *ck_warn(char *code, Node *node, Str *message)
{
    return diag_add(code, SEV_WARNING, (int)node->file, node->start, node->end, message);
}

/* ck_err with a message built from a template and one argument. */
Diag *ck_err1(char *code, Node *node, char *tmpl, Str *arg)
{
    return ck_err(code, node, msg(tmpl, arg, 0, 0));
}

/* Spec 138: two parameters, a's and b's at the same place, that are named alike but are not the same
 * (they belong to different functions or types), as out[0] and out[1]; 1 when there is such a pair. */
static int alike_params(Type *a, Type *b, Type **out, long depth)
{
    if (!a || !b || a == b || a->kind != b->kind || depth > 32) return 0;
    switch (a->kind) {
    case TY_PARAM:
        if (!str_eq(ty_param_name(a), ty_param_name(b))) return 0;
        out[0] = a;
        out[1] = b;
        return 1;
    case TY_LIST:
    case TY_RESULT:
    case TY_MAP:
    case TY_OMAP:
    case TY_OSET:
    case TY_PQUEUE:
    case TY_DEQUE:
        return alike_params(a->a.t, b->a.t, out, depth + 1) || alike_params(a->b.t, b->b.t, out, depth + 1);
    case TY_FUNC:
        if (a->a.v->n != b->a.v->n) return 0;
        for (long i = 0; i < a->a.v->n; i++)
            if (alike_params(vec_get(a->a.v, i), vec_get(b->a.v, i), out, depth + 1)) return 1;
        if (alike_params(a->b.t, b->b.t, out, depth + 1)) return 1;
        a = ty_make(TY_EFFSET, 0, 0, a->decl.es);
        b = ty_make(TY_EFFSET, 0, 0, b->decl.es);
        return alike_params(a, b, out, depth + 1);
    case TY_RECORD:
    case TY_VARIANT:
        if (a->decl.n != b->decl.n || !a->b.v || !b->b.v || a->b.v->n != b->b.v->n) return 0;
        for (long i = 0; i < a->b.v->n; i++)
            if (alike_params(vec_get(a->b.v, i), vec_get(b->b.v, i), out, depth + 1)) return 1;
        return 0;
    case TY_EFFSET:
        for (long i = 0; i < es_evar_count(a->decl.es); i++) {
            Type *p = vec_get(a->decl.es->evars, i);
            if (es_has_evar(b->decl.es, p)) continue;
            for (long k = 0; k < es_evar_count(b->decl.es); k++) {
                Type *q = vec_get(b->decl.es->evars, k);
                if (!es_has_evar(a->decl.es, q) && alike_params(p, q, out, depth + 1)) return 1;
            }
        }
        return 0;
    default:
        return 0;
    }
}

/* The name of the function or type that declares a type parameter. */
static Str *param_owner(Type *param)
{
    Node *decl = param->decl.n;
    return decl && decl->a.n && decl->a.n->a.s ? decl->a.n->a.s : str_from_cstr("?");
}

/* E0301 "Expected `X`, found `Y`." with expected/found set. When the two print the same, the message
 * says which parameter differs (spec 138). */
Diag *ck_mismatch(Node *node, Type *expected, Type *found)
{
    Str *e = ty_name(expected);
    Str *f = ty_name(found);
    GC_ROOT(&e);
    GC_ROOT(&f);
    Str *m;
    Type *pair[2] = {0, 0};
    if (!str_eq(e, f)) {
        m = msg("Expected `$1`, found `$2`.", e, f, 0);
    } else if (alike_params(expected, found, pair, 0)) {
        SB *sb = sb_new();
        GC_ROOT(&sb);
        sb_str(sb, msg("Expected `$1`, found a type that prints the same, but `$2` in it is ", e, ty_param_name(pair[0]), 0));
        sb_str(sb, msg("`$1`'s, not `$2`'s (the parameter of another function or type with the same name).",
                       param_owner(pair[1]), param_owner(pair[0]), 0));
        m = sb_finish(sb);
        GC_UNROOT(1);
    } else {
        m = msg("Expected `$1`, found a type that prints the same but is not the same type.", e, 0, 0);
    }
    Diag *d = ck_err("E0301", node, m);
    diag_set_ef(d, e, f);
    GC_UNROOT(2);
    return d;
}

Sym *sym_new(Str *name, long kind, Node *decl, Type *type, Node *name_node)
{
    Sym *s = alloc(SYM_SIZE);
    s->name = name;
    s->kind = kind;
    s->decl = decl;
    s->type = type;
    s->node = name_node;
    q_note_decl(s); /* spec 006 reference log */
    return s;
}

/* File-level names by hash, so a lookup does not walk every item of the file. The table holds the
 * innermost symbol of each name on the chain from st_base down; chains never change below a symbol,
 * so it stays true whatever ck_scope becomes. Locals stay on the chain above st_base. */
static Sym **st_tab;
static long st_cap;  /* a power of two, more than twice st_n */
static long st_n;
static Sym *st_base; /* the innermost symbol in the table */
static long st_on;   /* the table is built */
static long st_top;  /* file-level names are being defined: scope_add extends the table */

/* The slot of the name: its symbol's, or the empty one where it would go. */
static Sym **st_slot(Str *name)
{
    unsigned long mask = (unsigned long)st_cap - 1;
    unsigned long at = (unsigned long)map_hash((long)name, TY_STR) & mask;
    while (st_tab[at] && !str_eq(st_tab[at]->name, name)) at = (at + 1) & mask;
    return &st_tab[at];
}

/* A table of cap slots for the chain from head. */
static void st_build(Sym *head, long cap)
{
    st_tab = alloc(cap * 8);
    for (long i = 0; i < cap; i++) st_tab[i] = 0;
    st_cap = cap;
    st_n = 0;
    st_base = head;
    for (Sym *s = head; s; s = s->next) { /* innermost first: an outer symbol of the same name stays out */
        if (st_n * 2 + 2 > st_cap) {
            st_build(head, cap * 2);
            return;
        }
        Sym **slot = st_slot(s->name);
        if (!*slot) {
            *slot = s;
            st_n++;
        }
    }
}

/* Starts a file's top level: the names already on its chain, then every scope_add until scope_top_end. */
static void scope_top_begin(void)
{
    st_build(ck_scope, 64);
    st_on = 1;
    st_top = 1;
}

static void scope_top_end(void)
{
    st_top = 0;
}

void scope_add(Sym *s)
{
    s->next = ck_scope;
    ck_scope = s;
    if (!st_top || s->next != st_base) return;
    if (st_n * 2 + 2 > st_cap) {
        st_build(s, st_cap * 2);
        return;
    }
    Sym **slot = st_slot(s->name);
    if (!*slot) st_n++;
    *slot = s; /* the innermost of its name */
    st_base = s;
}

/* The innermost symbol with this name, or 0. */
/* ponytail: a linear walk over the function's locals; a table per function if one with tens of
 * thousands of them matters (40,000 took 10 s: bug sweep 2, finding 66). */
Sym *scope_find(Str *name)
{
    for (Sym *s = ck_scope; s; s = s->next) {
        if (st_on && s == st_base) return *st_slot(name);
        if (str_eq(s->name, name)) return s;
    }
    return 0;
}

/* Pops symbols back to `saved`, warning (W0201) about locals that were never used. */
void scope_leave(Sym *saved)
{
    for (Sym *s = ck_scope; s && s != saved; s = s->next) {
        if (s->kind != SYM_LOCAL || (s->flags & SYF_USED)) continue;
        if (s->slot < 0) continue; /* parameters (slot stored negative-flagged) are not reported */
        Fx *fx = (Fx *)ck_fx;      /* a function with a hole is unfinished: no W0201 */
        if (fx && fx->holes) continue;
        if (!s->node) continue;
        ck_warn("W0201", s->node, msg("`$1` is never used.", s->name, 0, 0));
    }
    ck_scope = saved;
}

/* The name converted to snake_case (upper = 0) or UpperCamel (upper = 1). */
Str *convert_name(Str *name, int upper)
{
    char *p = name->data;
    long n = name->len;
    SB *sb = sb_new();
    int start = 1; /* at a word start (for UpperCamel) */
    for (; n; n--) {
        int c = (unsigned char)*p++;
        if (upper) { /* drop '_', capitalize word starts */
            if (c == '_') {
                start = 1;
                continue;
            }
            if (start && c >= 'a' && c <= 'z') c -= 32;
            start = 0;
        } else if (c >= 'A' && c <= 'Z') { /* '_' where a capital starts a word, lower everything */
            int prev = p - 1 > name->data ? (unsigned char)p[-2] : 0, next = n > 1 ? (unsigned char)*p : 0;
            int after_lower = (prev >= 'a' && prev <= 'z') || (prev >= '0' && prev <= '9');
            int ends_run = prev >= 'A' && prev <= 'Z' && next >= 'a' && next <= 'z'; /* HTTPServer: http_server */
            c += 32;
            if (sb->len && sb->ptr[sb->len - 1] != '_' && (after_lower || ends_run)) sb_byte(sb, '_');
        }
        sb_byte(sb, c);
    }
    return sb_finish(sb);
}

/* E0207 when a name breaks the convention, with the converted name as a fix. */
void check_naming(Node *name_node, int upper)
{
    if (!name_node) return;
    Str *name = name_node->a.s;
    Str *conv = convert_name(name, upper);
    if (str_eq(name, conv)) return;
    char *tmpl = upper ? "`$1` should be UpperCamel: `$2`." : "`$1` should be snake_case: `$2`.";
    Diag *d = ck_err("E0207", name_node, msg(tmpl, name, conv, 0));
    diag_add_fix(d, (int)name_node->file, name_node->start, name_node->end, conv);
}

/* The semantic type of a syntax type (t_error after reporting a problem). */
int ck_type_arg; /* set by a caller resolving a type argument: there an effect parameter may be named */

Type *resolve_type(Node *tn)
{
    int as_arg = ck_type_arg; /* (this node only: `Box[list[E]]` names E as a value type) */
    ck_type_arg = 0;
    if (!tn) return t_error;
    Type *t = t_error;
    switch (tn->a.i) {
    case TY_INT: t = t_int; break;
    case TY_FLOAT: t = t_float; break;
    case TY_BOOL: t = t_bool; break;
    case TY_STR: t = t_str; break;
    case TY_BYTES: t = t_bytes; break;
    case TY_VOID: t = t_void; break;
    case TY_LIST: t = ty_list(resolve_type(tn->b.n)); break;
    case TY_MAP: {
        Type *k = resolve_type(tn->b.n);
        Type *v = resolve_type(tn->c.n);
        if (!ty_bad(k)) key_check(k, tn->b.n); /* spec 033: E0309 (deferred while items resolve) */
        t = ty_make(TY_MAP, k, v, 0);
        break;
    }
    case TY_RESULT: { /* spec 032: result[T] or result[T, E] */
        Type *ok_t = resolve_type(tn->b.n);
        Type *err_t = tn->c.n ? resolve_type(tn->c.n) : 0;
        if (err_t && !ty_bad(err_t) && (err_t->kind == TY_VOID || ty_has_func(err_t))) {
            ck_err1("E0334", tn->c.n, "The error of a `result` is a value the caller can read and print: `$1` cannot be one.",
                    ty_name(err_t));
            err_t = t_error;
        }
        t = ty_bad(err_t) && err_t ? t_error : ty_result_e(ok_t, err_t);
        break;
    }
    case TY_OMAP:
    case TY_OSET:
    case TY_PQUEUE:
    case TY_DEQUE: { /* spec 014: the built-in collections */
        Type *k = resolve_type(tn->b.n);
        GC_ROOT(&k);
        Type *v = tn->c.n ? resolve_type(tn->c.n) : 0;
        t = ty_make(tn->a.i, k, v, 0);
        GC_UNROOT(1);
        break;
    }
    case TY_NAMED: {
        Node *nm = tn->b.n;
        if (!nm) break;
        Sym *s = scope_find(nm->a.s);
        if (!s) {
            report_undefined(nm->a.s, nm);
            break;
        }
        if (is_placeholder(s)) break;
        q_note_sym(s, nm, RR_TYPE); /* spec 006 reference log */
        int kind;
        if (s->kind == SYM_RECORD) {
            kind = TY_RECORD;
        } else if (s->kind == SYM_VARIANT) {
            kind = TY_VARIANT;
        } else if (s->kind == SYM_TPARAM) { /* a type parameter takes no arguments */
            t = tn->c.v ? ty_argn_error(tn, nm->a.s, 0, tn->c.v->n) : s->type;
            if (!tn->c.v && s->type->b.i == TPC_EFFECTS && !as_arg) { /* `x: E`: it bound E to the value's type */
                ck_err1("E0201", nm, "`$1` is an effect parameter, not a type: use it after `uses`, or as `Name[$1]`.", nm->a.s);
                t = t_error;
            }
            break;
        } else {
            ck_err1("E0201", nm, "`$1` is not a type.", nm->a.s);
            break;
        }
        rename_use(s, nm);
        t = resolve_instance(tn, s->decl, kind, tn->c.p); /* Name or Name[args] */
        break;
    }
    case TY_FUNC: { /* fn(params) -> ret uses effects */
        Vec *params = vec_new();
        for (long i = 0; i < tn->b.v->n; i++) vec_push(params, resolve_type(vec_get(tn->b.v, i)));
        Type *ret = t_void;
        if (tn->c.n) ret = resolve_type(tn->c.n);
        t = ty_func(params, ret, fx_build_set(tn->d.p, 0));
        break;
    }
    default: break;
    }
    tn->type = t;
    return t;
}

/* The type a record or variant declaration defines. */
Type *decl_type(Node *decl)
{
    return ty_make(decl->kind == N_RECORD ? TY_RECORD : TY_VARIANT, 0, 0, decl);
}

/* Whether the file has this name anywhere (also in a comment or a text: then another name is no loss). */
static int word_in_file(int file, const char *word)
{
    FileRec *f = file_get(file);
    long n = cstr_len((char *)word);
    for (long i = 0; i + n <= f->len; i++) {
        if (f->text[i] != word[0] || !mem_eq(f->text + i, (char *)word, n)) continue;
        if ((!i || !is_word_char((unsigned char)f->text[i - 1])) && (i + n == f->len || !is_word_char((unsigned char)f->text[i + n]))) return 1;
    }
    return 0;
}

/* The name that E0203's fix gives a local named like a builtin: one that says what it holds (notes from voblast, 13), when
 * the builtin has such a name and the file does not use it yet; else 0. */
static Str *local_name_for(Node *name_node)
{
    static const char *const names[][2] = {
        {"abs", "magnitude"}, {"all", "all_items"}, {"any", "any_found"}, {"args", "arguments"}, {"chars", "characters"},
        {"chr", "character"}, {"clone", "copy"},    {"env", "environment"}, {"err", "problem"},  {"find", "found_at"},
        {"format", "layout"}, {"join", "joined"},   {"keys", "key_list"}, {"len", "length"},     {"lower", "low"},
        {"max", "largest"},   {"min", "smallest"},  {"ord", "code"},      {"slice", "part"},     {"sort", "order"},
        {"split", "parts"},   {"trim", "trimmed"},  {"upper", "high"},
    };
    for (unsigned long i = 0; i < sizeof names / sizeof *names; i++)
        if (str_eq_cstr(name_node->a.s, (char *)names[i][0]))
            return word_in_file((int)name_node->file, names[i][1]) ? 0 : str_from_cstr((char *)names[i][1]);
    return 0;
}

/* ... and the one that E0202 suggests for a function: `keys_of`, `find_in`. Only in the message: a fix would have to rename
 * the calls too, and a call may mean the builtin. */
static Str *function_name_for(Node *name_node)
{
    static const char *const names[][2] = {
        {"all", "all_of"},   {"any", "any_of"},   {"keys", "keys_of"}, {"len", "len_of"},     {"min", "min_of"},
        {"max", "max_of"},   {"find", "find_in"}, {"has", "has_item"}, {"push", "push_to"},   {"pop", "pop_from"},
        {"remove", "remove_from"}, {"sort", "sort_all"}, {"filter", "only_those"}, {"join", "join_all"}, {"split", "split_up"},
        {"format", "format_one"}, {"print", "print_all"}, {"clone", "copy_of"},
    };
    for (unsigned long i = 0; i < sizeof names / sizeof *names; i++)
        if (str_eq_cstr(name_node->a.s, (char *)names[i][0]))
            return word_in_file((int)name_node->file, names[i][1]) ? 0 : str_from_cstr((char *)names[i][1]);
    return 0;
}

/* Defines a local in the current scope (E0203 when the name is already visible). */
Sym *new_local(Node *name_node, Type *type, int mutable_)
{
    check_naming(name_node, 0);
    Sym *prev = scope_find(name_node->a.s);
    Sym *mod = prev && prev->kind == SYM_MODULE ? prev : 0; /* spec 058: renamed like a builtin's shadow */
    if (mod) prev = 0;
    if (prev && !is_placeholder(prev)) {
        Diag *d = ck_err1("E0203", name_node, "`$1` is already defined in an outer scope.", name_node->a.s);
        if (prev->node) {
            Str *m = msg("`$1` is defined here.", name_node->a.s, 0, 0);
            Node *pn = prev->node;
            diag_add_related(d, (int)pn->file, pn->start, pn->end, m);
        }
    }
    Sym *s = sym_new(name_node->a.s, SYM_LOCAL, 0, type, name_node);
    s->flags = mutable_ ? SYF_MUT : 0;
    s->rename = naming_rename(name_node, 0);
    if (!prev && (mod || builtin_id(name_node->a.s))) { /* spec 056: a builtin is never hidden; spec 058: nor a module */
        Str *free = mod ? 0 : local_name_for(name_node);
        if (!free) free = msg("$1_value", name_node->a.s, 0, 0);
        for (long k = 2; scope_find(free); k++) free = msg("$1_value$2", name_node->a.s, int_to_str(k), 0);
        Diag *d = mod ? ck_err("E0203", name_node, msg("`$1` is the module `$2` in this file: name the local differently.",
                                                       name_node->a.s, module_label(mod->slot), 0))
                      : ck_err1("E0203", name_node, "`$1` is a builtin: give the local another name.", name_node->a.s);
        diag_add_fix(d, (int)name_node->file, name_node->start, name_node->end, free);
        s->flags |= SYF_SHADOW;
        s->rename = free;
    }
    s->slot = ck_locals++;
    s->effects.i = ck_depth; /* SY_DEPTH */
    scope_add(s);
    return s;
}

/* Reports E0301 when found does not match expected (errors match anything). 1 = fine. */
int expect_type(Node *node, Type *expected, Type *found)
{
    if (expected == found || ty_bad(expected) || ty_bad(found)) return 1;
    if (ty_effect_widens(found, expected)) return 1; /* spec 122 */
    int fits = ty_func_fits(found, expected); /* a function value: wider effects is E0502 */
    if (!fits) return 1;
    if (fits == 2) {
        ty_effects_error(node, expected, found);
        return 0;
    }
    Diag *d = ck_mismatch(node, expected, found);
    if (expected->kind == TY_STR && found->kind == TY_BYTES) /* spec 021: never implicit; name the conversion */
        d->msg = str_from_cstr("Expected `str`, found `bytes`: convert with `std.bytes.to_text` (UTF-8, a `result`) "
                               "or `std.bytes.to_hex`.");
    else if (expected->kind == TY_BYTES && found->kind == TY_STR)
        d->msg = str_from_cstr("Expected `bytes`, found `str`: convert with `std.bytes.from_text`.");
    suggest_conversion(d, expected, found, node);
    return 0;
}

/* Checks the statements of a block in a new scope; sets NF_TERMINATES on the block. */
void check_block(Node *block)
{
    Sym *saved = ck_scope;
    Vec *stmts = block->a.v;
    int term = 0; /* 1 = later statements are unreachable, 2 = W0401 given */
    for (long i = 0; i < stmts->n;) {
        Node *st = vec_get(stmts, i++);
        if (st->kind == N_COMMENT) continue;
        if (term == 1) { /* first unreachable statement: W0401 once */
            ck_warn("W0401", st, str_from_cstr("This statement can never run."));
            term = 2;
        }
        ck_blk = stmts; /* where the statement is (E0310 fixes look at the ones after it) */
        ck_blk_idx = i;
        check_stmt(st);
        if ((st->flags & NF_TERMINATES) && !term) term = 1;
    }
    if (term) block->flags |= NF_TERMINATES;
    scope_leave(saved);
}

void mark_terminates(Node *node)
{
    node->flags |= NF_TERMINATES;
}

int terminates(Node *node)
{
    return node && (node->flags & NF_TERMINATES);
}

static void check_let(Node *st)
{
    Type *declared = 0;
    if (st->b.n) declared = resolve_type(st->b.n);
    Node *init = st->c.n->kind == N_TRY ? st->c.n->a.n : st->c.n;
    Node *outer = ck_open_binding;
    ck_open_binding = declared || (st->flags & NF_DISCARD) ? 0 : init; /* its call may not leave effects open */
    Type *t = check_expr(st->c.n, declared);
    ck_open_binding = outer;
    if (declared) {
        expect_type(st->c.n, declared, t);
        t = declared;
    }
    if (ty_is(t, TY_VOID)) {
        ck_err("E0301", st->c.n, str_from_cstr("Expected a value, found `void`."));
        t = t_error;
    }
    st->type = t;
    lambda_fix_binding(st, t);
    if (st->flags & NF_DISCARD) { /* `let _ = e;`: a result may not be discarded */
        st->e.i = -1;
        if (ty_is(t, TY_RESULT)) ck_err1("E0404", st->c.n, M_UNHANDLED, ty_name(t));
        return;
    }
    if (!st->a.n) return;
    Sym *s = new_local(st->a.n, t, st->flags & NF_MUT);
    st->e.i = s->slot;
    s->decl = st;
}

Node *ck_set_place, *ck_set_value;

static void check_set(Node *st)
{
    Node *place = st->a.n;
    if (place->kind == N_IDENT) {
        Sym *s = scope_find(place->a.s);
        if (s && s->kind == SYM_CONST) { /* spec 031 */
            Type *t = const_eval(s->decl, place);
            ck_err1("E0208", place, "`$1` is a constant and cannot be changed.", place->a.s);
            check_expr(st->b.n, ty_bad(t) ? 0 : t);
            return;
        }
        if (s && s->kind == SYM_LOCAL && !(s->flags & SYF_MUT)) { /* a `let` or a parameter */
            Node *decl = s->decl;
            int is_let = decl && decl->kind == N_LET;
            int kind = decl ? decl->kind : 0; /* bug sweep 2, finding 71: all but `let` were "a parameter" */
            char *tmpl = is_let          ? "`$1` is declared with `let` and cannot be changed. Declare it with `var`."
                         : kind == N_FOR ? "`$1` is the loop's variable and cannot be changed: copy it into a `var`."
                         : kind == N_ARM ? "`$1` is bound by the `match` arm and cannot be changed: copy it into a `var`."
                                         : "`$1` is a parameter and cannot be changed.";
            Diag *d = ck_err1("E0208", place, tmpl, place->a.s);
            if (is_let) diag_add_fix(d, (int)decl->file, decl->start, decl->start + 3, str_from_cstr("var"));
        }
        if (s && s->kind == SYM_FN) /* its node has no slot: the assignment would write slot 0 */
            ck_err1("E0208", place, "`$1` is a function and cannot be changed.", place->a.s);
    }
    ck_set_place = place, ck_set_value = st->b.n; /* spec 056: a renamed field's fix converts the value */
    Type *pt = check_place(place, 0);
    ck_set_place = ck_set_value = 0;
    if (place->kind == N_FIELD && place->a.n->type && ty_is(place->a.n->type, TY_RECORD) &&
        case_record(place->a.n->type->decl.n)) /* spec 060 */
        ck_err1("E0344", place, "The fields of a case are read-only: build a new value, `$1 { ... }`.",
                place->a.n->type->decl.n->a.n->a.s);
    if (place->kind == N_INDEX && place->a.n->type && ty_is(place->a.n->type, TY_BYTES)) { /* spec 021 */
        ck_err("E0308", place, str_from_cstr("`bytes` cannot be changed: build new bytes with `slice`, `+` or "
                                             "`std.bytes.from_ints`."));
        check_expr(st->b.n, t_int);
        return;
    }
    Type *vt = check_expr(st->b.n, pt);
    expect_type(st->b.n, pt, vt);
}

/* Spec 046: e names a `let` or a parameter (a variable the body cannot make name something else). */
static int fixed_local(Node *e)
{
    if (!e || e->kind != N_IDENT || !e->b.p) return 0;
    Sym *s = (Sym *)e->b.p;
    return s->kind == SYM_LOCAL && !(s->flags & SYF_MUT);
}

static int same_ident(Node *e, Str *name)
{
    return e && e->kind == N_IDENT && str_eq(e->a.s, name);
}

/* W0403: `for k in keys(m) { let v = m[k];` and `for i in 0..len(xs) { let x = xs[i];`, with m or xs
 * a `let` or a parameter, are the two-variable loop written out; the fix writes that loop. (A loop
 * with two variables visits what the collection had when the loop began, as these do.) */
static void for_reads_entry(Node *st)
{
    if ((st->flags & NF_PAIR) || !st->a.n || !st->d.n || !st->d.n->a.v || st->d.n->a.v->n == 0) return;
    Node *coll = 0; /* the map or list */
    Node *head = st->b.n;
    if (!st->c.n) { /* for K in keys(M) */
        if (head->kind != N_CALL || head->d.i != BI_KEYS || !head->b.v || head->b.v->n != 1) return;
        coll = head->b.v->data[0].n;
        if (!coll->type || (coll->type->kind != TY_MAP && coll->type->kind != TY_OMAP)) return;
    } else { /* for I in 0..len(XS) */
        Node *end = st->c.n;
        if (head->kind != N_INT || head->a.i != 0 || (head->flags & NF_CONST)) return;
        if (end->kind != N_CALL || end->d.i != BI_LEN || !end->b.v || end->b.v->n != 1) return;
        coll = end->b.v->data[0].n;
        if (!coll->type || coll->type->kind != TY_LIST) return;
    }
    if (!fixed_local(coll)) return;
    Node *let = st->d.n->a.v->data[0].n; /* the body's first statement, with no comment before it */
    if (let->kind != N_LET || (let->flags & NF_MUT) || !let->a.n || let->b.n) return;
    Node *read = let->c.n;
    if (!read || read->kind != N_INDEX || (read->flags & NF_PAREN)) return;
    if (!same_ident(read->a.n, coll->a.s) || !same_ident(read->b.n, st->a.n->a.s)) return;
    SB *sb = sb_new();
    sb_cstr(sb, "for ");
    sb_str(sb, st->a.n->a.s);
    sb_cstr(sb, ", ");
    sb_str(sb, let->a.n->a.s);
    sb_cstr(sb, " in ");
    sb_str(sb, coll->a.s);
    Str *form = sb_finish(sb);
    Diag *d = ck_warn("W0403", st->a.n,
                      msg(st->c.n ? "This loop reads `$1[$2]` first thing: `$3` gives the index and the element together."
                                  : "This loop reads `$1[$2]` first thing: `$3` gives the key and the value together.",
                          coll->a.s, st->a.n->a.s, form));
    diag_add_fix(d, (int)st->file, st->start, let->end, str_concat(form, str_from_cstr(" {")));
}

static void check_for(Node *st)
{
    Sym *saved = ck_scope;
    Type *it = check_expr(st->b.n, 0);
    Type *elem;
    Type *first = 0; /* spec 046: the first variable of `for k, v in m` (key) or `for i, x in xs` (index) */
    if (st->flags & NF_PAIR) {
        if (ty_is(it, TY_MAP) || ty_is(it, TY_OMAP)) {
            first = it->a.t;
            elem = it->b.t;
        } else if (ty_is(it, TY_LIST) || ty_is(it, TY_DEQUE)) {
            first = t_int;
            elem = it->a.t;
        } else {
            first = elem = t_error;
            if (!ty_bad(it)) {
                Diag *d = ck_err1("E0301", st->b.n, "A `for` with two variables goes over a map (key, value), a list or a "
                                                    "deque (index, element), found `$1`.", ty_name(it));
                if (st->a.n && st->c.n && (ty_is(it, TY_STR) || ty_is(it, TY_OSET) || ty_is(it, TY_PQUEUE)))
                    diag_add_fix(d, (int)st->file, st->a.n->start, st->c.n->start, str_from_cstr("")); /* one variable */
            }
        }
    } else if (st->c.n) { /* range: both bounds int */
        expect_type(st->b.n, t_int, it);
        Type *hi = check_expr(st->c.n, t_int);
        expect_type(st->c.n, t_int, hi);
        elem = t_int;
    } else if (ty_is(it, TY_LIST) || ty_is(it, TY_OSET) || ty_is(it, TY_PQUEUE) || ty_is(it, TY_DEQUE)) {
        elem = it->a.t; /* spec 014: collections iterate over a snapshot (a map: `for k in keys(m)`) */
    } else if (ty_is(it, TY_STR)) {
        elem = t_str; /* spec 042: each character (code point) as a one-character str */
    } else {
        elem = t_error;
        if (ty_is(it, TY_BYTES)) /* spec 021 */
            ck_err("E0301", st->b.n,
                   str_from_cstr("`for ... in` needs a list or a range `a..b`, found `bytes`: loop over "
                                 "`std.bytes.to_ints(...)` or over the indexes `0..len(...)`."));
        else if (!ty_bad(it))
            ck_err1("E0301", st->b.n, "`for ... in` needs a list, a `str` or a range `a..b`, found `$1`.", ty_name(it));
    }
    if (st->a.n) {
        Sym *s = new_local(st->a.n, first ? first : elem, 0);
        st->e.i = s->slot;
        s->decl = st; /* (E0208 names it the loop's variable) */
    } else {
        st->e.i = ck_locals++; /* `for _ in`: a slot for the counter, no name */
    }
    if (st->flags & NF_PAIR) { /* the second variable: the next slot, named or not */
        if (st->c.n) new_local(st->c.n, elem, 0)->decl = st;
        else ck_locals++;
    }
    ck_loops++;
    long broke = ck_broke;
    check_block(st->d.n);
    ck_broke = broke;
    ck_loops--;
    scope_leave(saved);
    for_reads_entry(st);
}

static void check_return(Node *st)
{
    mark_terminates(st);
    if (ck_ret == t_collect && st->a.n && is_ok_err_call(st->a.n)) /* `return err("bad")` first: a result, whose */
        ck_ret = ty_result(t_collect); /* value a later ok(v) gives (bug sweep 2, finding 72: E0307) */
    if (ck_ret == t_collect) { /* spec 059: the first return gives the return type; later ones must agree */
        if (!st->a.n) {
            ck_ret = t_void;
            return;
        }
        Type *t = check_expr(st->a.n, 0);
        ck_ret = ty_bad(t) ? t_error : t;
        return;
    }
    if (ty_open_ret(ck_ret) && st->a.n) { /* result[open]: the first value returned gives the value type */
        Type *t = check_expr(st->a.n, is_ok_err_call(st->a.n) ? ck_ret : 0);
        if (t == ck_ret) return; /* err(...): still open */
        if (ty_is(t, TY_RESULT) && err_type(t) == err_type(ck_ret)) {
            ck_ret = t;
            return;
        }
        Type *want = ty_result_e(t_error, ck_ret->b.t); /* named `result[<error>]` */
        if (!ty_bad(t)) ck_mismatch(st->a.n, want, t);
        ck_ret = want;
        return;
    }
    Type *rt = ck_ret ? ck_ret : t_void; /* 0 in tests: like void */
    if (st->a.n) {
        Type *t = check_expr(st->a.n, rt);
        if (!ty_is(rt, TY_VOID)) {
            expect_type(st->a.n, rt, t);
        } else if (!ty_bad(t) && ck_fn) {
            ck_err1("E0301", st->a.n, "`$1` returns nothing, but a value is returned here.", ck_fn->a.n->a.s);
        }
        return;
    }
    if (ty_is(rt, TY_VOID) || ty_bad(rt)) return; /* `return;` where a value is needed */
    Str *name = ck_fn->a.n->a.s;
    Str *tn = ty_name(rt);
    ck_err("E0301", st, msg("`$1` must return `$2`.", name, tn, 0));
}

/* A call or try statement: exit() and todo() never return; an unused value or result is an error. */
static void check_expr_stmt(Node *st)
{
    Node *e = st->a.n;
    ck_stmt_call = e;
    Type *t = check_expr(e, 0);
    ck_stmt_call = 0;
    if (ty_bad(t)) return;
    int is_try = e->kind == N_TRY;
    if (e->kind == N_CALL) {
        if (e->d.i == B_TODO) {
            mark_terminates(st);
            return;
        }
        if (e->d.i == B_EXIT) mark_terminates(st);
    }
    if (ty_is(t, TY_VOID)) return;
    if (!is_try && ty_is(t, TY_RESULT)) { /* an ignored result: E0404 (fix: try) */
        Diag *d = ck_err1("E0404", e, M_UNHANDLED, ty_name(t));
        if (ck_ret && ty_is(ck_ret, TY_RESULT))
            diag_add_fix(d, (int)e->file, e->start, e->start, str_from_cstr("try "));
        return;
    }
    if (e->kind == N_CALL && e->d.i == B_EXPECT_OK) return; /* spec 165: the check is what it is called for */
    Diag *d = ck_err1("E0405", e, "The `$1` returned by this call is ignored. Use it or write `let _ = ...`.",
                      ty_name(t)); /* an ignored value (fix: let _ = ) */
    diag_add_fix(d, (int)e->file, e->start, e->start, str_from_cstr("let _ = "));
}

/* An `if` and its `else if`s; head: the first one, the statement a fix can insert before. */
static void check_if(Node *st, Node *head)
{
    ck_cur_stmt = head;
    check_cond(st->a.n);
    check_block(st->b.n);
    if (!st->c.n) return;
    if (st->c.n->kind == N_IF)
        check_if(st->c.n, head);
    else
        check_block(st->c.n);
    if (terminates(st->b.n) && terminates(st->c.n)) mark_terminates(st);
}

void check_stmt(Node *st)
{
    ck_cur_stmt = st;
    switch (st->kind) {
    case N_LET: check_let(st); break;
    case N_SET: check_set(st); break;
    case N_IF: check_if(st, st); break;
    case N_WHILE: {
        check_cond(st->a.n);
        long saved = ck_broke;
        ck_broke = 0;
        ck_loops++;
        check_block(st->b.n);
        ck_loops--;
        long broke = ck_broke;
        ck_broke = saved;
        Node *c = st->a.n; /* `while true` without break never falls through */
        if (!broke && c->kind == N_BOOL && c->a.i) mark_terminates(st);
        break;
    }
    case N_FOR: check_for(st); break;
    case N_MATCH: check_match(st); break;
    case N_RETURN: check_return(st); break;
    case N_BREAK:
    case N_CONTINUE: {
        char *kw = "continue";
        if (st->kind == N_BREAK) {
            ck_broke = 1;
            kw = "break";
        }
        mark_terminates(st);
        if (!ck_loops) ck_err1("E0407", st, "`$1` can only be used inside a loop.", str_from_cstr(kw));
        break;
    }
    case N_EXPR_STMT: check_expr_stmt(st); break;
    default: break; /* N_ERROR, comments */
    }
}

void check_cond(Node *expr)
{
    Type *t = check_expr(expr, t_bool);
    if (ty_is(t, TY_BOOL) || ty_bad(t)) return;
    ck_err1("E0301", expr, "A condition must be `bool`, found `$1`.", ty_name(t));
}

/* Spec 060: the value of a checked arm (a literal, a negated int literal, or a constant turned into its
 * literal by const_use): 1, with *i or *s set; 0 for anything else. */
static int arm_value(Node *v, long *i, Str **s)
{
    if (v->kind == N_INT) return *i = v->a.i, 1;
    if (v->kind == N_STR) return *s = v->a.s, 1;
    if (v->kind == N_UNARY && v->a.n && v->a.n->kind == N_INT) return *i = -v->a.n->a.i, 1;
    return 0;
}

static Node *arm_prev, *arm_next; /* spec 090: check_match's neighbours of the arm being checked (fixes) */
static void repeated_case_fix(Diag *d, Node *arm);

/* Spec 060: a match on an int or str: each arm a literal or a constant of the scrutinee's type, distinct
 * (E0402), and one `else` last (E0414 when missing, with a fix inserting it). */
static void check_value_match(Node *match, Type *st)
{
    Vec *arms = match->b.v;
    Vec *seen = vec_new(); /* the arms checked so far, with a value */
    int all_end = 1, has_else = 0;
    for (long k = 0; k < arms->n; k++) {
        Node *arm = vec_get(arms, k);
        Sym *saved = ck_scope;
        if (arm->kind == N_ELSE_ARM) {
            has_else = 1;
            check_block(arm->c.n);
            scope_leave(saved);
            if (!terminates(arm->c.n)) all_end = 0;
            continue;
        }
        if (arm->kind != N_ARM) continue;
        arm->d.i = -1;
        Node *v = arm->a.n;
        if (v && v->kind == N_NAME) v->kind = N_IDENT; /* a constant's name: checked as a use of it */
        if (v) {
            Type *t = check_expr(v, st);
            long iv = 0;
            Str *sv = 0;
            if (!ty_bad(t) && t != st) {
                ck_mismatch(v, st, t);
            } else if (!ty_bad(t) && !arm_value(v, &iv, &sv)) {
                ck_err1("E0201", v, "A `match` arm is a literal or a constant of type `$1`.", ty_name(st));
            } else if (!ty_bad(t)) {
                int repeat = 0;
                for (long j = 0; j < seen->n && !repeat; j++) {
                    long jv = 0;
                    Str *js = 0;
                    arm_value(((Node *)vec_get(seen, j))->a.n, &jv, &js);
                    repeat = sv ? (js && str_eq(js, sv)) : (!js && jv == iv);
                }
                if (repeat) {
                    Diag *d = ck_err("E0402", v, str_from_cstr("This value is handled by an earlier arm."));
                    arm_prev = k > 0 ? vec_get(arms, k - 1) : 0; /* spec 090: in a group, only the value */
                    arm_next = k + 1 < arms->n ? vec_get(arms, k + 1) : 0;
                    repeated_case_fix(d, arm);
                    arm_prev = arm_next = 0;
                } else {
                    vec_push(seen, arm);
                }
            }
        }
        if (arm->b.n) ck_err1("E0301", arm->b.n, "An arm of a `match` on `$1` binds nothing.", ty_name(st));
        if (arm->c.n) { /* (spec 090: a joined arm runs the next one's body) */
            check_block(arm->c.n);
            if (!terminates(arm->c.n)) all_end = 0;
        }
        scope_leave(saved);
    }
    if (!has_else) {
        Diag *d = diag_add("E0414", SEV_ERROR, (int)match->file, match->start, match->a.n->end,
                           str_from_cstr("A `match` on an `int` or `str` ends with `else { }`: values not listed go "
                                         "there."));
        long at = (long)match->end - 1;
        diag_add_fix(d, (int)match->file, at, at, str_from_cstr("else {\n}\n"));
        return;
    }
    if (all_end) mark_terminates(match);
}


/* Spec 090: E0416 when arms[i] binds a name and is one of several cases sharing an arm. */
static void check_group_binding(Vec *arms, long i)
{
    Node *arm = vec_get(arms, i);
    if (!arm->b.n) return;
    Node *other = 0; /* another case of its group: the next one, or the one before */
    if (arm->flags & NF_ARM_JOINED) {
        other = vec_get(arms, i + 1);
    } else if (i > 0) {
        Node *prev = vec_get(arms, i - 1);
        if (prev->kind == N_ARM && (prev->flags & NF_ARM_JOINED)) other = prev;
    }
    if (!other || !other->a.n) return;
    ck_err("E0416", arm->b.n,
           msg("`$1` would not exist when `$2` matched: an arm with several cases binds nothing; write `case $3($1) { ... }` as its own arm.",
               arm->b.n->a.s, src_text(other->a.n), arm->a.n->a.s));
}

/* E0415 for an `else` in a match on a variant or a result. Spec 172: it stands for the cases that are missing, and the fix
 * writes them in its place (`case a, b(_)`); with none missing it removes the arm. */
static void report_else(Node *match, Node *arm, Type *type, long *seen, long ncases)
{
    SB *list = sb_new(), *pattern = sb_new();
    long missing = 0;
    for (long i = 0; i < ncases; i++) {
        if (seen[i]) continue;
        Str *name = case_name(type, i);
        sb_cstr(list, missing ? ", `" : "`");
        sb_str(list, name);
        sb_byte(list, '`');
        sb_cstr(pattern, missing ? ", " : "case ");
        sb_str(pattern, name);
        if (case_payload(type, i)) sb_cstr(pattern, "(_)");
        else if (type->kind == TY_RESULT) sb_cstr(pattern, "()"); /* `case ok()` of a result[void] */
        missing++;
    }
    if (arm->flags & NF_DISCARD) diag_drop("E0110", (int)arm->file, arm->start); /* `case _`: `else` would be no better */
    char *kind = type->kind == TY_RESULT ? "`result`" : "variant";
    if (has_unknown_arm(match)) { /* a misspelt case is not missing: its fix comes first */
        ck_err1("E0415", arm, "A `match` on a $1 lists every case: no `else`.", str_from_cstr(kind));
        return;
    }
    if (!missing) {
        Diag *d = ck_err1("E0415", arm, "A `match` on a $1 lists every case, and this one does: remove the `else`.", str_from_cstr(kind));
        diag_add_fix(d, (int)arm->file, arm->start, arm->end, str_new(0, 0));
        return;
    }
    Diag *d = ck_err("E0415", arm, msg("A `match` on a $1 lists every case: name the others instead of `else`: $2.", str_from_cstr(kind), sb_finish(list), 0));
    char *t = file_get((int)arm->file)->text;
    long end = arm->start + 4; /* `else`, or `case _` */
    if (arm->flags & NF_DISCARD)
        while (t[end - 1] != '_') end++;
    diag_add_fix(d, (int)arm->file, arm->start, end, sb_finish(pattern));
}

void check_match(Node *match)
{
    Node *saved = ck_result_ctx; /* spec 056: arms `ok`/`err` read a lookup's call as the result it gave before */
    for (long i = 0; i < match->b.v->n; i++) {
        Node *arm = vec_get(match->b.v, i);
        if (arm->kind == N_ARM && arm->a.n && arm->a.n->kind == N_NAME &&
            (str_eq_cstr(arm->a.n->a.s, "ok") || str_eq_cstr(arm->a.n->a.s, "err")))
            ck_result_ctx = match->a.n;
    }
    Type *st = check_expr(match->a.n, 0); /* scrutinee type */
    ck_result_ctx = saved;
    long ncases = 0;
    if (ty_is(st, TY_INT) || ty_is(st, TY_STR)) { /* spec 060 */
        check_value_match(match, st);
        return;
    }
    if (ty_is(st, TY_RESULT)) {
        ncases = 2;
    } else if (ty_is(st, TY_VARIANT)) {
        ncases = count_members(st->decl.n->b.v);
    } else { /* not matchable: check arm bodies only */
        if (!ty_bad(st))
            ck_err1("E0345", match->a.n,
                    "`match` takes a variant, a `result`, an `int` or a `str`, found `$1`: use `if`.", ty_name(st));
        st = t_error;
    }
    long *seen = alloc((ncases + 1) * 8);
    Vec *arms = match->b.v;
    int all_end = 1; /* all arms terminate */
    Node *else_arm = 0;
    Sym *group_scope = 0;
    for (long i = 0; i < arms->n; i++) {
        Node *arm = vec_get(arms, i);
        if (arm->kind == N_ELSE_ARM) { /* spec 060: a variant or result match lists every case instead */
            Sym *outer = ck_scope;
            check_block(arm->c.n);
            scope_leave(outer);
            if (!terminates(arm->c.n)) all_end = 0;
            else_arm = arm;
            continue;
        }
        if (arm->kind != N_ARM) continue;
        check_group_binding(arms, i);
        if (!group_scope) group_scope = ck_scope; /* spec 090: a group's bindings stay until its body (E0416 alone) */
        arm_prev = i > 0 ? vec_get(arms, i - 1) : 0;
        arm_next = i + 1 < arms->n ? vec_get(arms, i + 1) : 0;
        check_arm(arm, st, seen);
        arm_prev = arm_next = 0;
        if (arm->flags & NF_ARM_JOINED) continue;
        scope_leave(group_scope);
        group_scope = 0;
        if (!terminates(arm->c.n)) all_end = 0;
    }
    if (ty_bad(st)) return;
    if (else_arm) {
        report_else(match, else_arm, st, seen, ncases);
        if (all_end) mark_terminates(match); /* (spec 172: no E0403 beside it) */
        return;
    }
    if (has_unknown_arm(match)) return; /* its fix comes first, no E0401 */
    if (report_missing_cases(match, st, seen, ncases)) return;
    if (all_end) mark_terminates(match);
}

/* Number of non-comment members of a record or variant. */
long count_members(Vec *v)
{
    long n = 0;
    for (long i = 0; i < v->n; i++)
        if (v->data[i].n->kind != N_COMMENT) n++;
    return n;
}

/* The index-th non-comment member. */
Node *member_at(Vec *v, long index)
{
    for (long i = 0; i < v->n; i++) {
        Node *m = v->data[i].n;
        if (m->kind == N_COMMENT) continue;
        if (!index--) return m;
    }
    return 0;
}

/* The non-comment member at or after *at, which moves past it; 0 at the end. A loop over all the members
 * uses this: member_at in a loop walks them again for each. */
Node *next_member(Vec *v, long *at)
{
    while (*at < v->n) {
        Node *m = v->data[(*at)++].n;
        if (m->kind != N_COMMENT) return m;
    }
    return 0;
}

/* Index of the member with this name, or -1. */
long member_index(Vec *v, Str *name)
{
    /* one pass (member_at for each index walked the members again: a match listing every case of a
       variant of 4,000 cases took 5 s, bug sweep 2, finding 66) */
    long k = 0;
    for (long i = 0; i < v->n; i++) {
        Node *m = v->data[i].n;
        if (m->kind == N_COMMENT) continue;
        if (str_eq(m->a.n->a.s, name)) return k;
        k++;
    }
    return -1;
}

Str *case_name(Type *scrutinee, long index)
{
    if (scrutinee->kind == TY_RESULT) return str_from_cstr(index ? "err" : "ok");
    return member_at(scrutinee->decl.n->b.v, index)->a.n->a.s;
}

/* Payload type of a case, or 0 when it has none. */
Type *case_payload(Type *scrutinee, long index)
{
    if (scrutinee->kind == TY_RESULT) {
        if (index) return err_type(scrutinee); /* spec 032 */
        Type *a = scrutinee->a.t;
        return a->kind == TY_VOID ? 0 : a;
    }
    Node *pn = member_at(scrutinee->decl.n->b.v, index)->b.n; /* payload type node */
    if (!pn) return 0;
    return field_type_in(scrutinee, pn->type); /* in an instance, with its type arguments */
}

long case_index(Type *scrutinee, Str *name)
{
    if (scrutinee->kind != TY_RESULT) return member_index(scrutinee->decl.n->b.v, name);
    if (str_eq_cstr(name, "ok")) return 0;
    if (str_eq_cstr(name, "err")) return 1;
    return -1;
}

int str_eq_cstr(Str *str, char *s)
{
    for (long i = 0; i < str->len; i++) /* (no pass over s for its length first: most calls differ early) */
        if (s[i] != str->data[i] || !s[i]) return 0;
    return !s[str->len];
}

/* Spec 009: `case ok()` is the success pattern of a `result[void]` (as `ok()` builds it). Elsewhere
 * empty parentheses are E0411; `case ok(_)` and `case ok` on a `result[void]` are W0402. Both fixes
 * rewrite the pattern, from the case name to the arm's block. */
static void check_ok_pattern(Node *arm, Type *scrutinee, long idx)
{
    Node *cn = arm->a.n;
    Type *pt = case_payload(scrutinee, idx);
    int void_ok = scrutinee->kind == TY_RESULT && idx == 0 && scrutinee->a.t->kind == TY_VOID;
    long end = arm->c.n ? arm->c.n->start : arm->end - 1; /* the block's `{`, or (spec 090) a joined arm's `,` */
    char *gap = arm->c.n ? " " : ""; /* (the fixes keep the space before `{`) */
    if (arm->flags & NF_EMPTY_ARM) {
        if (void_ok) return;
        int value = pt != 0; /* the case carries a value (case_payload: 0 for none, and for ok() of void) */
        Str *form = str_concat(cn->a.s, str_from_cstr(value ? "(_)" : ""));
        Diag *d = ck_err("E0411", cn,
                         msg(value ? "`case $1()` matches only the success of a `result[void]`; write `case $2` to "
                                     "ignore the value."
                                   : "`case $1()` matches only the success of a `result[void]`; `$1` has no value: "
                                     "write `case $2`.",
                             cn->a.s, form, 0));
        diag_add_fix(d, (int)arm->file, cn->start, end, str_concat(form, str_from_cstr(gap)));
    } else if (void_ok && !arm->b.n) { /* `case ok(_)` or `case ok` */
        Diag *d = ck_warn("W0402", cn, str_from_cstr("Match the success of a `result[void]` with `case ok()`, as `ok()` "
                                                     "builds it."));
        diag_add_fix(d, (int)arm->file, cn->start, end, str_concat(str_from_cstr("ok()"), str_from_cstr(gap)));
    }
}

/* The end of an arm's pattern: before its body's `{` and the blanks there (there may be none). */
static long pattern_end(Node *arm)
{
    char *t = file_get((int)arm->file)->text;
    long at = arm->c.n->start;
    while (at > arm->a.n->end && (t[at - 1] == ' ' || t[at - 1] == '\t' || t[at - 1] == '\n' || t[at - 1] == '\r')) at--;
    return at;
}

/* The span a fix removes for a repeated case: the arm, or (spec 090) in a group only its pattern and a `,`. */
static void repeated_case_fix(Diag *d, Node *arm)
{
    int joined = arm->flags & NF_ARM_JOINED;
    int last = !joined && arm_prev && arm_prev->kind == N_ARM && (arm_prev->flags & NF_ARM_JOINED);
    if (joined && arm_next) /* its pattern and the `, ` after it (`case` kept) */
        diag_add_fix(d, (int)arm->file, arm->a.n->start, arm_next->start, str_new(0, 0));
    else if (last) /* the last: from the `,` before it to its body's `{` (the space kept) */
        diag_add_fix(d, (int)arm->file, arm_prev->end - 1, pattern_end(arm), str_new(0, 0));
    else
        diag_add_fix(d, (int)arm->file, arm->start, arm->end, str_new(0, 0));
}

void check_arm(Node *arm, Type *scrutinee, long *seen)
{
    Sym *saved = ck_scope;
    arm->d.i = -1;
    int silent = ty_bad(scrutinee); /* bind the name without checks (no cascade) */
    if (!silent && arm->a.n && arm->a.n->kind != N_NAME) { /* spec 060's `case 0`, `case "red"`: int and str only */
        ck_err("E0201", arm->a.n, msg("`$1` is a value, not a case of `$2`: values are matched on an `int` or a `str`.",
                                      src_text(arm->a.n), ty_name(scrutinee), 0));
        silent = 1; /* (bug sweep 2, finding 6: the value was read as a case name) */
    }
    if (!silent && arm->a.n) {
        Node *cn = arm->a.n;
        long idx = case_index(scrutinee, cn->a.s);
        if (idx < 0 && scrutinee->kind == TY_VARIANT) idx = libchange_case(scrutinee->decl.n, cn); /* spec 056 */
        if (idx < 0) { /* unknown case */
            Str *tn = ty_name(scrutinee);
            Diag *d = ck_err("E0201", cn, msg("`$1` is not a case of `$2`.", cn->a.s, tn, 0));
            suggest_case(d, scrutinee, cn);
            silent = 1;
        } else {
            arm->d.i = idx;
            if (scrutinee->kind == TY_VARIANT) /* spec 006 reference log: (variant, case); not ok/err */
                q_note((long)scrutinee->decl.p, idx, cn, RR_USE);
            if (seen[idx]) { /* duplicate arm: E0402, fix removes it */
                Diag *d = ck_err1("E0402", cn, "Case `$1` is handled twice.", cn->a.s);
                repeated_case_fix(d, arm);
            } else {
                seen[idx] = 1;
            }
            check_ok_pattern(arm, scrutinee, idx);
            if (arm->b.n) { /* payload binding */
                Type *pt = case_payload(scrutinee, idx);
                if (!pt) {
                    ck_err1("E0301", arm->b.n, "Case `$1` has no payload to bind.", cn->a.s);
                    pt = t_error;
                }
                arm->type = pt; /* spec 006: the binding's type (values in runtime errors) */
                Sym *s = new_local(arm->b.n, pt, 0);
                arm->e.i = s->slot;
                s->decl = arm; /* (E0208 names it the arm's binding) */
            }
        }
    }
    if (silent && arm->b.n) {
        Sym *s = new_local(arm->b.n, t_error, 0);
        s->flags |= SYF_USED;
    }
    if (!arm->c.n) return; /* spec 090: a joined arm: its binding stays for the group's body (check_match) */
    check_block(arm->c.n);
    scope_leave(saved);
}

/* E0401 listing every unhandled case (with a fix inserting their arms). 1 = reported. */
int report_missing_cases(Node *match, Type *type, long *seen, long ncases)
{
    SB *list = sb_new(); /* for the message */
    SB *arms = sb_new(); /* for the fix */
    long missing = 0;
    for (long i = 0; i < ncases; i++) {
        if (seen[i]) continue;
        if (missing) sb_cstr(list, ", ");
        missing++;
        Str *name = case_name(type, i);
        sb_byte(list, '`');
        sb_str(list, name);
        sb_byte(list, '`');
        sb_cstr(arms, "case "); /* "case name(_) {\n}\n" (payload) or "case name {\n}\n" */
        sb_str(arms, name);
        if (case_payload(type, i)) sb_cstr(arms, "(_)");
        sb_cstr(arms, " {\n}\n");
    }
    if (!missing) return 0;
    Str *m = msg("This `match` is missing cases: $1.", sb_finish(list), 0, 0);
    Diag *d = diag_add("E0401", SEV_ERROR, (int)match->file, match->start, match->a.n->end, m);
    long at = (long)match->end - 1; /* insert the arms before the closing brace */
    diag_add_fix(d, (int)match->file, at, at, sb_finish(arms));
    return 1;
}

/* Spec 060: decl is a case's hidden record (its name `Variant.case` has a dot, no written record's does). */
int case_record(Node *decl)
{
    if (!decl || decl->kind != N_RECORD) return 0;
    Str *name = decl->a.n->a.s; /* (no allocation: type names are also rendered at run time, for a trace) */
    for (long i = 0; i < name->len; i++)
        if (name->data[i] == '.') return 1;
    return 0;
}

/* Spec 060: each case with fields has a hidden record (research R1), defined in the file scope under its
 * name `Variant.case` (no naming check: the name is its variant's and its case's), exported with its
 * variant so importers bind it as `m.Variant.case`. */
static void define_hidden_records(Vec *items)
{
    for (long i = 0; i < items->n; i++) {
        Node *it = vec_get(items, i);
        if (it->kind != N_VARIANT || !it->a.n) continue;
        for (long j = 0; j < it->b.v->n; j++) {
            Node *m = vec_get(it->b.v, j);
            if (m->kind != N_CASE_DECL || !m->c.n) continue;
            Node *r = m->c.n;
            if (r->b.v->n == 1) { /* E0216: one value is written `name(T);` */
                Node *f = vec_get(r->b.v, 0);
                FileRec *src = file_get((int)m->file);
                SB *sb = sb_new();
                sb_str(sb, m->a.n->a.s);
                sb_byte(sb, '(');
                sb_str(sb, str_new(src->text + f->b.n->start, (long)f->b.n->end - (long)f->b.n->start));
                sb_cstr(sb, ");");
                Str *form = sb_finish(sb);
                Diag *d = ck_err1("E0216", m->a.n, "A case with one value is written `$1`.", str_new(form->data, form->len - 1));
                diag_add_fix(d, (int)m->file, m->start, m->end, form);
            }
            r->flags |= it->flags & NF_EXPORT;
            if (!scope_find(r->a.n->a.s)) scope_add(sym_new(r->a.n->a.s, SYM_RECORD, r, 0, r->a.n));
        }
    }
}

/* Adds a top-level fn, record or variant to the file scope (E0202 on duplicates). */
void define_item(Node *item)
{
    long kind;
    switch (item->kind) {
    case N_FN: kind = SYM_FN; break;
    case N_RECORD: kind = SYM_RECORD; break;
    case N_VARIANT: kind = SYM_VARIANT; break;
    case N_EFFECTS: kind = SYM_EFFECTS; break;
    case N_CONST: kind = SYM_CONST; break; /* spec 031 */
    default: return;
    }
    Node *nn = item->a.n;
    if (!nn) return;
    int upper = kind != SYM_FN && kind != SYM_CONST; /* types and sets are capitalized */
    check_naming(nn, upper);
    if (builtin_id(nn->a.s)) {
        if (kind == SYM_CONST) item->d.i = CS_BAD; /* spec 031: no value, no W0202 */
        Str *other = kind == SYM_FN ? function_name_for(nn) : kind == SYM_CONST ? local_name_for(nn) : 0;
        ck_err("E0202", nn, msg(other ? "`$1` is a builtin and cannot be redefined: give this one another name, such as `$2`."
                                      : "`$1` is a builtin and cannot be redefined.", nn->a.s, other, 0));
        return;
    }
    Sym *prev = scope_find(nn->a.s);
    if (prev && !is_placeholder(prev)) { /* (a failed import's name: reported there) */
        if (kind == SYM_CONST) item->d.i = CS_BAD; /* spec 031: no value, no W0202 */
        Diag *d = ck_err1("E0202", nn, "`$1` is already defined.", nn->a.s);
        Str *m = msg("`$1` is first defined here.", nn->a.s, 0, 0);
        Node *pn = prev->node;
        diag_add_related(d, (int)pn->file, pn->start, pn->end, m);
        return;
    }
    Sym *s = sym_new(nn->a.s, kind, item, 0, nn);
    s->rename = naming_rename(nn, upper); /* a name that breaks the convention: uses too */
    scope_add(s);
}

/* Resolves the types in a declaration's signature, fields or cases (its type parameters in scope). */
void resolve_item(Node *item)
{
    Sym *saved = ck_scope;
    tparams_push(ty_tparams_of(item), item);
    resolve_item_types(item);
    scope_leave(saved);
}

void resolve_item_types(Node *item)
{
    if (item->kind == N_FN) {
        fx_declare(item);
        Vec *params = item->b.v;
        for (long i = 0; i < params->n; i++) {
            Node *p = vec_get(params, i);
            p->type = resolve_type(p->b.n);
        }
        item->type = item->c.n ? resolve_type(item->c.n) : t_void;
    } else if (item->kind == N_RECORD || item->kind == N_VARIANT) {
        Vec *members = item->b.v; /* fields or cases */
        for (long i = 0; i < members->n; i++) {
            Node *m = vec_get(members, i);
            if (m->kind == N_COMMENT) continue;
            check_naming(m->a.n, 0);
            if (m->b.n) m->b.n->type = resolve_type(m->b.n);
        }
        if (item->kind == N_RECORD) check_field_annotations(item); /* spec 029 */
    }
}

/* Each condition is checked as `bool` with its effects going to a scratch record (as for an
 * anonymous function), so the function's own requirement and vo.effects do not change. Any effect
 * is E0603. A hole in a condition counts for the function (FX_HOLES). */
static void check_clause_vec(Vec *conds, Fx *fx)
{
    if (!conds) return;
    for (long i = 0; i < conds->n; i++) {
        Node *c = vec_get(conds, i);
        Fx *scratch = alloc(FX_SIZE);
        scratch->direct = es_new(0);
        void *outer = fx_swap(scratch);
        check_cond(c);
        fx_swap(outer);
        if (scratch->holes) fx->holes = scratch->holes;
        if (es_is_empty(scratch->direct)) continue;
        EffSet *set = scratch->direct; /* name the effects (builtin needs are kept apart in ES_ANY) */
        unsigned long bits = set->mask | set->any;
        if (bits) set = es_new((long)bits);
        ck_err1("E0603", c, "A contract condition must be pure, but this one needs $1.", fx_render(set));
    }
}

static Fx *ck_old_fx;   /* spec 134: the function whose `ensures` is being checked, or 0 */
static Sym *ck_ret_sym; /* ... and its `ret`, or 0 */
static long ck_in_old;  /* checking the argument of an `old(...)` */
void *ck_old_ret;       /* ck_ret_sym while ck_in_old: `ret` there is E0606 (check_ident_as) */

/* Spec 134: a call `old(e)`. In an `ensures`: e's value at entry, in a frame slot of its own (FX_OLDS:
 * the call, then its slot), compiled by c_prologue; the call stays an N_CALL with neither builtin id
 * nor callee. Elsewhere, when nothing is named `old`: E0608. 0: an ordinary call of something named `old`. */
Type *check_old(Node *call, Type *expected)
{
    if (!ck_old_fx) {
        if (scope_find(call->a.n->a.s)) return 0;
        Fx *fx = (Fx *)ck_fx; /* as report_undefined: no W0201/W0501 from what the call would have used */
        if (fx) fx->holes = 1;
        ck_err("E0608", call->a.n,
               str_from_cstr("`old(...)` is the value as it was when the function started: it works only in `ensures`."));
        check_args_untyped(call);
        return t_error;
    }
    if (ck_in_old || ck_depth) {
        ck_err("E0607", call,
               str_from_cstr(ck_in_old ? "`old(...)` inside `old(...)`: the inner one is already the value at entry."
                                       : "`old(...)` inside an anonymous function: move it outside, to the condition itself."));
        check_args_untyped(call);
        return t_error;
    }
    if (!check_argc(call, 1)) return t_error;
    ck_in_old = 1;
    ck_old_ret = ck_ret_sym;
    Type *t = check_expr(vec_get(call->b.v, 0), expected);
    ck_in_old = 0;
    ck_old_ret = 0;
    if (!ck_old_fx->olds) ck_old_fx->olds = vec_new();
    vec_push(ck_old_fx->olds, call);
    vec_push(ck_old_fx->olds, (void *)ck_locals++);
    return t;
}

/* Contract clauses (spec 005 research R14, R15), after the parameters are bound: each a pure
 * `bool`. `ensures` also sees `ret` (slot FX_RETSLOT), in a scope popped before the body. */
static void check_clauses(Node *fn)
{
    if (!fn->a.n) return;
    Fx *fx = fn->a.n->b.fx;
    if (!fx) return;
    check_clause_vec(fx->requires_, fx);
    Vec *ensures = fx->ensures;
    fx->olds = 0;
    if (!ensures) return;
    Sym *saved = ck_scope;
    ck_ret_sym = 0;
    if (!ty_is(fn->type, TY_VOID)) { /* `ret`: a name at the first `ensures` condition */
        Node *ret = alloc(NODE_SIZE);
        ret->kind = N_NAME;
        Node *first = ensures->data[0].n;
        ret->file = first->file;
        ret->start = first->start;
        ret->end = first->end;
        ret->a.s = str_from_cstr("ret");
        Sym *s = new_local(ret, ck_ret, 0);
        s->flags |= SYF_USED;
        fx->retslot = s->slot;
        ck_ret_sym = s;
    }
    ck_old_fx = fx;
    check_clause_vec(ensures, fx);
    ck_old_fx = 0;
    scope_leave(saved);
}

void check_fn(Node *fn)
{
    fx_begin(fn);
    ck_fn = fn;
    ck_ret = fn->type;
    ck_in_test = file_in_tests((int)fn->file) ? 3 : 0; /* spec 107: a function of tests/ may check (expect) */
    ck_loops = 0;
    ck_locals = 0;
    Sym *saved = ck_scope;
    tparams_push(ty_tparams_of(fn), fn); /* type parameters, then parameters */
    Vec *params = fn->b.v;               /* parameters become the first locals */
    for (long i = 0; i < params->n; i++) {
        Node *p = vec_get(params, i);
        Sym *s = new_local(p->a.n, p->type, 0);
        p->e.i = s->slot;
        s->flags |= SYF_USED; /* parameters are never reported as unused */
    }
    check_clauses(fn);
    if (fn->d.n) {
        check_block(fn->d.n);
        long k = fn->type->kind; /* E0403: a value-returning function that can fall off its end */
        if (k != TY_VOID && k != TY_ERROR && !terminates(fn->d.n))
            ck_err1("E0403", fn->a.n, "`$1` can reach its end without returning a value.", fn->a.n->a.s);
    }
    fx_end();
    scope_leave(saved);
    fn->e.i = ck_locals;
}

/* A test, or a property (ck_in_test 2): its parameters are the first locals (E0602 when a
 * parameter's type cannot be generated). */
void check_test(Node *test)
{
    fx_declare(test);
    fx_begin(test);
    ck_fn = 0;
    ck_ret = 0;
    ck_in_test = 1;
    ck_loops = 0;
    ck_locals = 0;
    ck_test_checks = 0;
    ck_test_holes = 0;
    Sym *saved = ck_scope;
    int prop = test->flags & NF_PROP;
    if (prop) {
        ck_in_test = 2;
        for (long i = 0; i < test->d.fx->params->n; i++) {
            Node *p = vec_get(test->d.fx->params, i);
            p->type = resolve_type(p->b.n);
            int why = prop_generatable(p->type);
            if (why) {
                char *tmpl = why == 1   ? "Cannot generate values of `$1` for `$2`: it contains a function type."
                             : why == 3 ? "Cannot generate values of `$1` for `$2`: its elements have no built-in order."
                                        : "Cannot generate values of `$1` for `$2`: it has no finite value.";
                Str *tn = ty_name(p->type);
                ck_err("E0602", p, msg(tmpl, tn, p->a.n->a.s, 0));
            }
            Sym *s = new_local(p->a.n, p->type, 0);
            p->e.i = s->slot;
            s->flags |= SYF_USED; /* parameters are never reported as unused */
        }
    }
    if (test->b.n) check_block(test->b.n);
    if (!ck_test_checks && !ck_test_holes) { /* spec 018: W0602 at the `test` / `prop` keyword */
        Str *m = msg("`test \"$1\"` checks nothing: it has no `expect`, `expect_eq` or `expect_ok`, so it can only fail by a "
                     "runtime error.", test->a.s, 0, 0);
        diag_add("W0602", SEV_WARNING, (int)test->file, test->start, test->start + 4, m);
    }
    fx_end();
    if (prop) scope_leave(saved);
    test->e.i = ck_locals;
    ck_in_test = 0;
}

/* E0202 when two tests in a file share a name. */
void check_tests_unique(Vec *items)
{
    Map *seen = map_new();
    GC_ROOT(&seen);
    for (long i = 0; i < items->n; i++) {
        Node *t = vec_get(items, i);
        if (t->kind != N_TEST || !t->a.s) continue;
        if (map_find(seen, (long)t->a.s, t_str) >= 0)
            ck_err1("E0202", t, "`test \"$1\"` already exists.", t->a.s);
        else
            map_set(seen, (long)t->a.s, 1, t_str);
    }
    GC_UNROOT(1);
}

Node *find_main(Vec *items)
{
    for (long i = 0; i < items->n; i++) {
        Node *it = vec_get(items, i);
        if (it->kind == N_FN && it->a.n && str_eq_cstr(it->a.n->a.s, "main")) return it;
    }
    return 0;
}

/* For `run`: E0408 without main, E0409 for a wrong signature. */
void check_main(int file, Node *fn)
{
    if (!fn) {
        diag_add("E0408", SEV_ERROR, file, 0, 0, str_from_cstr("`vo run` and `vo build` need a `fn main()`."));
        return;
    }
    if (fn->b.v->n == 0) {
        Type *t = fn->type;
        if (t->kind == TY_VOID || t->kind == TY_ERROR) return;
        if (t->kind == TY_RESULT && t->a.t->kind == TY_VOID && !t->b.t) return;
        if (t->kind == TY_RESULT && t->a.t->kind == TY_VOID) { /* spec 032: a typed error */
            ck_err("E0409", fn->a.n,
                   str_from_cstr("`main` returns `result[void]`, whose error is a message: convert a typed error with "
                                 "`map_err` before it reaches `main`."));
            return;
        }
    }
    ck_err("E0409", fn->a.n, str_from_cstr("`main` must be `fn main()` or `fn main() -> result[void]`."));
}

/* Declarations, signatures, then bodies of one parsed file. */
/* E0210 for each record or variant of this file without `export` that the resolved type node of an
 * exported item names (spec 010 research R3); item is that item's name, for the message. */
static void export_type(Node *tn, Node *item)
{
    if (!tn || tn->kind != N_TYPE_NODE) return;
    switch (tn->a.i) {
    case TY_LIST:
    case TY_RESULT:
        export_type(tn->b.n, item);
        if (tn->c.n) export_type(tn->c.n, item); /* spec 032 */
        break;
    case TY_MAP:
        export_type(tn->b.n, item);
        export_type(tn->c.n, item);
        break;
    case TY_FUNC:
        for (long i = 0; i < tn->b.v->n; i++) export_type(vec_get(tn->b.v, i), item);
        export_type(tn->c.n, item);
        break;
    case TY_NAMED: {
        Type *t = tn->type;
        if (t && (t->kind == TY_RECORD || t->kind == TY_VARIANT)) {
            Node *decl = t->decl.n;
            if (decl && decl->file == tn->file && !(decl->flags & NF_EXPORT))
                export_needed("E0210", tn->b.n, decl,
                              msg("`export $1` uses `$2`, which is not exported.", item->a.n->a.s, tn->b.n->a.s, 0));
        }
        if (tn->c.v)
            for (long i = 0; i < tn->c.v->n; i++) export_type(vec_get(tn->c.v, i), item);
        break;
    }
    default: break;
    }
}

/* E0210 over every exported item's parameter, result, field and case types. */
static void check_export_types(Vec *items)
{
    for (long i = 0; i < items->n; i++) {
        Node *it = vec_get(items, i);
        if (!(it->flags & NF_EXPORT) || !it->a.n) continue;
        if (it->kind == N_FN) {
            for (long j = 0; j < it->b.v->n; j++) export_type(((Node *)vec_get(it->b.v, j))->b.n, it);
            export_type(it->c.n, it);
        } else if (it->kind == N_RECORD || it->kind == N_VARIANT) { /* fields or cases; comments are skipped */
            for (long j = 0; j < it->b.v->n; j++) {
                Node *m = vec_get(it->b.v, j);
                if (m->kind == N_FIELD_DECL || (m->kind == N_CASE_DECL && !m->c.n)) export_type(m->b.n, it);
                if (m->kind == N_CASE_DECL && m->c.n) /* spec 060: a case's fields, as the variant's own */
                    for (long f = 0; f < m->c.n->b.v->n; f++) {
                        Node *fd = vec_get(m->c.n->b.v, f);
                        if (fd->kind == N_FIELD_DECL) export_type(fd->b.n, it);
                    }
            }
        }
    }
}

/* ---- spec 012: annotations ---- */

/* 1 when id is PART(/PART)*, PART one or more of A-Z a-z 0-9 _ -. */
int spec_id_ok(Str *id)
{
    long part = 0;
    for (long i = 0; i <= id->len; i++) {
        int c = i < id->len ? (unsigned char)id->data[i] : '/';
        if (c == '/') {
            if (!part) return 0;
            part = 0;
        } else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                   c == '-') {
            part++;
        } else {
            return 0;
        }
    }
    return 1;
}

/* `@spec(` + the IDs (each once when dedup) + `)`, IDs of every annotation in vs (N_ANNOTATION nodes). */
static Str *spec_text(Vec *anns, int dedup)
{
    SB *sb = sb_new();
    Vec *seen = vec_new();
    sb_cstr(sb, "@spec(");
    for (long a = 0; a < anns->n; a++) {
        Vec *ids = ((Node *)vec_get(anns, a))->b.v;
        for (long i = 0; i < ids->n; i++) {
            Str *s = ((Node *)vec_get(ids, i))->a.s;
            int dup = 0;
            for (long k = 0; dedup && k < seen->n; k++) dup |= str_eq(vec_get(seen, k), s);
            if (dup) continue;
            if (seen->n) sb_cstr(sb, ", ");
            vec_push(seen, s);
            render_str_lit(sb, s);
        }
    }
    sb_byte(sb, ')');
    return sb_finish(sb);
}

/* Spec 027: 1 when `@allow`'s arguments are a structure code (W0701-W0705) and a non-empty reason;
 * E0121 otherwise. */
static int allow_args_ok(Node *a)
{
    Vec *args = a->b.v;
    if (args->n != 2) {
        ck_err("E0121", a, str_from_cstr("`@allow` takes a structure warning code and a reason: "
                                         "`@allow(\"W0703\", \"why it stays\")`."));
        return 0;
    }
    Node *code = vec_get(args, 0), *reason = vec_get(args, 1);
    Str *c = code->a.s;
    if ((c->len != 5 || !mem_eq(c->data, "W070", 4) || c->data[4] < '1' || c->data[4] > '5') && !str_eq_cstr(c, "W0506")) {
        ck_err1("E0121", code, "`$1` cannot be allowed: `@allow` accepts W0701 to W0705 and W0506.", c);
        return 0;
    }
    if (!reason->a.s->len) {
        ck_err("E0121", reason, str_from_cstr("The reason must say why the warning stays; it cannot be empty."));
        return 0;
    }
    return 1;
}

/* Spec 161: 1 when the argument of `@cases` or `@timeout` is one whole number from 1 to max; E0130 otherwise. */
static int setting_args_ok(Node *a, long max)
{
    Node *v = a->b.v->n == 1 ? vec_get(a->b.v, 0) : 0;
    if (v && v->kind == N_INT && v->a.i >= 1 && v->a.i <= max) return 1;
    int cases = max == CASES_MAX;
    ck_err("E0130", v ? v : a, msg(cases ? "`@cases` takes the number of inputs, a whole number from 1 to $1: `@cases(20)`."
                                         : "`@timeout` takes the seconds the test may take, a whole number from 1 to $1: `@timeout(30)`.",
                                   int_to_str(max), 0, 0));
    return 0;
}

/* The annotations in front of each item: E0116 unknown name, E0117 not on a test or prop (`@allow`: not on
 * a fn, test or prop), E0118 a bad or missing ID, E0119 two @spec on one item, W0101 an ID twice (spec 012
 * research R2), E0121 bad `@allow` arguments (spec 027), E0130 those of `@cases` and `@timeout` (spec 161). */
static void check_annotations(Vec *items)
{
    for (long i = 0; i < items->n;) {
        Node *first = vec_get(items, i);
        if (first->kind != N_ANNOTATION) {
            i++;
            continue;
        }
        Vec *specs = vec_new();
        long j = i;
        for (; j < items->n && ((Node *)vec_get(items, j))->kind == N_ANNOTATION; j++) {
            Node *a = vec_get(items, j);
            Str *name = a->a.n->a.s;
            if (str_eq_cstr(name, "allow")) { /* spec 027: checked below, with its target */
                a->c.i = allow_args_ok(a);
                continue;
            }
            if (str_eq_cstr(name, "cases") || str_eq_cstr(name, "timeout")) { /* spec 161: its target is checked below */
                setting_args_ok(a, str_eq_cstr(name, "cases") ? CASES_MAX : TIMEOUT_MAX);
                continue;
            }
            if (!str_eq_cstr(name, "spec")) {
                Diag *d = ck_err1("E0116", a->a.n, "`@$1` is not an annotation: they are `@spec`, `@allow`, `@cases` and `@timeout`.", name);
                static char *const known[] = {"spec", "allow", "cases", "timeout"};
                Str *best = 0;
                long at = 3; /* within two letters */
                int number = a->b.v->n && ((Node *)vec_get(a->b.v, 0))->kind != N_STR; /* @spec and @allow take strings */
                for (int k = number ? 2 : 0; k < 4; k++) {
                    long dist = name_distance(name, str_from_cstr(known[k]));
                    if (dist < at) at = dist, best = str_from_cstr(known[k]);
                }
                if (best) diag_add_fix(d, (int)a->file, a->a.n->start, a->a.n->end, best);
                a->c.i = -1; /* unknown: no placement error on top */
                continue;
            }
            vec_push(specs, a);
            Vec *ids = a->b.v;
            if (!ids->n) ck_err("E0118", a, str_from_cstr("`@spec` needs at least one requirement ID: `@spec(\"FR-001\")`."));
            int repeated = 0;
            for (long k = 0; k < ids->n; k++) {
                Node *id = vec_get(ids, k);
                if (!spec_id_ok(id->a.s))
                    ck_err1("E0118", id,
                            "\"$1\" is not a requirement ID: use letters, digits, `-` and `_`, parts separated by `/` (`FR-003`, `US1/AC2`).",
                            id->a.s);
                else
                    req_check_id(id); /* spec 064: E0125 when vo.spec does not define it */
                for (long m = 0; m < k; m++) repeated |= str_eq(((Node *)vec_get(ids, m))->a.s, id->a.s);
            }
            if (repeated) {
                Vec *one = vec_new();
                vec_push(one, a);
                Diag *d = ck_warn("W0101", a, str_from_cstr("`@spec` names the same ID more than once."));
                diag_add_fix(d, (int)a->file, a->start, a->end, spec_text(one, 1));
            }
        }
        Node *target = j < items->n ? vec_get(items, j) : 0;
        for (long k = i; target && k < j; k++) {
            Node *a = vec_get(items, k);
            if (a->c.i < 0) continue; /* an unknown name (E0116) */
            if (str_eq_cstr(a->a.n->a.s, "allow")) {
                int again = 0; /* spec 056: the same code allowed twice on one item is E0119 */
                for (long m = i; m < k && a->b.v->n; m++) {
                    Node *p = vec_get(items, m);
                    again |= p->c.i >= 0 && str_eq_cstr(p->a.n->a.s, "allow") && p->b.v->n &&
                             str_eq(((Node *)vec_get(p->b.v, 0))->a.s, ((Node *)vec_get(a->b.v, 0))->a.s);
                }
                if (again) {
                    Diag *d = ck_err1("E0119", a, "`@allow(\"$1\", ...)` is given twice for this item: keep one.",
                                      ((Node *)vec_get(a->b.v, 0))->a.s);
                    fix_remove_line(d, a);
                    continue;
                }
                if (target->kind != N_FN && target->kind != N_TEST)
                    ck_err("E0117", a, str_from_cstr("`@allow` goes on a `fn`, `test` or `prop`, on the line right above it."));
                else if (a->c.i)
                    structure_allow(a, target);
            } else if (!str_eq_cstr(a->a.n->a.s, "spec")) { /* spec 161: @cases, @timeout */
                int cases = str_eq_cstr(a->a.n->a.s, "cases"), again = 0;
                for (long m = i; m < k; m++) again |= str_eq(((Node *)vec_get(items, m))->a.n->a.s, a->a.n->a.s);
                if (again)
                    fix_remove_line(ck_err1("E0119", a, "`@$1` is given twice for this test: keep one.", a->a.n->a.s), a);
                else if (target->kind != N_TEST || (cases && !(target->flags & NF_PROP)))
                    ck_err("E0117", a, str_from_cstr(cases ? "`@cases` goes on a `prop`, on the line right above it."
                                                           : "`@timeout` goes on a `test` or `prop`, on the line right above it."));
            } else if (target->kind != N_TEST && target->kind != N_FN) { /* spec 064: also on a fn */
                ck_err("E0117", a, str_from_cstr("`@spec` goes on a `fn`, `test` or `prop`, on the line right above it."));
            }
        }
        if (specs->n > 1) { /* one fix: every @spec of the item merged into the first's place */
            Node *a0 = vec_get(specs, 0), *an = vec_get(specs, specs->n - 1);
            Diag *d = ck_err("E0119", vec_get(specs, 1), str_from_cstr("An item has one `@spec`: list all its IDs there."));
            if (specs->n == j - i) /* only @spec in between: nothing else is replaced */
                diag_add_fix(d, (int)a0->file, a0->start, an->end, spec_text(specs, 0));
        }
        i = j;
    }
}

/* Spec 056: a fix removing the line of an annotation, with its newline. */
void fix_remove_line(Diag *d, Node *a)
{
    FileRec *f = file_get((int)a->file);
    long from = a->start, to = a->end;
    while (from > 0 && f->text[from - 1] != '\n') from--;
    while (to < f->len && f->text[to] != '\n') to++;
    if (to < f->len) to++;
    diag_add_fix(d, (int)a->file, from, to, str_from_cstr(""));
}

void check_items(int file, int mode)
{
    ck_mode = mode;
    FileRec *f = file_get(file);
    ty_name_file = file; /* spec 058 */
    int mig = file_has_old_imports(file), mig_own = mig && !q_collect; /* spec 058: E0215 needs the log */
    long mig_log = q_log ? q_log->n : 0, mig_exprs = q_exprs ? q_exprs->n : 0;
    if (mig_own) q_collect = 1;
    ck_scope = f->scope;
    scope_top_begin();
    bind_imports(file); /* imported items first (dependencies are already checked) */
    doc_examples_add(file); /* spec 066: under `vo test`, the example lines of its doc comments */
    Vec *items = f->ast->a.v;
    for (long i = 0; i < items->n; i++) define_item(vec_get(items, i));
    define_hidden_records(items); /* spec 060 */
    scope_top_end();
    f->scope = ck_scope;
    const_check_all(items); /* spec 031: before effect sets and signatures, which may name them */
    fx_expand_sets(items); /* spec 030: before any clause names them */
    Vec *saved_keys = key_checks_begin(); /* spec 033: map keys once every record's fields are known */
    for (long i = 0; i < items->n; i++) {
        Node *it = vec_get(items, i);
        if (it->kind == N_VARIANT) /* spec 060: its cases' hidden records first, which its cases name */
            for (long j = 0; j < it->b.v->n; j++) {
                Node *m = vec_get(it->b.v, j);
                if (m->kind == N_CASE_DECL && m->c.n) resolve_item(ck_item_set(m->c.n));
            }
        resolve_item(ck_item_set(it));
    }
    ck_item_set(0);
    key_checks_end(saved_keys);
    check_export_types(items);
    check_tests_unique(items);
    check_annotations(items);
    fx_file_begin();
    for (long i = 0; i < items->n; i++) {
        Node *it = ck_item_set(vec_get(items, i));
        if (it->kind == N_FN)
            check_fn(it);
        else if (it->kind == N_TEST)
            check_test(it);
    }
    ck_item_set(0);
    fx_file_end(items);
    req_budgets(file); /* spec 064: vo.spec's budgets, read in the entry file's scope */
    const_report_unused(items); /* spec 031: W0202 */
    imports_report_unused(items); /* spec 058: W0203 */
    if (mig) migrate_imports(file, mig_log);
    if (mig_own) { /* the log was only for the fix */
        q_collect = 0;
        if (q_log) q_log->n = mig_log;
        if (q_exprs) q_exprs->n = mig_exprs;
    }
    if (ck_mode == 1) check_main(file, find_main(items));
    else if (find_main(items)) check_main(file, find_main(items)); /* E0409 under every command; only run and
                                                                       build need a main (E0408) */
}

int has_unknown_arm(Node *match)
{
    Vec *arms = match->b.v;
    for (long i = 0; i < arms->n; i++) {
        Node *a = arms->data[i].n;
        if (a->kind == N_ARM && a->d.i < 0) return 1;
    }
    return 0;
}

/* A replacement fix with the case of the type whose name matches ignoring case (Ok -> ok) or is
 * within edit distance 2. */
void suggest_case(Diag *d, Type *type, Node *name_node)
{
    long n = type->kind == TY_RESULT ? 2 : count_members(type->decl.n->b.v);
    Str *lower = rt_case(name_node->a.s, 0); /* the written name, lower-cased */
    for (long i = 0; i < n; i++) {
        Str *c = case_name(type, i);
        if (str_eq(c, lower) || name_distance(name_node->a.s, c) <= 2) {
            diag_add_fix(d, (int)name_node->file, name_node->start, name_node->end, c);
            return;
        }
    }
}

/* The convention-conforming name when the node's name breaks the convention, else 0. */
Str *naming_rename(Node *name_node, int upper)
{
    if (!name_node) return 0;
    Str *conv = convert_name(name_node->a.s, upper);
    return str_eq(name_node->a.s, conv) ? 0 : conv;
}

/* At a use of a symbol whose declaration breaks the naming convention: E0207 with the rename. */
Node *ck_use_call; /* spec 056: set by check_call while the callee's name is looked at */

void rename_use(Sym *sym, Node *node)
{
    if (sym->change) libchange_use(sym, node, ck_use_call);
    if (!sym->rename) return;
    if (sym->flags & SYF_QUALIFY) { /* spec 058: E0201 again at each later use, with the same fix */
        long dot = str_dot(sym->rename);
        Sym *ms = module_find(str_new(sym->rename->data, dot));
        Diag *d = ck_err("E0201", node, msg("`$1` is in `$2`: write `$3`.", sym->name,
                                            ms ? module_label(ms->slot) : str_new(sym->rename->data, dot), sym->rename));
        diag_add_fix(d, (int)node->file, node->start, node->end, sym->rename);
        return;
    }
    if (sym->flags & SYF_SHADOW) { /* spec 056; spec 058: a module name */
        Sym *ms = module_find(sym->name);
        Diag *d = ms ? ck_err("E0203", node, msg("`$1` is the module `$2` in this file: rename the local to `$3` here too.",
                                                 sym->name, module_label(ms->slot), sym->rename))
                     : ck_err("E0203", node, msg("`$1` is a builtin: rename the local to `$2` here too.", sym->name, sym->rename, 0));
        diag_add_fix(d, (int)node->file, node->start, node->end, sym->rename);
        return;
    }
    Diag *d = ck_err("E0207", node,
                     msg("`$1` breaks the naming convention: rename it to `$2` here too.", sym->name, sym->rename, 0));
    diag_add_fix(d, (int)node->file, node->start, node->end, sym->rename);
}
