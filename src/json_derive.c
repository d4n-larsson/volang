/* Derived JSON conversion, spec 029 (research R2, contracts/json.md): `__to_json(v)` and
 * `__from_json(j, mode)` walk the concrete type of the value (as src/task.c's transfer form does) and
 * build or read std.json's `Json` values. Decoding is strict and collects every problem with its path;
 * record fields' annotations (src/check_annot.c) give limits and defaults.
 * mode bit 1: texts are accepted for scalars (and lists of scalars) in the top-level record's fields
 * (settings from the environment, std.cli's flags).
 * mode bit 2: problems come back one per line as `L|S \t {"field":path,"reason":...,"code":...}` (L: a
 * limit, S: the shape; `"params":{...}` too when the code has any), a JSON object without a line break,
 * for std.web's problem bodies; otherwise as `path: reason` joined by `; `.
 * mode bit 4: std.web's request form (research R7): j is {"path": {name: text}, "query": {name: [text]},
 * "headers": {lower-case name: text}, "body": any (when there is one)} and the record's fields take a
 * path variable of their name, the body (`body`), a header (`@header`) or the query parameter of their
 * name; unknown query parameters and headers are ignored. Spec 051: with "form" in j, the fields of an
 * HTML form came with the query's (std.web's bind), and a `bool` field is false when absent, true for
 * `on`.
 * mode bit 8: a database row (std.json's from_row): in the top-level record's fields a `bool` takes the
 * integers 0 and 1. In every mode (spec 076) a std.option `Option[T]` is JSON's nullable value: null is
 * `none`, any other value `some` of it, and to_json writes them so.
 * A BLOB column comes as an array of one text, its base64 (std.sqlite's row_as): a `bytes` field takes it, a
 * `str` field does not. mode bit 16 (row_as): a `bytes` field takes only that, not a text (bug sweep 2,
 * finding 36: a BLOB filled a `str` field with base64, and base64 TEXT a `bytes` field).
 * mode bit 64 (row_as): j is the Row itself; err("") when it takes the other modes (row_record).
 * mode bit 32 (std.json's from_json_lenient, spec 084): a key the record does not declare is skipped, at
 * every depth.
 * Spec 084: a record field's JSON key is its `@json` text, else its name, both ways; the top-level record
 * of modes 1 and 8 (settings, a row) and std.web's request record (web_record) use the fields' names. */
#include "vo.h"

enum { J_NULL, J_BOOL, J_INT, J_NUM, J_TEXT, J_ARRAY, J_OBJECT }; /* std.json's Json cases, in order */

#define JD_DEPTH 512

static long jv(long tag, long pay)
{
    return (long)make_result(tag, pay);
}

/* The name of member i of a record or variant type. */
static Str *member_name(Type *t, long i)
{
    return member_at(t->decl.n->b.v, i)->a.n->a.s;
}

static Node *annot(Node *field, char *name);

/* Spec 084: the JSON key of a record type's field: its `@json` text, else its name. */
static Str *field_key(Node *field)
{
    Node *a = annot(field, "json");
    return a ? ((Node *)vec_get(a->b.v, 0))->a.s : field->a.n->a.s;
}

/* Whether t is the standard library's variant or record (kind) `name` of the module file `file`. */
static int is_std_type(Type *t, int kind, char *name, char *file)
{
    if (t->kind != kind || !str_eq_cstr(t->decl.n->a.n->a.s, name)) return 0;
    FileRec *f = file_get((int)t->decl.n->file);
    long n = 0;
    while (file[n]) n++;
    return f->std && f->path->len >= n && mem_eq(f->path->data + f->path->len - n, file, n);
}

/* Spec 076: whether t is std.option's Option: JSON's nullable value (none is null, some(v) is v's form). */
int is_option(Type *t)
{
    return is_std_type(t, TY_VARIANT, "Option", "option.vo");
}

/* Whether t is std.json's own Json type: converted as itself. */
static int is_json_type(Type *t)
{
    return is_std_type(t, TY_VARIANT, "Json", "json.vo");
}

/* Spec 155: whether t is std.decimal's Decimal. */
static int is_decimal(Type *t)
{
    return is_std_type(t, TY_RECORD, "Decimal", "decimal.vo");
}

/* ---- to JSON ---- */

static long to_j(long v, Type *t, Node *call)
{
    check_stack(call); /* a value nested very deeply (or a cycle) is R0005, as for == */
    t = rt_concrete(t);
    if (is_json_type(t)) return v; /* a Json value is its own JSON form */
    if (is_option(t)) /* spec 076: none is null, some(v) is v (case 0 is some) */
        return (uint32_t)((Variant *)v)->tag ? jv(J_NULL, 0) : to_j(((Variant *)v)->pay.i, pg_member(t, 0), call);
    GC_ROOT(&v);
    long r = 0;
    switch (t->kind) {
    case TY_INT: r = jv(J_INT, v); break;
    case TY_FLOAT: {
        double d = bits_to_double(v);
        r = d != d || d - d != 0 ? jv(J_NULL, 0) : jv(J_NUM, v); /* NaN, infinities: null */
        break;
    }
    case TY_BOOL: r = jv(J_BOOL, v); break;
    case TY_STR: r = jv(J_TEXT, v); break;
    case TY_BYTES: r = jv(J_TEXT, (long)bytes_to_base64((Str *)v)); break;
    case TY_LIST: {
        List *l = (List *)v;
        List *out = list_new(l->len ? l->len : 1);
        GC_ROOT(&out);
        for (long i = 0; i < ((List *)v)->len; i++) {
            long e = to_j(((List *)v)->data[i].i, t->a.t, call);
            list_push(out, e);
        }
        r = jv(J_ARRAY, (long)out);
        GC_UNROOT(1);
        break;
    }
    case TY_MAP: {
        Map *out = map_new();
        GC_ROOT(&out);
        for (long i = 0; i < ((Map *)v)->used; i++) {
            MapEntry *me = &((Map *)v)->entries[i];
            if (!me->live) continue;
            long key = me->key.i;
            GC_ROOT(&key);
            long e = to_j(me->val.i, t->b.t, call);
            map_set(out, key, e, t_str);
            GC_UNROOT(1);
        }
        r = jv(J_OBJECT, (long)out);
        GC_UNROOT(1);
        break;
    }
    case TY_RECORD: {
        Map *out = map_new();
        GC_ROOT(&out);
        long at = 0;
        Node *m;
        for (long i = 0; (m = next_member(t->decl.n->b.v, &at)); i++) {
            long e = to_j(((Record *)v)->fields[i].i, field_type_in(t, m->b.n->type), call);
            map_set(out, (long)field_key(m), e, t_str);
        }
        r = jv(J_OBJECT, (long)out);
        GC_UNROOT(1);
        break;
    }
    case TY_VARIANT: {
        long tag = (long)(uint32_t)((Variant *)v)->tag;
        Type *pt = pg_member(t, tag);
        if (!pt) {
            r = jv(J_TEXT, (long)member_name(t, tag));
            break;
        }
        Map *out = map_new();
        GC_ROOT(&out);
        long e = to_j(((Variant *)v)->pay.i, pt, call);
        map_set(out, (long)member_name(t, tag), e, t_str);
        r = jv(J_OBJECT, (long)out);
        GC_UNROOT(1);
        break;
    }
    default: rt_raise_c("R0007", "This value has no JSON form.", call); /* (E0328 prevents it) */
    }
    GC_UNROOT(1);
    return r;
}

long json_to(long v, Node *call)
{
    return to_j(v, ((Node *)vec_get(call->b.v, 0))->type, call);
}

/* ---- JSON text (std.web's answers): write_json(to_json(v)) without the Json values in between ---- */

void json_quote(SB *sb, Str *s)
{
    static const char hx[] = "0123456789abcdef";
    sb_byte(sb, '"');
    GC_ROOT(&s);
    for (long i = 0; i < s->len; i++) { /* the escapes of std.json's quote */
        long from = i; /* a run without escapes goes in as it is */
        while (i < s->len && (unsigned char)s->data[i] >= 0x20 && s->data[i] != '"' && s->data[i] != '\\') i++;
        if (i > from) sb_bytes(sb, s->data + from, i - from);
        if (i >= s->len) break;
        unsigned char c = (unsigned char)s->data[i];
        if (c == '"') sb_cstr(sb, "\\\"");
        else if (c == '\\') sb_cstr(sb, "\\\\");
        else if (c == '\n') sb_cstr(sb, "\\n");
        else if (c == '\t') sb_cstr(sb, "\\t");
        else if (c == 13) sb_cstr(sb, "\\r");
        else if (c == 8) sb_cstr(sb, "\\b");
        else if (c == 12) sb_cstr(sb, "\\f");
        else {
            sb_cstr(sb, "\\u00");
            sb_byte(sb, hx[c >> 4]);
            sb_byte(sb, hx[c & 15]);
        }
    }
    GC_UNROOT(1);
    sb_byte(sb, '"');
}

static void jt_float(SB *sb, long bits)
{
    double d = bits_to_double(bits);
    if (d != d || d - d != 0) sb_cstr(sb, "null"); /* (as to_json: NaN and infinities are null) */
    else sb_str(sb, std_float_text(bits));
}

static void jt_json(SB *sb, long j, Node *call);

static void jt_value(SB *sb, long v, Type *t, Node *call)
{
    check_stack(call);
    t = rt_concrete(t);
    if (is_json_type(t)) {
        jt_json(sb, v, call);
        return;
    }
    if (is_option(t)) { /* spec 076: as to_j */
        if ((uint32_t)((Variant *)v)->tag) sb_cstr(sb, "null");
        else jt_value(sb, ((Variant *)v)->pay.i, pg_member(t, 0), call);
        return;
    }
    GC_ROOT(&v);
    switch (t->kind) {
    case TY_INT: int_to_dec(sb, v); break;
    case TY_FLOAT: jt_float(sb, v); break;
    case TY_BOOL: sb_cstr(sb, v ? "true" : "false"); break;
    case TY_STR: json_quote(sb, (Str *)v); break;
    case TY_BYTES: json_quote(sb, bytes_to_base64((Str *)v)); break;
    case TY_LIST:
        sb_byte(sb, '[');
        for (long i = 0; i < ((List *)v)->len; i++) {
            if (i) sb_byte(sb, ',');
            jt_value(sb, ((List *)v)->data[i].i, t->a.t, call);
        }
        sb_byte(sb, ']');
        break;
    case TY_MAP: {
        sb_byte(sb, '{');
        int first = 1;
        for (long i = 0; i < ((Map *)v)->used; i++) {
            MapEntry *me = &((Map *)v)->entries[i];
            if (!me->live) continue;
            if (!first) sb_byte(sb, ',');
            first = 0;
            json_quote(sb, me->key.s);
            sb_byte(sb, ':');
            jt_value(sb, ((Map *)v)->entries[i].val.i, t->b.t, call);
        }
        sb_byte(sb, '}');
        break;
    }
    case TY_RECORD: {
        sb_byte(sb, '{');
        long at = 0;
        Node *m;
        for (long i = 0; (m = next_member(t->decl.n->b.v, &at)); i++) {
            if (i) sb_byte(sb, ',');
            json_quote(sb, field_key(m));
            sb_byte(sb, ':');
            jt_value(sb, ((Record *)v)->fields[i].i, field_type_in(t, m->b.n->type), call);
        }
        sb_byte(sb, '}');
        break;
    }
    case TY_VARIANT: {
        long tag = (long)(uint32_t)((Variant *)v)->tag;
        Type *pt = pg_member(t, tag);
        if (!pt) {
            json_quote(sb, member_name(t, tag));
            break;
        }
        sb_byte(sb, '{');
        json_quote(sb, member_name(t, tag));
        sb_byte(sb, ':');
        jt_value(sb, ((Variant *)v)->pay.i, pt, call);
        sb_byte(sb, '}');
        break;
    }
    default: rt_raise_c("R0007", "This value has no JSON form.", call); /* (E0328 prevents it) */
    }
    GC_UNROOT(1);
}

/* A Json value as write_json writes it (NaN and infinities: null, as to_json makes them). */
static void jt_json(SB *sb, long j, Node *call)
{
    check_stack(call);
    Variant *jj = (Variant *)j;
    long tag = (long)(uint32_t)jj->tag;
    GC_ROOT(&j);
    switch (tag) {
    case J_NULL: sb_cstr(sb, "null"); break;
    case J_BOOL: sb_cstr(sb, jj->pay.i ? "true" : "false"); break;
    case J_INT: int_to_dec(sb, jj->pay.i); break;
    case J_NUM: jt_float(sb, jj->pay.i); break;
    case J_TEXT: json_quote(sb, jj->pay.s); break;
    case J_ARRAY:
        sb_byte(sb, '[');
        for (long i = 0; i < ((List *)((Variant *)j)->pay.p)->len; i++) {
            if (i) sb_byte(sb, ',');
            jt_json(sb, ((List *)((Variant *)j)->pay.p)->data[i].i, call);
        }
        sb_byte(sb, ']');
        break;
    default: { /* J_OBJECT */
        sb_byte(sb, '{');
        int first = 1;
        for (long i = 0; i < ((Map *)((Variant *)j)->pay.p)->used; i++) {
            MapEntry *me = &((Map *)((Variant *)j)->pay.p)->entries[i];
            if (!me->live) continue;
            if (!first) sb_byte(sb, ',');
            first = 0;
            json_quote(sb, me->key.s);
            sb_byte(sb, ':');
            jt_json(sb, ((Map *)((Variant *)j)->pay.p)->entries[i].val.i, call);
        }
        sb_byte(sb, '}');
    }
    }
    GC_UNROOT(1);
}

/* `__json_text(v)`: the compact JSON text of v by its type. */
Str *json_text(long v, Node *call)
{
    SB *sb = sb_new();
    GC_ROOT(&sb);
    jt_value(sb, v, ((Node *)vec_get(call->b.v, 0))->type, call);
    Str *s = sb_finish(sb);
    GC_UNROOT(1);
    return s;
}

/* ---- from JSON ---- */

static List *jd_probs;      /* the problems found (Str), in document order (a collector root) */
static long jd_mode;
static char jd_path[4096];  /* the path of the value being read */
static long jd_plen;
static Node *jd_call;

static void jp_push(char *s, long n, int field)
{
    if (jd_plen + n + 4 >= (long)sizeof jd_path) return; /* (absurdly deep: the path stays cut) */
    if (field && jd_plen) jd_path[jd_plen++] = '.';
    mem_copy(jd_path + jd_plen, s, n);
    jd_plen += n;
}

/* A JSON object key as a path part: as it is when it is a plain name, otherwise quoted in brackets. */
static void path_key(Str *k)
{
    int plain = k->len > 0;
    for (long i = 0; i < k->len; i++) {
        char c = k->data[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            plain = 0;
    }
    if (plain) {
        jp_push(k->data, k->len, 1);
        return;
    }
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_byte(sb, '[');
    json_str_into(sb, k);
    sb_byte(sb, ']');
    jp_push(sb->ptr, sb->len, 0);
    GC_UNROOT(1);
}

static void path_index(long i)
{
    char buf[24];
    long n = 0;
    buf[n++] = '[';
    Str *d = int_to_str(i);
    mem_copy(buf + n, d->data, d->len);
    n += d->len;
    buf[n++] = ']';
    jp_push(buf, n, 0);
}

/* One problem at the path being read. reason says it for a person; code names it for a program and,
 * with mode bit 2, goes along with its parameters: names lists them for a1, a2 and a3 (`#min,unit,#got`:
 * a # before the name of one that is a number, written without quotes). */
static void prob_as(int limit, char *code, Str *reason, char *names, Str *a1, Str *a2, Str *a3)
{
    Str *args[3] = {a1, a2, a3};
    GC_ROOT(&reason);
    GC_ROOT(&args[0]);
    GC_ROOT(&args[1]);
    GC_ROOT(&args[2]);
    SB *sb = sb_new();
    GC_ROOT(&sb);
    char *p = jd_plen ? jd_path : "(root)";
    long n = jd_plen ? jd_plen : 6;
    if (jd_mode & 2) {
        sb_byte(sb, limit ? 'L' : 'S');
        sb_cstr(sb, "\t{\"field\":\"");
        json_escape_into(sb, p, n);
        sb_cstr(sb, "\",\"reason\":");
        json_quote(sb, reason);
        sb_cstr(sb, ",\"code\":\"");
        sb_cstr(sb, code);
        sb_byte(sb, '"');
        for (int k = 0; names && *names && k < 3; k++) {
            int raw = *names == '#';
            long len = 0;
            names += raw;
            while (names[len] && names[len] != ',') len++;
            sb_cstr(sb, k ? ",\"" : ",\"params\":{\"");
            sb_bytes(sb, names, len);
            sb_cstr(sb, "\":");
            if (raw) sb_str(sb, args[k]);
            else json_quote(sb, args[k]);
            names += len + (names[len] == ',');
            if (!*names) sb_byte(sb, '}');
        }
        sb_byte(sb, '}');
    } else {
        sb_bytes(sb, p, n);
        sb_cstr(sb, ": ");
        sb_str(sb, reason);
    }
    Str *s = sb_finish(sb);
    list_push(jd_probs, (long)s);
    GC_UNROOT(5);
}

/* A problem whose reason is tmpl with $1, $2 and $3 from its parameters (see prob_as). */
static void prob(int limit, char *code, char *tmpl, char *names, Str *a1, Str *a2, Str *a3)
{
    GC_ROOT(&a1);
    GC_ROOT(&a2);
    GC_ROOT(&a3);
    Str *reason = msg(tmpl, a1, a2, a3);
    prob_as(limit, code, reason, names, a1, a2, a3);
    GC_UNROOT(3);
}

static char *const json_kinds[] = {"null", "boolean", "number", "number", "string", "array", "object"};

static char *want_name(Type *t)
{
    switch (t->kind) {
    case TY_INT: return "integer";
    case TY_FLOAT: return "number";
    case TY_BOOL: return "boolean";
    case TY_STR:
    case TY_BYTES: return "string";
    case TY_LIST: return "array";
    case TY_VARIANT: return "string or object";
    default: return "object";
    }
}

static void wrong(Type *t, long tag)
{
    Str *want = str_from_cstr(want_name(t));
    GC_ROOT(&want);
    Str *got = str_from_cstr(json_kinds[tag]);
    GC_ROOT(&got);
    prob(0, "wrong_type", "expected $1, got $2", "expected,got", want, got, 0);
    GC_UNROOT(2);
}

/* The problem of a name that is no case of variant t. */
static void unknown_case(Type *t, Str *name)
{
    GC_ROOT(&name);
    SB *sb = sb_new();
    GC_ROOT(&sb);
    for (long i = 0; i < pg_nmembers(t); i++) {
        if (i) sb_cstr(sb, ", ");
        sb_str(sb, member_name(t, i));
    }
    Str *cases = sb_finish(sb);
    prob(0, "unknown_case", "unknown case \"$1\" (expected one of: $2)", "case,expected", name, cases, 0);
    GC_UNROOT(2);
}

/* The value of a field annotation's literal (checked by E0329) for field type ft. */
static long annot_value(Node *e, Type *ft)
{
    int neg = e->kind == N_UNARY;
    if (neg) e = e->a.n;
    switch (e->kind) {
    case N_INT: return neg ? -e->a.i : e->a.i;
    case N_FLOAT: return neg ? double_to_bits(-bits_to_double(e->a.i)) : e->a.i;
    case N_BOOL: return e->a.i;
    case N_STR: return (long)e->a.s;
    case N_LIST: return (long)list_new(1);
    case N_VCASE: return (long)make_result(member_index(ft->decl.n->b.v, e->b.n->a.s), 0);
    default: return 0;
    }
}

static Node *annot(Node *field, char *name)
{
    for (long i = 0; field->c.v && i < field->c.v->n; i++) {
        Node *a = vec_get(field->c.v, i);
        if (a->a.n && str_eq_cstr(a->a.n->a.s, name)) return a;
    }
    return 0;
}

static double annot_num(Node *a, long k, Type *ft)
{
    long v = annot_value(vec_get(a->b.v, k), ft);
    return ft->kind == TY_FLOAT ? bits_to_double(v) : (double)v;
}

/* A number of a limit as the reason shows it. */
static Str *num_text(double d, Type *ft)
{
    return ft->kind == TY_FLOAT ? float_to_str(double_to_bits(d)) : int_to_str((long)d);
}

/* The limits of field on its decoded value v; problems as limit problems. */
static void check_limits(Node *field, Type *ft, long v)
{
    if (is_option(ft)) { /* spec 164: the limits are the value's, when there is one */
        if ((uint32_t)((Variant *)v)->tag) return;
        v = ((Variant *)v)->pay.i;
        ft = rt_concrete(pg_member(ft, 0));
    }
    Node *a = annot(field, "size");
    if (a) {
        long n = ft->kind == TY_STR ? utf8_chars((Str *)v) : ft->kind == TY_LIST ? ((List *)v)->len : ((Map *)v)->count;
        long lo = annot_value(vec_get(a->b.v, 0), ft), hi = annot_value(vec_get(a->b.v, 1), ft);
        char *unit = ft->kind == TY_STR ? "character" : "item";
        if (n < lo || n > hi) { /* each part allocates: rooted while the next is built */
            Str *lim = 0, *us = 0, *got = 0;
            GC_ROOT(&lim);
            GC_ROOT(&us);
            GC_ROOT(&got);
            lim = int_to_str(n < lo ? lo : hi);
            us = str_from_cstr(unit);
            got = int_to_str(n);
            if (n < lo) prob(1, "too_short", lo == 1 ? "at least $1 $2, got $3" : "at least $1 $2s, got $3", "#min,unit,#got", lim, us, got);
            else prob(1, "too_long", hi == 1 ? "at most $1 $2, got $3" : "at most $1 $2s, got $3", "#max,unit,#got", lim, us, got);
            GC_UNROOT(3);
        }
    }
    a = annot(field, "range");
    if (a) {
        double d = ft->kind == TY_FLOAT ? bits_to_double(v) : (double)v;
        double lo = annot_num(a, 0, ft), hi = annot_num(a, 1, ft);
        if (d < lo) prob(1, "too_small", "at least $1", "#min", num_text(lo, ft), 0, 0);
        if (d > hi) prob(1, "too_large", "at most $1", "#max", num_text(hi, ft), 0, 0);
    }
    a = annot(field, "pattern");
    if (a) {
        Str *p = ((Node *)vec_get(a->b.v, 0))->a.s;
        Str *whole = msg("^(?:$1)$", p, 0, 0);
        List *m = re_prim(1, whole, (Str *)v, jd_call);
        if (!m->len) prob(1, "pattern", "does not match $1", "pattern", p, 0, 0);
    }
}

static long from_j(long j, Type *t, long depth, int text_ok, int *ok);

/* 1 when the Json value is a row's BLOB: an array of one text. */
static int row_blob(Variant *jj)
{
    if ((long)(uint32_t)jj->tag != J_ARRAY) return 0;
    List *l = jj->pay.p;
    return l->len == 1 && (long)(uint32_t)((Variant *)l->data[0].i)->tag == J_TEXT;
}

/* A JSON text for a scalar field (mode bit 1): converted, or a problem. */
static long from_text(Str *s, Type *t, int *ok)
{
    switch (t->kind) {
    case TY_STR: return (long)s;
    case TY_INT: {
        long v;
        if (!dec_to_int(s->data, s->len, &v)) return v;
        prob(0, "not_integer", "expected integer, got \"$1\"", "value", s, 0, 0);
        break;
    }
    case TY_FLOAT: {
        Variant *r = rt_parse_float(s);
        if (!r->tag) return r->pay.i;
        prob(0, "not_number", "expected number, got \"$1\"", "value", s, 0, 0);
        break;
    }
    case TY_BOOL:
        if (str_eq_cstr(s, "true")) return 1;
        if (str_eq_cstr(s, "false")) return 0;
        prob(0, "not_boolean", "expected true or false, got \"$1\"", "value", s, 0, 0);
        break;
    case TY_BYTES: { /* base64, as in JSON (bug sweep 2, finding 52: refused, and no problem named) */
        Variant *b = bytes_from_base64(s);
        if (!b->tag) return b->pay.i;
        prob(0, "not_base64", "not base64", 0, 0, 0, 0);
        break;
    }
    default: { /* a record or a map: a query, path, header or variable is one text (finding 52) */
        Str *want = str_from_cstr(want_name(t));
        GC_ROOT(&want);
        prob(0, "wrong_type", "expected $1, which a text cannot give", "expected", want, 0, 0);
        GC_UNROOT(1);
        break;
    }
    }
    *ok = 0;
    return 0;
}

static long from_record(Map *obj, Type *t, long depth, int *ok)
{
    long n = pg_nmembers(t);
    Record *rec = alloc_obj(OBJ_RECORD, n * 8);
    GC_ROOT(&rec);
    GC_ROOT(&obj);
    char *seen = alloc(n + 1);
    GC_ROOT(&seen);
    long base = jd_plen;
    int by_name = depth == 0 && (jd_mode & (1 | 8)); /* settings, a row: the fields' own names (spec 084) */
    long next = 0, next_at = 0;
    for (long i = 0; i < obj->used; i++) { /* the keys, in document order */
        MapEntry *me = &obj->entries[i];
        if (!me->live) continue;
        Str *key = me->key.s;
        Node *field = 0;
        long f = -1;
        for (long k = 0; f < 0 && k < n; k++) { /* from the field after the last one: keys mostly come in order */
            if (!(field = next_member(t->decl.n->b.v, &next_at))) next_at = next = 0, field = next_member(t->decl.n->b.v, &next_at);
            if (str_eq(by_name ? field->a.n->a.s : field_key(field), key)) f = next;
            next++;
        }
        if (f < 0 && (jd_mode & 32)) continue; /* from_json_lenient: skipped, its value not read */
        if (f >= 0 && (jd_mode & 32) && (uint32_t)((Variant *)obj->entries[i].val.i)->tag == J_NULL &&
            annot(field, "default"))
            continue; /* spec 094: in a lenient read, null for a field with @default is absent: the default */
        path_key(key);
        if (f < 0) {
            prob(0, "unknown_field", "unknown field", 0, 0, 0, 0);
            *ok = 0;
        } else {
            Type *ft = rt_concrete(field_type_in(t, field->b.n->type));
            int text_ok = (jd_mode & 1) && depth == 0;
            if ((jd_mode & 8) && depth == 0) text_ok |= 2; /* a row's column */
            int fok = 1;
            long v = from_j(obj->entries[i].val.i, ft, depth + 1, text_ok, &fok);
            if (fok) {
                rec->fields[f].i = v;
                seen[f] = 1;
                long before = jd_probs->len;
                check_limits(field, ft, v);
                if (jd_probs->len != before) *ok = 0;
            } else {
                *ok = 0;
                seen[f] = 1;
            }
        }
        jd_plen = base;
    }
    long at = 0;
    Node *field;
    for (long f = 0; (field = next_member(t->decl.n->b.v, &at)); f++) { /* the fields not given: their default, none, or missing */
        if (seen[f]) continue;
        Node *d = annot(field, "default");
        if (d) {
            rec->fields[f].i = annot_value(vec_get(d->b.v, 0), rt_concrete(field_type_in(t, field->b.n->type)));
            continue;
        }
        if (is_option(rt_concrete(field_type_in(t, field->b.n->type)))) { /* spec 084: an absent Option is none, as null is */
            rec->fields[f].i = (long)make_result(1, 0);
            continue;
        }
        Str *key = by_name ? field->a.n->a.s : field_key(field);
        jp_push(key->data, key->len, 1);
        prob(0, "missing", "missing", 0, 0, 0, 0);
        jd_plen = base;
        *ok = 0;
    }
    GC_UNROOT(3);
    return (long)rec;
}

static long from_variant(long j, Type *t, long depth, int *ok)
{
    Variant *jj = (Variant *)j;
    long tag = (long)(uint32_t)jj->tag;
    Str *name = 0;
    long pay = 0;
    if (tag == J_TEXT) {
        name = jj->pay.s;
    } else if (tag == J_OBJECT && ((Map *)jj->pay.p)->count == 1) {
        Map *m = jj->pay.p;
        for (long i = 0; i < m->used; i++)
            if (m->entries[i].live) name = m->entries[i].key.s, pay = m->entries[i].val.i;
    } else {
        wrong(t, tag);
        *ok = 0;
        return 0;
    }
    long c = member_index(t->decl.n->b.v, name);
    if (c < 0) {
        unknown_case(t, name);
        *ok = 0;
        return 0;
    }
    Type *pt = pg_member(t, c);
    if (!pt != (tag == J_TEXT)) { /* a case with a value written as text, or one without as an object */
        if (pt) prob(0, "case_needs_value", "case \"$1\" needs a value: {\"$1\": ...}", "case", name, 0, 0);
        else prob(0, "case_has_no_value", "case \"$1\" has no value: write \"$1\"", "case", name, 0, 0);
        *ok = 0;
        return 0;
    }
    if (!pt) return (long)make_result(c, 0);
    long base = jd_plen;
    path_key(name);
    long v = from_j(pay, pt, depth + 1, 0, ok);
    jd_plen = base;
    return *ok ? (long)make_result(c, v) : 0;
}

static long from_j(long j, Type *t, long depth, int text_ok, int *ok)
{
    t = rt_concrete(t);
    if (depth > JD_DEPTH) {
        prob(0, "too_deep", "nested too deeply", 0, 0, 0, 0);
        *ok = 0;
        return 0;
    }
    POLL(1);
    if ((text_ok & 2) && (jd_mode & 16) && (is_json_type(t) || t->kind == TY_LIST) && row_blob((Variant *)j)) {
        prob(0, "wrong_type", is_json_type(t) ? "expected JSON, got a BLOB" : "expected array, got a BLOB", 0, 0, 0, 0);
        *ok = 0;
        return 0;
    }
    if (is_json_type(t)) return j; /* any JSON is a Json */
    GC_ROOT(&j);
    Variant *jj = (Variant *)j;
    long tag = (long)(uint32_t)jj->tag;
    long r = 0;
    if (is_option(t)) { /* spec 076: null is none, any other value some of it (a nullable column too) */
        if (tag != J_NULL) {
            r = from_j(j, pg_member(t, 0), depth + 1, text_ok, ok);
            r = *ok ? (long)make_result(0, r) : 0;
        } else {
            r = (long)make_result(1, 0);
        }
        GC_UNROOT(1);
        return r;
    }
    if ((text_ok & 1) && tag == J_TEXT && t->kind != TY_STR && t->kind != TY_LIST && t->kind != TY_VARIANT) {
        r = from_text(jj->pay.s, t, ok);
        GC_UNROOT(1);
        return r;
    }
    switch (t->kind) {
    case TY_INT:
        if (tag == J_INT) {
            r = jj->pay.i;
        } else if (tag == J_NUM) {
            double d = bits_to_double(jj->pay.i);
            int fits = d >= -9223372036854775808.0 && d < 9223372036854775808.0; /* (2^63; before the cast) */
            if (fits && d == (double)(long)d) r = (long)d;
            else if (!fits) prob(0, "out_of_range", "out of range for int", 0, 0, 0, 0), *ok = 0;
            else prob(0, "not_integer", "not an integer", 0, 0, 0, 0), *ok = 0;
        } else {
            wrong(t, tag), *ok = 0;
        }
        break;
    case TY_FLOAT:
        if (tag == J_NUM) r = jj->pay.i;
        else if (tag == J_INT) r = double_to_bits((double)jj->pay.i);
        else wrong(t, tag), *ok = 0;
        break;
    case TY_BOOL:
        if (tag == J_BOOL || ((text_ok & 2) && tag == J_INT && (jj->pay.i == 0 || jj->pay.i == 1))) r = jj->pay.i;
        else wrong(t, tag), *ok = 0;
        break;
    case TY_STR:
        if (tag == J_TEXT) r = jj->pay.i;
        else if ((text_ok & 2) && row_blob(jj)) prob(0, "wrong_type", "expected TEXT, got a BLOB", 0, 0, 0, 0), *ok = 0;
        else wrong(t, tag), *ok = 0;
        break;
    case TY_BYTES:
        if ((text_ok & 2) && row_blob(jj)) {
            jj = (Variant *)((List *)jj->pay.p)->data[0].i; /* the BLOB's base64 */
            tag = J_TEXT;
        } else if ((text_ok & 2) && (jd_mode & 16) && tag == J_TEXT) {
            prob(0, "wrong_type", "expected a BLOB, got TEXT", 0, 0, 0, 0), *ok = 0;
            break;
        }
        if (tag != J_TEXT) {
            wrong(t, tag), *ok = 0;
        } else {
            Variant *b = bytes_from_base64(jj->pay.s);
            if (b->tag) prob(0, "not_base64", "not base64", 0, 0, 0, 0), *ok = 0;
            else r = b->pay.i;
        }
        break;
    case TY_LIST: {
        if (tag != J_ARRAY) {
            wrong(t, tag), *ok = 0;
            break;
        }
        List *in = jj->pay.p;
        List *out = list_new(in->len ? in->len : 1);
        GC_ROOT(&out);
        long base = jd_plen;
        for (long i = 0; i < ((List *)((Variant *)j)->pay.p)->len; i++) {
            path_index(i);
            long v = from_j(((List *)((Variant *)j)->pay.p)->data[i].i, t->a.t, depth + 1, text_ok, ok);
            list_push(out, v);
            jd_plen = base;
        }
        r = (long)out;
        GC_UNROOT(1);
        break;
    }
    case TY_MAP: {
        if (tag != J_OBJECT) {
            wrong(t, tag), *ok = 0;
            break;
        }
        Map *out = map_new();
        GC_ROOT(&out);
        long base = jd_plen;
        Map *in = jj->pay.p;
        for (long i = 0; i < in->used; i++) {
            MapEntry *me = &((Map *)((Variant *)j)->pay.p)->entries[i];
            if (!me->live) continue;
            long key = me->key.i;
            GC_ROOT(&key);
            path_key((Str *)key);
            long v = from_j(me->val.i, t->b.t, depth + 1, 0, ok);
            map_set(out, key, v, t_str);
            GC_UNROOT(1);
            jd_plen = base;
        }
        r = (long)out;
        GC_UNROOT(1);
        break;
    }
    case TY_RECORD:
        if (tag != J_OBJECT) wrong(t, tag), *ok = 0;
        else r = from_record(jj->pay.p, t, depth, ok);
        break;
    case TY_VARIANT: r = from_variant(j, t, depth, ok); break;
    default: rt_raise_c("R0007", "This type has no JSON form.", jd_call); /* (E0328 prevents it) */
    }
    GC_UNROOT(1);
    return r;
}

/* A value of type t from one text of a request (a path variable, a query value, a header). */
static long text_value(Str *s, Type *t, int *ok)
{
    if (t->kind == TY_VARIANT) {
        long c = member_index(t->decl.n->b.v, s);
        if (c >= 0 && !pg_member(t, c)) return (long)make_result(c, 0);
        if (c >= 0) /* a case with a value, which a text cannot give: "unknown case" named it among the known */
            prob(0, "case_needs_value", "case \"$1\" needs a value, which a text cannot give", "case", s, 0, 0);
        else
            unknown_case(t, s);
        *ok = 0;
        return 0;
    }
    return from_text(s, t, ok);
}

/* The entry of a Json object (a Map) under key, or 0. */
static long obj_get(long obj, char *key)
{
    if (!obj) return 0;
    Map *m = ((Variant *)obj)->pay.p;
    Str *k = str_from_cstr(key);
    long e = map_find(m, (long)k, t_str);
    return e < 0 ? 0 : m->entries[e].val.i;
}

static long obj_get_str(long obj, Str *key)
{
    if (!obj) return 0;
    Map *m = ((Variant *)obj)->pay.p;
    long e = map_find(m, (long)key, t_str);
    return e < 0 ? 0 : m->entries[e].val.i;
}

static long web_record(long j, Type *t, int *ok)
{
    GC_ROOT(&j);
    long n = pg_nmembers(t);
    Record *rec = alloc_obj(OBJ_RECORD, n * 8);
    GC_ROOT(&rec);
    long path = obj_get(j, "path"), query = obj_get(j, "query"), headers = obj_get(j, "headers"), body = obj_get(j, "body");
    int form = obj_get(j, "form") != 0; /* spec 051: an HTML form's fields came with the query's */
    GC_ROOT(&path);
    GC_ROOT(&query);
    GC_ROOT(&headers);
    GC_ROOT(&body);
    int has_body_field = 0;
    long at = 0;
    for (long f = 0; f < n; f++) {
        Node *field = next_member(t->decl.n->b.v, &at);
        Str *name = field->a.n->a.s;
        Type *ft = rt_concrete(field_type_in(t, field->b.n->type));
        Node *h = annot(field, "header");
        int fok = 1, given = 1;
        long v = 0;
        jd_plen = 0;
        if (str_eq_cstr(name, "body")) {
            has_body_field = 1;
            if (body) v = from_j(body, ft, 1, 0, &fok);
            else given = 0;
        } else {
            long text = obj_get_str(path, name); /* a path variable */
            Str *src = name;
            if (!text && h) { /* a header: its name compared without case */
                src = ((Node *)vec_get(h->b.v, 0))->a.s;
                Map *hm = headers ? ((Variant *)headers)->pay.p : 0;
                for (long i = 0; hm && i < hm->used && !text; i++) {
                    Str *k = hm->entries[i].key.s;
                    if (!hm->entries[i].live || k->len != src->len) continue;
                    long d = 0;
                    while (d < k->len && ((k->data[d] | 32) == (src->data[d] | 32))) d++;
                    if (d == k->len) text = hm->entries[i].val.i;
                }
            }
            jp_push(src->data, src->len, 1);
            if (text) {
                v = text_value(((Variant *)text)->pay.s, ft, &fok);
            } else if (!h) { /* query values */
                long vals = obj_get_str(query, name);
                List *vs = vals ? ((Variant *)vals)->pay.p : 0;
                if ((!vs || !vs->len) && form && ft->kind == TY_BOOL) {
                    v = 0; /* spec 051: an unchecked checkbox sends nothing: false */
                } else if (!vs || !vs->len) {
                    given = 0;
                } else if (form && ft->kind == TY_BOOL && vs->len == 1 &&
                           str_eq_cstr(((Variant *)vs->data[0].p)->pay.s, "on")) {
                    v = 1; /* a checked checkbox sends `on` */
                } else if (ft->kind == TY_LIST) {
                    List *out = list_new(vs->len);
                    GC_ROOT(&out);
                    for (long i = 0; i < ((List *)((Variant *)obj_get_str(query, name))->pay.p)->len; i++) {
                        List *cur = ((Variant *)obj_get_str(query, name))->pay.p;
                        long x = text_value(((Variant *)cur->data[i].p)->pay.s, rt_concrete(ft->a.t), &fok);
                        list_push(out, x);
                    }
                    v = (long)out;
                    GC_UNROOT(1);
                } else if (vs->len > 1) {
                    prob(0, "repeated", "given more than once", 0, 0, 0, 0);
                    fok = 0;
                } else {
                    v = text_value(((Variant *)vs->data[0].p)->pay.s, ft, &fok);
                }
            } else {
                given = 0;
            }
        }
        if (!given) {
            Node *d = annot(field, "default");
            if (d) {
                rec->fields[f].i = annot_value(vec_get(d->b.v, 0), ft);
            } else {
                if (!jd_plen) jp_push(name->data, name->len, 1);
                prob(0, "missing", "missing", 0, 0, 0, 0);
                *ok = 0;
            }
            continue;
        }
        if (!fok) {
            *ok = 0;
            continue;
        }
        rec->fields[f].i = v;
        long before = jd_probs->len;
        check_limits(field, ft, v);
        if (jd_probs->len != before) *ok = 0;
    }
    if (body && !has_body_field) {
        jd_plen = 0;
        jp_push("body", 4, 1);
        prob(0, "no_body", "this operation takes no body", 0, 0, 0, 0);
        *ok = 0;
    }
    jd_plen = 0;
    GC_UNROOT(6);
    return (long)rec;
}

/* Spec 148: what a command-line flag for a field of type t holds: `int`, `float`, `bool`, `str`, `bytes` or
 * an enum-like variant's cases (`json|text`), after `list ` for a list and `option ` for an Option; "" when no
 * flag can give the type. column (std.parquet, spec 155): and `decimal`. */
static Str *flag_kind(Type *t, int column)
{
    SB *sb = sb_new();
    GC_ROOT(&sb);
    int list = t->kind == TY_LIST;
    if (list) sb_cstr(sb, "list "), t = rt_concrete(t->a.t);
    else if (is_option(t)) sb_cstr(sb, "option "), t = rt_concrete(pg_member(t, 0));
    char *name = 0;
    switch (t->kind) {
    case TY_INT: name = "int"; break;
    case TY_FLOAT: name = "float"; break;
    case TY_BOOL: name = list ? 0 : "bool"; break;
    case TY_STR: name = "str"; break;
    case TY_BYTES: name = "bytes"; break;
    case TY_VARIANT:
        name = "";
        for (long i = 0; i < pg_nmembers(t); i++) {
            if (pg_member(t, i)) name = 0;
            if (!name) break;
            if (i) sb_byte(sb, '|');
            sb_str(sb, member_name(t, i));
        }
        break;
    case TY_RECORD: name = column && is_decimal(t) ? "decimal" : 0; break;
    default: break;
    }
    if (name) sb_cstr(sb, name);
    Str *r = name ? sb_finish(sb) : str_new("", 0);
    GC_UNROOT(1);
    return r;
}

/* Spec 148: field's `@default` as text after a `=`, or "" without one. */
static Str *default_text(Node *field, Type *ft)
{
    Node *d = annot(field, "default");
    if (!d) return str_new("", 0);
    Node *e = vec_get(d->b.v, 0);
    Node *lit = e->kind == N_UNARY ? e->a.n : e;
    Str *v = 0;
    switch (lit->kind) {
    case N_INT: v = int_to_str(annot_value(e, ft)); break;
    case N_FLOAT: v = float_to_str(annot_value(e, ft)); break;
    case N_BOOL: v = str_from_cstr(e->a.i ? "true" : "false"); break;
    case N_STR: v = e->a.s; break;
    case N_VCASE: v = e->b.n->a.s; break;
    default: v = str_new("", 0); /* [] */
    }
    return msg("=$1", v, 0, 0);
}

/* `__json_fields(xs)` with xs a list[T] (empty: only its type counts): T's field names, in order. With a second
 * argument (1: std.cli, spec 148; 2: std.parquet, spec 155), three texts for each field: its name, its flag_kind and
 * its default_text. */
List *json_fields(Node *call, long mode)
{
    Type *t = rt_concrete(rt_concrete(((Node *)vec_get(call->b.v, 0))->type)->a.t);
    int flags = call->b.v->n > 1;
    List *out = list_new(4);
    if (t->kind != TY_RECORD) return out;
    GC_ROOT(&out);
    long at = 0;
    for (Node *m; (m = next_member(t->decl.n->b.v, &at));) {
        list_push(out, (long)m->a.n->a.s);
        if (!flags) continue;
        Type *ft = rt_concrete(field_type_in(t, m->b.n->type));
        list_push(out, (long)flag_kind(ft, mode == 2));
        list_push(out, (long)default_text(m, ft));
    }
    GC_UNROOT(1);
    return out;
}

/* The field a column's value gives directly, or 0 when it takes from_record's rules to say (another type,
 * null for no Option). v's cases are std.sqlite's Value: integer, real, text, blob, null; and, in std.parquet's
 * (spec 155), boolean and decimal. */
static int row_field(Variant *v, Type *t, long *out)
{
    long tag = (long)(uint32_t)v->tag;
    if (t->kind == TY_VARIANT && is_option(t)) {
        if (tag == 4) return *out = (long)make_result(1, 0), 1;
        long x;
        if (!row_field(v, rt_concrete(pg_member(t, 0)), &x)) return 0;
        return *out = (long)make_result(0, x), 1; /* (x is a scalar, or a text the row holds) */
    }
    *out = v->pay.i;
    switch (t->kind) {
    case TY_INT: return tag == 0;
    case TY_BOOL: return tag == 5 || (tag == 0 && (v->pay.i == 0 || v->pay.i == 1));
    case TY_STR: return tag == 2;
    case TY_BYTES: return tag == 3;
    case TY_RECORD: return tag == 6 && is_decimal(t);
    case TY_FLOAT:
        if (tag == 0) *out = double_to_bits((double)v->pay.i);
        return tag <= 1;
    default: return 0;
    }
}

/* mode bit 64 (row_as): the record T of a std.sqlite Row without a Json in between, when every column is
 * a field of its name and type and no field has an annotation; else 0, and row_as goes the long way,
 * which has the rules and the errors. The row is rooted: the caller's frame holds it. */
static Record *row_record(Record *row, Type *t)
{
    if (t->kind != TY_RECORD) return 0;
    List *cols = row->fields[0].p, *vals = row->fields[1].p;
    Vec *members = t->decl.n->b.v;
    long n = pg_nmembers(t);
    if (cols->len != n || vals->len != n || n > 64) return 0;
    Record *rec = alloc_obj(OBJ_RECORD, n * 8);
    GC_ROOT(&rec);
    unsigned long seen = 0;
    int ok = 1;
    long f = 0, at = 0;
    for (long i = 0; ok && i < n; i++, f++) {
        Node *m = next_member(members, &at); /* (a query mostly names its columns in the fields' order) */
        if (!m || !str_eq(m->a.n->a.s, cols->data[i].p))
            for (f = at = 0; (m = next_member(members, &at)) && !str_eq(m->a.n->a.s, cols->data[i].p); f++) {}
        if (!m || seen >> f & 1 || m->c.v) ok = 0;
        else ok = row_field(vals->data[i].p, rt_concrete(field_type_in(t, m->b.n->type)), &rec->fields[f].i);
        if (ok) seen |= 1UL << f;
    }
    GC_UNROOT(1);
    return ok ? rec : 0;
}

/* Spec 155: `__record_values(r)`: r's fields as row_field's values, in order; a case without a value is its name, as in
 * JSON. A type with no value (std.parquet refuses those first, by their flag_kind) is null. */
List *record_values(Record *r, Node *call)
{
    Type *t = rt_concrete(((Node *)vec_get(call->b.v, 0))->type);
    GC_ROOT(&r);
    List *out = list_new(8);
    GC_ROOT(&out);
    long at = 0;
    Node *m;
    for (long i = 0; t->kind == TY_RECORD && (m = next_member(t->decl.n->b.v, &at)); i++) {
        Type *ft = rt_concrete(field_type_in(t, m->b.n->type));
        long v = r->fields[i].i;
        int none = 0;
        if (is_option(ft)) {
            none = (uint32_t)((Variant *)v)->tag != 0;
            v = ((Variant *)v)->pay.i;
            ft = rt_concrete(pg_member(ft, 0));
        }
        int tag = none ? 4 : ft->kind == TY_INT ? 0 : ft->kind == TY_FLOAT ? 1 : ft->kind == TY_STR ? 2
                  : ft->kind == TY_BYTES ? 3 : ft->kind == TY_BOOL ? 5 : is_decimal(ft) ? 6 : 4;
        if (!none && ft->kind == TY_VARIANT && !pg_member(ft, (long)(uint32_t)((Variant *)v)->tag))
            tag = 2, v = (long)member_name(ft, (long)(uint32_t)((Variant *)v)->tag);
        list_push(out, (long)make_result(tag, tag == 4 ? 0 : v)); /* (a Variant of case tag) */
    }
    GC_UNROOT(2);
    return out;
}

/* result[T] for `__from_json(j, mode)`: T from the call's type. */
Variant *json_from(long j, long mode, Node *call)
{
    Type *t = rt_concrete(call->type)->a.t;
    if (mode & 64) {
        long rec = (long)row_record((Record *)j, rt_concrete(t));
        GC_ROOT(&rec);
        Variant *direct = make_result(!rec, rec ? rec : (long)str_new("", 0));
        GC_UNROOT(1);
        return direct;
    }
    jd_probs = list_new(4);
    jd_mode = mode;
    jd_plen = 0;
    jd_call = call;
    int ok = 1;
    long v = (mode & 4) && t->kind == TY_RECORD ? web_record(j, t, &ok) : from_j(j, t, 0, 0, &ok);
    GC_ROOT(&v);
    Variant *r;
    if (ok && !jd_probs->len) {
        r = make_result(0, v);
    } else {
        SB *sb = sb_new();
        GC_ROOT(&sb);
        for (long i = 0; i < jd_probs->len; i++) {
            if (i) sb_cstr(sb, mode & 2 ? "\n" : "; ");
            sb_str(sb, (Str *)jd_probs->data[i].p);
        }
        r = make_result(1, (long)sb_finish(sb));
        GC_UNROOT(1);
    }
    jd_probs = 0;
    GC_UNROOT(1);
    return r;
}
