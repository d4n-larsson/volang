/* vo doc (spec 007 US1, research R7; ported from src/doc.s, spec 008): exact signatures from the
 * checker's own declarations, descriptions and examples from the comments above each item in the
 * library source, builtins from the reference's table. `vo doc [--json] [NAME]` (contracts/cli.md). */
#include "vo.h"

static char *const doc_modules[] = {"json", "time", "text", "random", "http", "collections", "fs", "process", "math", "bytes", "regex", "sqlite", "web", "option", "crypto", "tcp", "bits", "decimal", "security", "lists", "workers", "log", "metrics", "sse", "websocket", "image", "migrations", "terminal", "path", "matrix", "csv", 0};

static Vec *doc_collect; /* doc_module and doc_builtins collect names here instead of printing */

#define J_HEAD "{\"v\":1,\"kind\":\"doc\",\"module\":"
#define J_NAME ",\"name\":"
#define J_ITEM ",\"item\":\""
#define J_SIG "\",\"signature\":"
#define J_DESC ",\"description\":"
#define J_CLOSE "}\n"

/* ---- small helpers ---- */

/* The text of a one-line comment node after its `#` and `skip` more characters. */
Str *doc_line_text(long file, Node *node, long skip)
{
    char *text = file_get((int)file)->text;
    long from = (long)node->start + 1 + skip; /* past `#` */
    if (from >= node->end) return str_new(0, 0);
    return str_new(text + from, node->end - from);
}

/* 1 when the comment is `#` followed by five spaces (an example line). */
long doc_is_example(long file, Node *node)
{
    char *p = file_get((int)file)->text + node->start;
    if ((long)node->end - node->start < 7) return 0;
    for (int i = 1; i < 6; i++)
        if (p[i] != ' ') return 0;
    return 1;
}

/* 1 when the comment is `#` and nothing else but spaces (spec 066: it ends a paragraph). */
long doc_is_blank(long file, Node *node)
{
    char *p = file_get((int)file)->text;
    for (long i = (long)node->start + 1; i < node->end; i++)
        if (p[i] != ' ' && p[i] != '\t' && p[i] != '\r') return 0;
    return 1;
}

/* The index of the topmost node of the doc comment of items[index]: the comments on the lines right
 * above it, or right above its annotations; index when it has none. */
long doc_block_top(long file, Vec *items, long index)
{
    long next = pos_line((int)file, ((Node *)vec_get(items, index))->start); /* the line below a comment */
    long top = index;
    int comments = 0;
    while (top > 0) {
        Node *c = vec_get(items, top - 1);
        if (c->kind != N_COMMENT && (c->kind != N_ANNOTATION || comments)) break;
        long line = pos_line((int)file, c->start);
        if (line + 1 != next) break;
        next = line;
        comments |= c->kind == N_COMMENT;
        top--;
    }
    return top;
}

/* ---- spec 066: example lines as tests ---- */

long ex_on;  /* 1: `vo test` is checking a program: its own files' examples become tests; 2 (spec 067): a
                query or an edit is, and they are read quietly: their names go to the reference log, their
                diagnostics are dropped (ex_span_drop), those with an error are removed (doc_examples_settle) */
Vec *ex_spans;  /* quiet mode: an ExSpan for every example line of the program being checked */
Str *ex_own;    /* the package of the entry file, or 0 */
Vec *ex_unread; /* the ExSpans of the last check whose example did not parse or check (vo edit: W0604) */

/* 1 when a diagnostic at (file, start) lies in an example line that is read quietly: diag_add then
 * leaves it out. An error marks the line unread. */
int ex_span_drop(long file, long start, int sev)
{
    for (long i = 0; ex_spans && i < ex_spans->n; i++) {
        ExSpan *s = vec_get(ex_spans, i);
        if (s->file != file || start < s->start || start > s->end) continue;
        if (sev == SEV_ERROR) s->unread = 1;
        return 1;
    }
    return 0;
}

/* 1 when a logged node of the example goes: all of an unread one's, and of a read one the call of
 * `expect_eq` that stands for the whole line and its name, which nobody wrote. */
static int ex_goes(ExSpan *s, Node *n, Node *item)
{
    if (!n) return 0;
    if (s->unread || !s->test)
        return (s->test && item == s->test) ||
               ((long)n->file == s->file && (long)n->start >= s->start && (long)n->start <= s->end);
    Node *stmt = vec_get(s->test->b.n->a.v, 0);
    return n == stmt || n == stmt->a.n || n == stmt->a.n->a.n;
}

/* After a quiet check: an example that did not parse or check leaves nothing behind. Its entries go
 * from the reference log and the logged expressions (it may have resolved some names before it failed),
 * its test from its file's items; ex_unread lists these lines. */
void doc_examples_settle(void)
{
    ex_unread = vec_new();
    for (long i = 0; ex_spans && i < ex_spans->n; i++) {
        ExSpan *s = vec_get(ex_spans, i);
        int unread = s->unread || !s->test;
        if (unread) vec_push(ex_unread, s);
        long k = 0;
        for (long j = 0; q_log && j < q_log->n; j++) {
            RefLog *r = vec_get(q_log, j);
            if (!ex_goes(s, r->node, r->item)) q_log->data[k++] = q_log->data[j];
        }
        if (q_log) q_log->n = k;
        k = 0;
        for (long j = 0; q_exprs && j < q_exprs->n; j++)
            if (!ex_goes(s, q_exprs->data[j].n, 0)) q_exprs->data[k++] = q_exprs->data[j];
        if (q_exprs) q_exprs->n = k;
        if (!unread) continue;
        Vec *items = file_get((int)s->file)->ast->a.v;
        k = 0;
        for (long j = 0; j < items->n; j++)
            if (vec_get(items, j) != s->test) items->data[k++] = items->data[j];
        items->n = k;
    }
    ex_spans = 0;
}

/* One test (parse_example_only) per example line of the doc comment of items[index], named NAME#1,
 * NAME#2, ... and pushed on out; uses is the documented function's clause, or 0. */
static void ex_of_block(long file, Vec *items, long index, Str *name, Node *uses, Vec *out)
{
    long n = 0;
    for (long i = doc_block_top(file, items, index); i < index; i++) {
        Node *c = vec_get(items, i);
        if (c->kind != N_COMMENT || !doc_is_example(file, c)) continue;
        n++;
        FileRec *f = file_get((int)file);
        Token *kept = f->tokens; /* lex_range stores its tokens as the file's */
        ExSpan *span = 0;
        if (ex_on == 2) { /* spec 067: registered before it is lexed, so that its diagnostics are dropped */
            span = alloc(sizeof(ExSpan));
            span->file = file;
            span->start = (long)c->start + 6;
            span->end = c->end;
            span->unread = 0;
            span->test = 0;
            if (!ex_spans) ex_spans = vec_new();
            vec_push(ex_spans, span);
        }
        Token *toks = lex_range((int)file, (long)c->start + 6, c->end);
        f->tokens = kept;
        Node *t = parse_example_only((int)file, toks, (long)c->start + 6, c->end);
        if (!t) continue;
        if (span) span->test = t;
        SB *sb = sb_new();
        GC_ROOT(&sb);
        sb_str(sb, name);
        sb_byte(sb, '#');
        int_to_dec(sb, n);
        GC_UNROOT(1);
        t->a.s = sb_finish(sb);
        t->c.n = uses;
        vec_push(out, t);
    }
}

/* Appends to the file's items a test for every example line in the doc comments of its functions,
 * records, variants, fields and cases (research R1). Only for the program's own files under `vo test`. */
void doc_examples_add(long file)
{
    FileRec *f = file_get((int)file);
    if (!ex_on || f->std) return;
    Str *pkg = pkg_of_path(f->path);
    if (pkg && !(ex_own && str_eq(pkg, ex_own))) return;
    Vec *items = f->ast->a.v;
    Vec *out = vec_new();
    long n = items->n;
    for (long i = 0; i < n; i++) {
        Node *it = vec_get(items, i);
        if ((it->kind != N_FN && it->kind != N_RECORD && it->kind != N_VARIANT) || !it->a.n) continue;
        Node *uses = it->kind == N_FN && it->a.n->b.fx ? it->a.n->b.fx->uses : 0;
        Vec *tps = uses ? it->a.n->b.fx->tparams : 0; /* a clause naming an effect parameter cannot be a test's */
        for (long j = 0; tps && j < tps->n; j++)
            if (((Node *)vec_get(tps, j))->b.i == TPC_EFFECTS) uses = 0;
        ex_of_block(file, items, i, it->a.n->a.s, uses, out);
        if (it->kind == N_FN || !it->b.v) continue;
        for (long j = 0; j < it->b.v->n; j++) {
            Node *m = vec_get(it->b.v, j);
            if (m->kind != N_FIELD_DECL && m->kind != N_CASE_DECL) continue;
            if (!m->a.n) continue;
            ex_of_block(file, it->b.v, j, msg("$1.$2", it->a.n->a.s, m->a.n->a.s, 0), 0, out);
        }
    }
    for (long i = 0; i < out->n; i++) vec_push(items, vec_get(out, i));
}

/* The description (out[0]) and examples (out[1]) of the item at index:
 * the comments on the lines right above it, or right above its annotations (spec 027: `@allow` stands
 * between a function's documentation and the function). Both 0 when it has none (an internal item). */
void doc_comments(long file, Vec *items, long index, Str **out)
{
    out[0] = 0;
    out[1] = 0;
    long top = doc_block_top(file, items, index);
    SB *desc = 0; /* spec 023: every description line, joined by spaces (std uses one line); spec 066:
                     an empty comment line starts a new paragraph (an empty line in the text) */
    SB *ex = 0;   /* spec 066: every example line, in order, joined by newlines */
    int brk = 0;  /* an empty comment line stands between the last description line and this one */
    GC_ROOT(&desc);
    GC_ROOT(&ex);
    for (long i = top; i < index; i++) {
        Node *c = vec_get(items, i);
        if (c->kind != N_COMMENT) continue; /* an annotation */
        if (doc_is_example(file, c)) {
            if (!ex) ex = sb_new();
            else sb_byte(ex, '\n');
            sb_str(ex, doc_line_text(file, c, 5));
            continue;
        }
        if (doc_is_blank(file, c)) {
            brk = 1;
            continue;
        }
        if (!desc) desc = sb_new();
        else sb_cstr(desc, brk ? "\n\n" : " ");
        brk = 0;
        sb_str(desc, doc_line_text(file, c, 1));
    }
    if (desc) out[0] = sb_finish(desc);
    if (ex) out[1] = sb_finish(ex);
    GC_UNROOT(2);
}

/* The end of the first line of s (its length when it has one line): the summary of a description, the
 * first of the examples. */
static long doc_first_len(Str *s)
{
    long n = 0;
    while (n < s->len && s->data[n] != '\n') n++;
    return n;
}

/* spec 066: `,"description":…,"summary":…` (the first paragraph) and `,"example":…,"examples":[…]`
 * (the first, then all) of a doc record; each pair only when there is one. */
void doc_desc_json(SB *sb, Str *desc, Str *examples)
{
    if (desc) {
        sb_cstr(sb, J_DESC);
        json_str_into(sb, desc);
        sb_cstr(sb, ",\"summary\":");
        json_str_into(sb, str_new(desc->data, doc_first_len(desc)));
    }
    if (!examples) return;
    sb_cstr(sb, ",\"example\":");
    json_str_into(sb, str_new(examples->data, doc_first_len(examples)));
    sb_cstr(sb, ",\"examples\":[");
    for (long i = 0; i <= examples->len; i++) {
        long j = i;
        while (j < examples->len && examples->data[j] != '\n') j++;
        if (i) sb_byte(sb, ',');
        json_str_into(sb, str_new(examples->data + i, j - i));
        i = j;
    }
    sb_byte(sb, ']');
}

/* spec 066: a description as text, indented by four spaces: every paragraph with an empty line between
 * (full), or the summary. */
void doc_desc_text(SB *sb, Str *desc, long full)
{
    long end = full ? desc->len : doc_first_len(desc);
    sb_cstr(sb, "    ");
    for (long i = 0; i < end; i++) {
        if (desc->data[i] == '\n') { /* a paragraph break is two newlines */
            sb_cstr(sb, "\n\n    ");
            i++;
        } else {
            sb_byte(sb, desc->data[i]);
        }
    }
    sb_byte(sb, '\n');
}

/* spec 018: a test's documentation: every comment line directly above items[index] (above its
 * annotations), `#` and one space removed, joined by newlines; "" when there is none. */
Str *doc_block(long file, Vec *items, long index)
{
    long next = pos_line((int)file, ((Node *)vec_get(items, index))->start);
    long top = index; /* the first comment of the block */
    for (long i = index - 1; i >= 0; i--) {
        Node *c = vec_get(items, i);
        if (c->kind != N_COMMENT && c->kind != N_ANNOTATION) break;
        long line = pos_line((int)file, c->start);
        if (line + 1 != next) break;
        next = line;
        if (c->kind == N_COMMENT) top = i;
        else if (top != index) break; /* an annotation above the comments ends the block */
    }
    SB *sb = sb_new();
    GC_ROOT(&sb);
    for (long i = top; i < index; i++) {
        Node *c = vec_get(items, i);
        if (c->kind != N_COMMENT) continue;
        if (sb->len) sb_byte(sb, '\n');
        char *text = file_get((int)file)->text;
        long from = (long)c->start + 1; /* past `#`, then one space */
        if (from < c->end && text[from] == ' ') from++;
        sb_bytes(sb, text + from, c->end - from);
    }
    GC_UNROOT(1);
    return sb_finish(sb);
}

void doc_out(SB *sb)
{
    out_bytes(1, sb->ptr, sb->len);
}

/* ---- signatures ---- */

/* [T, U: ordered, E: effects] when the item has type parameters. */
void doc_tparams(SB *sb, Node *decl)
{
    Vec *tps = ty_tparams_of(decl); /* (records and variants keep theirs on the declaration) */
    if (!tps || !tps->n) return;
    sb_byte(sb, '[');
    for (long i = 0; i < tps->n; i++) {
        if (i) sb_cstr(sb, ", ");
        Node *tp = vec_get(tps, i);
        sb_str(sb, tp->a.n->a.s);
        if (tp->b.i == TPC_ORDERED)
            sb_cstr(sb, ": ordered");
        else if (tp->b.i == TPC_EFFECTS)
            sb_cstr(sb, ": effects");
        else if (tp->b.i == TPC_JSON)
            sb_cstr(sb, ": json");
        else if (tp->b.i == TPC_KEY)
            sb_cstr(sb, ": key");
    }
    sb_byte(sb, ']');
}

/* fn name[T](a: A, b: B) -> R uses E; record Name { f: T; ... }; variant Name { c(T); d; }. */
/* ` { f: T; ... }`: a record's fields (spec 060: also a case's, from its hidden record). */
static void doc_fields(SB *sb, Node *record)
{
    sb_cstr(sb, " { ");
    for (long i = 0;; i++) {
        Node *m = member_at(record->b.v, i);
        if (!m) break;
        sb_str(sb, m->a.n->a.s);
        sb_cstr(sb, ": ");
        ty_name_into(sb, m->b.n->type);
        sb_cstr(sb, "; ");
    }
    sb_byte(sb, '}');
}

void doc_signature(SB *sb, Node *item)
{
    if (item->kind == N_CONST) { /* spec 031: const name: type = value */
        sb_cstr(sb, "const ");
        sb_str(sb, item->a.n->a.s);
        if (ty_bad(item->type)) return;
        sb_cstr(sb, ": ");
        sb_str(sb, ty_name(item->type));
        sb_cstr(sb, " = ");
        render_value(sb, item->c.n->a.i, item->type);
        return;
    }
    if (item->kind == N_EFFECTS) { /* spec 030: effects Name = e, ... (and what it stands for) */
        sb_cstr(sb, "effects ");
        sb_str(sb, item->a.n->a.s);
        sb_cstr(sb, " = ");
        fx_render_written(sb, item->b.n);
        if (!fx_names_set(item->b.n) || !item->c.p) return;
        sb_cstr(sb, " (");
        es_render(item->c.p, sb);
        sb_byte(sb, ')');
        return;
    }
    if (item->kind != N_RECORD && item->kind != N_VARIANT) { /* a function */
        sb_cstr(sb, "fn ");
        sb_str(sb, item->a.n->a.s);
        doc_tparams(sb, item);
        sb_byte(sb, '(');
        Vec *params = item->b.v;
        for (long i = 0; i < params->n; i++) {
            if (i) sb_cstr(sb, ", ");
            Node *p = vec_get(params, i);
            sb_str(sb, p->a.n->a.s);
            sb_cstr(sb, ": ");
            ty_name_into(sb, p->type);
        }
        sb_byte(sb, ')');
        Fx *fx = item_fx(item); /* effects */
        int effects = fx && fx->declared && !es_is_empty(fx->declared);
        if (item->type && item->type->kind != TY_VOID) { /* the return type, unless void */
            int open = effects && item->type->kind == TY_FUNC && es_is_empty(item->type->decl.es);
            sb_cstr(sb, open ? " -> (" : " -> "); /* a pure function type would take the ` uses` */
            ty_name_into(sb, item->type);
            if (open) sb_byte(sb, ')');
        }
        if (!effects) return;
        sb_cstr(sb, " uses ");
        if (fx_names_set(fx->uses)) { /* spec 030: as written, then what it stands for */
            fx_render_written(sb, fx->uses);
            sb_cstr(sb, " (");
            es_render(fx->declared, sb);
            sb_byte(sb, ')');
            return;
        }
        es_render(fx->declared, sb);
        return;
    }
    int record = item->kind == N_RECORD; /* record Name { f: T; ... } */
    sb_cstr(sb, record ? "record " : "variant ");
    sb_str(sb, item->a.n->a.s);
    doc_tparams(sb, item);
    if (record) {
        doc_fields(sb, item);
        return;
    }
    sb_cstr(sb, " { ");
    for (long i = 0;; i++) {
        Node *m = member_at(item->b.v, i);
        if (!m) break;
        sb_str(sb, m->a.n->a.s);
        if (m->c.n) { /* spec 060: a case with fields */
            doc_fields(sb, m->c.n);
            sb_byte(sb, ' ');
            continue;
        } else if (m->b.n) { /* the case's type */
            sb_byte(sb, '(');
            ty_name_into(sb, m->b.n->type);
            sb_byte(sb, ')');
        }
        sb_byte(sb, ';');
        sb_byte(sb, ' ');
    }
    sb_byte(sb, '}');
}

/* {"name":NAME,"type":TYPE} (type 0: null). */
void doc_json_pair(SB *sb, Str *name, Type *type)
{
    sb_cstr(sb, "{\"name\":");
    json_str_into(sb, name);
    sb_cstr(sb, ",\"type\":");
    if (type)
        json_str_into(sb, ty_name(type));
    else
        sb_cstr(sb, "null");
    sb_byte(sb, '}');
}

/* Appends text as a JSON list of strings, cut at ", " outside parentheses ("" gives []). */
void doc_json_split(SB *sb, Str *text)
{
    sb_byte(sb, '[');
    if (text->len) {
        long from = 0, depth = 0, i = 0;
        while (i < text->len) {
            int c = (unsigned char)text->data[i];
            if (c == '(') depth++;
            if (c == ')') depth--;
            if (c == ',' && !depth) { /* a piece ends at this comma */
                doc_json_piece(sb, text, from, i);
                sb_byte(sb, ',');
                i += 2;
                from = i;
                continue;
            }
            i++;
        }
        doc_json_piece(sb, text, from, i);
    }
    sb_byte(sb, ']');
}

void doc_json_piece(SB *sb, Str *text, long from, long to)
{
    json_str_into(sb, str_new(text->data + from, to - from));
}

/* ,"tparams":[...],"params":[...],"returns":"T","effects":[...] for a function;
 * ,"tparams":[...],"fields":[...] or "cases":[...] for a record or variant. */
void doc_json_shape(SB *sb, Node *item)
{
    sb_cstr(sb, ",\"tparams\":"); /* the type parameters as written: "T", "T: ordered" */
    SB *tp = sb_new();
    doc_tparams(tp, item);
    Str *inner = tp->len ? str_new(tp->ptr + 1, tp->len - 2) : str_new(0, 0); /* without the brackets */
    doc_json_split(sb, inner);
    if (item->kind == N_FN) { /* a function: parameters, return type, effects */
        sb_cstr(sb, ",\"params\":[");
        Vec *params = item->b.v;
        for (long i = 0; i < params->n; i++) {
            if (i) sb_byte(sb, ',');
            Node *p = vec_get(params, i);
            doc_json_pair(sb, p->a.n->a.s, p->type);
        }
        sb_cstr(sb, "],\"returns\":");
        json_str_into(sb, ty_name(item->type));
        sb_cstr(sb, ",\"effects\":");
        SB *eff = sb_new();
        Fx *fx = item_fx(item);
        if (fx && fx->declared) es_render(fx->declared, eff);
        doc_json_split(sb, sb_finish(eff));
        return;
    }
    if (item->kind == N_CONST) return; /* spec 031: the signature says it all */
    if (item->kind == N_EFFECTS) { /* spec 030: the effects it stands for */
        sb_cstr(sb, ",\"effects\":");
        SB *eff = sb_new();
        if (item->c.p) es_render(item->c.p, eff);
        doc_json_split(sb, sb_finish(eff));
        return;
    }
    sb_cstr(sb, item->kind == N_RECORD ? ",\"fields\":[" : ",\"cases\":["); /* fields or cases */
    for (long i = 0;; i++) {
        Node *m = member_at(item->b.v, i);
        if (!m) break;
        if (i) sb_byte(sb, ',');
        doc_json_pair(sb, m->a.n->a.s, m->b.n ? m->b.n->type : 0);
        if (m->kind == N_CASE_DECL && m->c.n) { /* spec 060: a case with fields, `"fields":[...]` inside its
                                                  pair (a record field's c holds its annotations) */
            sb->len--;
            sb_cstr(sb, ",\"fields\":[");
            for (long j = 0;; j++) {
                Node *f = member_at(m->c.n->b.v, j);
                if (!f) break;
                if (j) sb_byte(sb, ',');
                doc_json_pair(sb, f->a.n->a.s, f->b.n->type);
            }
            sb_cstr(sb, "]}");
        }
    }
    sb_byte(sb, ']');
}

/* ---- one item ---- */

/* Text: the signature, the description indented, and (full) the example; or one JSON record. */
/* spec 023: the fields of an item's doc record, from "module" on (vo doc prints them in its record,
 * vo query type-at as "doc"); desc 0 leaves "description" out. */
void doc_item_fields(SB *sb, Str *module, Node *item, Str *desc, Str *example)
{
    SB *sig = sb_new(); /* the signature on its own */
    doc_signature(sig, item);
    sb_cstr(sb, "\"module\":");
    json_str_into(sb, module);
    sb_cstr(sb, J_NAME);
    json_str_into(sb, item->a.n->a.s);
    sb_cstr(sb, J_ITEM);
    sb_cstr(sb, item->kind == N_RECORD    ? "record"
                : item->kind == N_VARIANT ? "variant"
                : item->kind == N_EFFECTS ? "effects"
                : item->kind == N_CONST   ? "const"
                                          : "fn");
    sb_cstr(sb, J_SIG);
    json_str_into(sb, sb_finish(sig));
    doc_json_shape(sb, item);
    doc_desc_json(sb, desc, example);
}

void doc_print_item(Str *module, Node *item, Str *desc, Str *example, long full)
{
    SB *sb = sb_new();
    SB *sig = sb_new(); /* the signature on its own */
    doc_signature(sig, item);
    Str *use = 0; /* spec 058: how a program writes the item: `json.parse_json` after `import std.json;` */
    if (full && module && item->a.n && (item->flags & NF_EXPORT)) {
        long last = module->len;
        while (last > 0 && module->data[last - 1] != '.') last--;
        use = msg("$1.$2", str_new(module->data + last, module->len - last), item->a.n->a.s, 0);
    }
    if (opt_json) {
        sb_cstr(sb, "{\"v\":1,\"kind\":\"doc\",");
        doc_item_fields(sb, module, item, desc, example);
        if (use) {
            sb_cstr(sb, ",\"use\":");
            json_str_into(sb, use);
        }
        sb_cstr(sb, J_CLOSE);
    } else {
        sb_bytes(sb, sig->ptr, sig->len);
        sb_byte(sb, '\n');
        if (desc && desc->len) /* none for an exported package item without a doc comment */
            doc_desc_text(sb, desc, full);
        if (use) {
            sb_cstr(sb, "    use: import ");
            sb_str(sb, module);
            sb_cstr(sb, "; then ");
            sb_str(sb, use);
            sb_byte(sb, '\n');
        }
        for (long i = 0; full && example && i <= example->len; i++) { /* spec 066: one line each */
            long j = i;
            while (j < example->len && example->data[j] != '\n') j++;
            sb_cstr(sb, "    example: ");
            sb_bytes(sb, example->data + i, j - i);
            sb_byte(sb, '\n');
            i = j;
        }
    }
    doc_out(sb);
}

/* ---- a module ---- */

/* The file id of an embedded std/ file, registered once; -1 when there is none. */
long doc_std_file(Str *path)
{
    long id = file_find(path);
    return id >= 0 ? id : std_lookup(path);
}

/* Checks std/MODULE.vo and prints its documented items (all of them, or the one named item_name);
 * returns how many were printed, or -1 when there is no such module. */
long doc_module(char *module_word, Str *item_name)
{
    SB *sb = sb_new(); /* the path std/MODULE.vo and the module's name std.MODULE */
    sb_cstr(sb, "std/");
    sb_cstr(sb, module_word);
    sb_cstr(sb, ".vo");
    long file = doc_std_file(sb_finish(sb));
    if (file < 0) return -1;
    check_program((int)file, 0);
    SB *mb = sb_new();
    sb_cstr(mb, "std.");
    sb_cstr(mb, module_word);
    return doc_file(file, sb_finish(mb), item_name);
}

/* The checked file's exported items as members of module (all of them, or the one named
 * item_name): printed, or collected into doc_collect; returns how many were printed. */
long doc_file(long file, Str *module, Str *item_name)
{
    Vec *items = file_get((int)file)->ast->a.v;
    long printed = 0;
    for (long i = 0; i < items->n; i++) {
        Node *it = vec_get(items, i);
        if (it->kind != N_FN && it->kind != N_RECORD && it->kind != N_VARIANT && it->kind != N_EFFECTS &&
            it->kind != N_CONST)
            continue;
        if (item_name && !str_eq(it->a.n->a.s, item_name)) continue; /* only the named item */
        if (!(it->flags & NF_EXPORT)) continue; /* spec 010: private to its file */
        Str *found[2];
        doc_comments(file, items, i, found);
        if (!found[0]) found[0] = str_from_cstr(""); /* exported without a doc comment (packages) */
        if (doc_collect) { /* collecting: std.MODULE.ITEM */
            Str *dotted = str_concat(module, str_from_cstr("."));
            vec_push(doc_collect, str_concat(dotted, it->a.n->a.s));
            continue;
        }
        doc_print_item(module, it, found[0], found[1], item_name != 0);
        printed++;
    }
    return printed;
}

/* ---- packages (spec 007 T044): modules of the nearest vo.packages from the working directory ---- */

/* Loads and checks a package module's file; a module with check errors stops `vo doc` (exit 65). */
static long doc_package_file(Str *path)
{
    long file = load_source(path);
    check_program((int)file, 0);
    if (diag_errors) vo_exit(finish_check(1));
    return file;
}

/* NAME as a package module or item (`money.format`, `money.format.cents`): prints it and returns
 * how many items were printed; -1 when NAME names no module of a listed package. */
long doc_package(Str *name)
{
    long dot = 0;
    while (dot < name->len && name->data[dot] != '.') dot++;
    if (dot == 0 || dot >= name->len) return -1;
    void *entry = pkg_for_doc(str_new(name->data, dot));
    if (!entry) return -1;
    Str *module = name, *item = 0;
    Str *path = pkg_doc_path(entry, str_new(name->data + dot + 1, name->len - dot - 1));
    if (!path) { /* MODULE.ITEM: split at the last dot */
        long last = name->len - 1;
        while (last > dot && name->data[last] != '.') last--;
        if (last == dot) return -1;
        module = str_new(name->data, last);
        item = str_new(name->data + last + 1, name->len - last - 1);
        path = pkg_doc_path(entry, str_new(name->data + dot + 1, last - dot - 1));
        if (!path) return -1;
    }
    return doc_file(doc_package_file(path), module, item);
}

/* The module's description: its first line, `# NAME.module: text` (or `# text`). */
static Str *doc_package_description(long file, Str *module)
{
    FileRec *f = file_get((int)file);
    char *text = f->text, *eol = text;
    while (eol - text < f->len && *eol != '\n') eol++;
    if (eol - text < 2 || text[0] != '#' || text[1] != ' ') return str_new(0, 0);
    char *from = text + 2;
    if (eol - from > module->len + 1 && mem_eq(from, module->data, module->len) && from[module->len] == ':')
        from += module->len + 1;
    while (from < eol && *from == ' ') from++;
    return str_new(from, eol - from);
}

/* Lists every module of every listed package after the standard ones; returns how many. */
long doc_package_list(void)
{
    pkg_load(rt_start_cwd());
    long n = 0;
    for (long i = 0; pkg_entries && i < pkg_entries->n; i++) {
        void *entry = pkg_for_doc(pkg_entry_name(vec_get(pkg_entries, i)));
        Vec *mods = pkg_doc_modules(entry);
        for (long k = 0; k < mods->n; k++) {
            Str *module = vec_get(mods, k);
            Str *rel = str_new(module->data + pkg_entry_name(entry)->len + 1,
                               module->len - pkg_entry_name(entry)->len - 1);
            long file = load_source(pkg_doc_path(entry, rel));
            doc_print_module(module, 0, doc_package_description(file, module));
            n++;
        }
    }
    return n;
}

/* Collects every package module and documented item name into doc_collect (for T0010). */
void doc_package_names(void)
{
    pkg_load(rt_start_cwd());
    for (long i = 0; pkg_entries && i < pkg_entries->n; i++) {
        void *entry = pkg_for_doc(pkg_entry_name(vec_get(pkg_entries, i)));
        Vec *mods = pkg_doc_modules(entry);
        for (long k = 0; k < mods->n; k++) {
            Str *module = vec_get(mods, k);
            vec_push(doc_collect, module);
            Str *rel = str_new(module->data + pkg_entry_name(entry)->len + 1,
                               module->len - pkg_entry_name(entry)->len - 1);
            doc_file(doc_package_file(pkg_doc_path(entry, rel)), module, 0);
        }
    }
}

/* ---- builtins (the reference's table) ---- */

/* The first `| ` row of the reference's Builtins table after its header and separator rows. */
/* The first row of the first builtin table at or after p (a `| Builtin | Signature | Notes |` header),
 * or 0. */
static char *doc_table_from(char *p)
{
    for (; p && *p; p = doc_next_line(p))
        if (doc_starts(p, "| Builtin | Signature | Notes |")) return doc_next_line(doc_next_line(p));
    return 0;
}

/* spec 023: every builtin table of the reference, in order (the main one under "## Builtins", and the
 * others such as the functions-as-values table), so every named builtin is documented. */
char *doc_builtin_rows(void)
{
    return doc_table_from((char *)ref_md);
}

/* The next builtin row after row: the next line of the table, or the first row of the next table. */
char *doc_next_builtin_row(char *row)
{
    char *p = doc_next_line(row);
    return p && *p == '|' ? p : doc_table_from(p);
}

char *doc_next_line(char *p)
{
    while (*p)
        if (*p++ == '\n') break;
    return p;
}

long doc_starts(char *p, char *prefix)
{
    for (; *prefix; p++, prefix++)
        if (*p != *prefix) return 0;
    return 1;
}

/* The index-th cell of a table row, trimmed, with `\|` unescaped; the signature cell (1) also
 * without its backquotes. */
Str *doc_cell(char *row, long index)
{
    char *p = row;
    long cell = -1; /* cells start after each unescaped `|` */
    for (;;) {
        int c = (unsigned char)*p;
        if (!c || c == '\n') return str_new(0, 0);
        if (c == '\\') { /* `\|` */
            p += 2;
            continue;
        }
        if (c == '|' && ++cell == index) break;
        p++;
    }
    p++;
    while (*p == ' ') p++; /* skip leading spaces */
    SB *sb = sb_new();
    for (;;) { /* copy to the next unescaped `|` */
        int c = (unsigned char)*p;
        if (!c || c == '\n' || c == '|') break;
        if (c == '\\' && p[1] == '|') { /* `\|` is `|` */
            p++;
            c = '|';
        }
        sb_byte(sb, c);
        p++;
    }
    char *s = sb->ptr; /* trim trailing spaces, then (signature) the backquotes */
    long n = sb->len;
    while (n && s[n - 1] == ' ') n--;
    if (index == 1 && n >= 2 && s[0] == '`' && s[n - 1] == '`') {
        s++;
        n -= 2;
    }
    return str_new(s, n);
}

/* 1 when name is one of the ", "-separated names of a builtin row ("upper, lower"). */
long doc_names_has(Str *names, Str *name)
{
    char *p = names->data, *end = names->data + names->len;
    for (;;) {
        char *q = p; /* the name's end: the next "," or the end */
        while (q < end && *q != ',') q++;
        if (q - p == name->len) {
            long i = 0;
            while (i < name->len && p[i] == name->data[i]) i++;
            if (i == name->len) return 1;
        }
        p = q + 2; /* past ", " */
        if (p >= end) return 0;
    }
}

/* Prints every builtin row (name 0) or the one with this name; returns how many. */
long doc_builtins(Str *name)
{
    long printed = 0;
    for (char *row = doc_builtin_rows(); row && *row == '|'; row = doc_next_builtin_row(row)) {
        Str *names = doc_cell(row, 0);
        if (name && !doc_names_has(names, name)) continue;
        if (doc_collect) { /* collecting names for a suggestion */
            vec_push(doc_collect, names);
            continue;
        }
        Str *sig = doc_cell(row, 1);
        Str *notes = doc_cell(row, 2);
        doc_print_builtin(names, sig, notes);
        printed++;
    }
    return printed;
}

/* spec 023: the fields of a builtin's doc record, from "module" on. */
void doc_builtin_fields(SB *sb, Str *names, Str *signature, Str *notes)
{
    sb_cstr(sb, "\"module\":");
    json_str_into(sb, str_from_cstr("builtins"));
    sb_cstr(sb, J_NAME);
    json_str_into(sb, names);
    sb_cstr(sb, J_ITEM);
    sb_cstr(sb, "builtin");
    sb_cstr(sb, J_SIG);
    json_str_into(sb, signature);
    sb_cstr(sb, J_DESC);
    json_str_into(sb, notes);
}

void doc_print_builtin(Str *names, Str *signature, Str *notes)
{
    SB *sb = sb_new();
    if (opt_json) {
        sb_cstr(sb, "{\"v\":1,\"kind\":\"doc\",");
        doc_builtin_fields(sb, names, signature, notes);
        sb_cstr(sb, J_CLOSE);
    } else { /* NAMES SIGNATURE, then the notes indented */
        sb_str(sb, names);
        sb_byte(sb, ' ');
        sb_str(sb, signature);
        sb_byte(sb, '\n');
        if (notes->len) {
            sb_cstr(sb, "    ");
            sb_str(sb, notes);
            sb_byte(sb, '\n');
        }
    }
    doc_out(sb);
}

/* ---- the module list ---- */

/* Each standard module with the description from its first line (`# std.json: ...`). */
void doc_module_list(void)
{
    for (char *const *m = doc_modules; *m; m++) {
        SB *sb = sb_new(); /* the file's first line after "# std.MODULE: " */
        sb_cstr(sb, "std/");
        sb_cstr(sb, *m);
        sb_cstr(sb, ".vo");
        long file = doc_std_file(sb_finish(sb));
        if (file < 0) continue;
        FileRec *f = file_get((int)file);
        char *text = f->text, *eol = text;
        while (eol - text < f->len && *eol != '\n') eol++;
        char *from = text + cstr_len(*m) + 8; /* skip "# std." + name + ": " */
        Str *desc = from < eol ? str_new(from, eol - from) : str_new(0, 0);
        SB *nb = sb_new();
        sb_cstr(nb, "std.");
        sb_cstr(nb, *m);
        doc_print_module(sb_finish(nb), 0, desc);
    }
}

void doc_print_module(Str *name, void *unused, Str *description)
{
    (void)unused;
    SB *sb = sb_new();
    if (opt_json) {
        sb_cstr(sb, J_HEAD);
        json_str_into(sb, name);
        sb_cstr(sb, J_NAME);
        json_str_into(sb, name);
        sb_cstr(sb, J_ITEM);
        sb_cstr(sb, "module");
        sb_cstr(sb, J_SIG);
        json_str_into(sb, name);
        sb_cstr(sb, J_DESC);
        json_str_into(sb, description);
        sb_cstr(sb, J_CLOSE);
    } else {
        sb_cstr(sb, "  ");
        sb_str(sb, name);
        sb_byte(sb, ' ');
        sb_str(sb, description);
        sb_byte(sb, '\n');
    }
    doc_out(sb);
}

/* ---- the command ---- */

static int doc_of_program; /* vo doc ENTRY.vo MODULE[.ITEM]: the manifest was looked up from ENTRY */

/* T0010 doc_not_found, exit 64, with the closest documented name when one is within two edits. */
void doc_not_found(Str *name)
{
    Vec *names = vec_new(); /* every documented name */
    doc_collect = names;
    doc_builtins(0);
    for (char *const *m = doc_modules; *m; m++) {
        doc_module(*m, 0);
        Str *prefix = str_from_cstr("std.");
        vec_push(names, str_concat(prefix, str_from_cstr(*m)));
    }
    doc_package_names();
    Str *best = 0; /* the closest: distance below 3, first wins */
    long dist = 3;
    for (long i = 0; i < names->n; i++) {
        Str *cand = vec_get(names, i);
        long d = name_distance(cand, name);
        if (d >= dist) continue;
        dist = d;
        best = cand;
    }
    Str *m = msg("Nothing is documented as `$1`; `vo doc` lists the builtins and modules.", name, 0, 0);
    if (dist != 3) m = msg("$1 Did you mean `$2`?", m, best, 0);
    /* a package's name, and no manifest from here up: say where packages come from */
    long dot = 0;
    while (dot < name->len && name->data[dot] != '.') dot++;
    if (pkg_manifest < 0 && dot > 0 && dot < name->len && !(dot == 3 && mem_eq(name->data, "std", 3)))
        m = doc_of_program ? msg("$1 No `vo.packages` is in the program's directory or above it.", m, 0, 0)
                           : msg("$1 No `vo.packages` is in this directory or above it: for a package of a "
                                 "program, run `vo doc ENTRY.vo $2`.", m, name, 0);
    toolchain_error((int)opt_json, (int)report_fd, "T0010", m, 0);
    vo_exit(EXIT_USAGE);
}

void doc_summary(long items)
{
    if (!opt_json) return;
    SB *sb = sb_new();
    sb_cstr(sb, ",\"items\":");
    int_to_dec(sb, items);
    Str *extra = sb_finish(sb);
    summary_emit((int)opt_json, (int)report_fd, cmd_name(), 0, extra);
}

/* `vo doc [--json] [NAME]` (contracts/cli.md). */
static Str *doc_module_of(long file); /* below, with the hover records */

/* spec 023: vo doc ENTRY.vo NAME: the item NAME of the program (any of its files, exported or not),
 * printed as library items are; T0010 with the nearest name when it has none. */
static int doc_program(char *entry, Str *name)
{
    q_load(entry);
    Vec *names = vec_new();
    for (long id = 0; id < file_count; id++) {
        FileRec *f = file_get((int)id);
        if (f->std || !f->ast) continue;
        Vec *items = f->ast->a.v;
        for (long i = 0; i < items->n; i++) {
            Node *it = vec_get(items, i);
            if (it->kind != N_FN && it->kind != N_RECORD && it->kind != N_VARIANT && it->kind != N_EFFECTS &&
            it->kind != N_CONST)
            continue;
            if (!str_eq(it->a.n->a.s, name)) {
                vec_push(names, it->a.n->a.s);
                continue;
            }
            Str *found[2];
            doc_comments(id, items, i, found);
            doc_print_item(doc_module_of(id), it, found[0], found[1], 1);
            doc_summary(1);
            return 0;
        }
    }
    Str *best = 0; /* the closest name, distance below 3 */
    long dist = 3;
    for (long i = 0; i < names->n; i++) {
        long d = name_distance(vec_get(names, i), name);
        if (d >= dist) continue;
        dist = d;
        best = vec_get(names, i);
    }
    Str *m = msg("Nothing is documented as `$1` in $2.", name, str_from_cstr(entry), 0);
    if (best) m = msg("$1 Did you mean `$2`?", m, best, 0);
    toolchain_error((int)opt_json, (int)report_fd, "T0010", m, 0);
    vo_exit(EXIT_USAGE);
    return 0;
}

int cmd_doc(void)
{
    if (!pos_n) { /* no NAME: builtins, then modules */
        if (!opt_json) out_cstr(1, "builtins:\n");
        long n = doc_builtins(0);
        if (!opt_json) out_cstr(1, "modules:\n");
        doc_module_list();
        long p = doc_package_list(); /* then the nearest manifest's package modules */
        doc_summary(n + 5 + p);
        return 0;
    }
    if (pos_n == 2) { /* spec 023: vo doc ENTRY.vo NAME, an item of the program */
        char *entry = ((char **)pos_args)[0];
        long n = cstr_len(entry);
        if (n > 3 && entry[n - 3] == '.' && entry[n - 2] == 'v' && entry[n - 1] == 'o') {
            if (cstr_index_doc(((char **)pos_args)[1], '.') < 0)
                return doc_program(entry, str_from_cstr(((char **)pos_args)[1]));
            long slash = n; /* the manifest is looked up from the entry's directory, as a check of it does */
            while (slash > 0 && entry[slash - 1] != '/') slash--;
            Str *dir = rt_resolve(slash ? str_new(entry, slash) : str_from_cstr("."));
            if (dir) pkg_load(dir);
            doc_of_program = 1; /* a library name, the packages those of ENTRY's manifest */
        }
    }
    if (pos_n != 1 && !doc_of_program)
        usage_error(str_from_cstr("`doc` takes one name (`vo doc std.json`, `vo doc std.json.parse_json`) or a "
                                  "program and a name (`vo doc main.vo NAME`)."));
    char *name = ((char **)pos_args)[doc_of_program];
    Str *written = str_from_cstr(name); /* NAME as written, for the message */
    if (doc_starts(name, "std.")) { /* std.MODULE[.ITEM] */
        char *module = name + 4;
        long dot = cstr_index_doc(module, '.');
        if (dot >= 0) { /* split at the dot: module word, item name */
            module[dot] = 0;
            if (doc_module(module, str_from_cstr(module + dot + 1)) > 0) {
                doc_summary(1);
                return 0;
            }
        } else { /* a module */
            long n = doc_module(module, 0);
            if (n > 0) {
                doc_summary(n);
                return 0;
            }
        }
    } else if (cstr_index_doc(name, '.') >= 0) { /* a package module or item */
        long n = doc_package(written);
        if (n > 0) {
            doc_summary(n);
            return 0;
        }
    } else if (doc_builtins(str_from_cstr(name)) > 0) { /* a builtin */
        doc_summary(1);
        return 0;
    }
    doc_not_found(written);
    return 0;
}

long cstr_index_doc(char *s, int c)
{
    for (char *p = s; *p; p++)
        if ((unsigned char)*p == c) return p - s;
    return -1;
}

/* ---- spec 023: the doc record of a name (vo query type-at, vo doc ENTRY NAME) ---- */

long doc_entry_file = -1;

/* The module of a file: std.x for std/x.vo; else the path relative to the entry's directory, without
 * .vo, with / as . (geo, util.text, main). */
static Str *doc_module_of(long file)
{
    FileRec *f = file_get((int)file);
    Str *p = f->path;
    Str *pkg = f->std ? 0 : pkg_relpath(p); /* spec 058: "@units/sizes.vo" is the module units.sizes */
    if (pkg) p = str_new(pkg->data + 1, pkg->len - 1);
    long from = 0, to = p->len;
    if (to > 3 && mem_eq(p->data + to - 3, ".vo", 3)) to -= 3;
    if (!f->std && !pkg && doc_entry_file >= 0) { /* strip the entry's directory */
        Str *e = file_get((int)doc_entry_file)->path;
        long slash = e->len;
        while (slash > 0 && e->data[slash - 1] != '/') slash--;
        if (slash && slash <= p->len && mem_eq(p->data, e->data, slash)) from = slash;
    }
    SB *sb = sb_new();
    for (long i = from; i < to; i++) sb_byte(sb, p->data[i] == '/' ? '.' : p->data[i]);
    return sb_finish(sb);
}

/* Spec 058: a module's name as `vo doc` writes it (std.json, geo) and its description (the first comment
 * line of its file, without a leading `NAME:`), for hover on a module name. */
Str *doc_module_name(long file)
{
    return doc_module_of(file);
}

Str *doc_module_line(long file)
{
    return doc_package_description(file, doc_module_of(file));
}

/* Writes the fields of the doc record of what (key_a, key_b) of the reference log names (an item, a
 * field or case, a builtin with a row) into sb and returns 1, with its signature and description (0
 * when none) in *sig and *desc; returns 0 for anything else (locals, parameters, type parameters). */
int doc_record_for(SB *sb, long key_a, long key_b, Str **sig, Str **desc)
{
    *sig = 0;
    *desc = 0;
    if (!key_a) { /* a builtin by id: its row of the reference's table */
        const char *name = builtin_name_of(key_b);
        if (!name) return 0;
        Str *n = str_from_cstr((char *)name);
        for (char *row = doc_builtin_rows(); row && *row == '|'; row = doc_next_builtin_row(row)) {
            Str *names = doc_cell(row, 0);
            if (!doc_names_has(names, n)) continue;
            Str *s = doc_cell(row, 1), *notes = doc_cell(row, 2);
            doc_builtin_fields(sb, names, s, notes);
            SB *full = sb_new();
            sb_str(full, names);
            sb_byte(full, ' ');
            sb_str(full, s);
            *sig = sb_finish(full);
            *desc = notes->len ? notes : 0;
            return 1;
        }
        return 0;
    }
    Node *decl = (Node *)key_a;
    if (decl->kind != N_FN && decl->kind != N_RECORD && decl->kind != N_VARIANT && decl->kind != N_EFFECTS &&
        decl->kind != N_CONST)
        return 0; /* a local */
    long file = (long)decl->file;
    Str *module = doc_module_of(file);
    Str *found[2];
    if (key_b < 0) { /* the item itself (-2: a record literal) */
        Vec *items = file_get((int)file)->ast->a.v;
        long at = -1;
        for (long i = 0; i < items->n && at < 0; i++)
            if (vec_get(items, i) == decl) at = i;
        if (at < 0) return 0;
        doc_comments(file, items, at, found);
        doc_item_fields(sb, module, decl, found[0], found[1]);
        SB *s = sb_new();
        doc_signature(s, decl);
        *sig = sb_finish(s);
        *desc = found[0];
        return 1;
    }
    if (decl->kind == N_FN || decl->kind == N_EFFECTS || decl->kind == N_CONST) return 0;
    Vec *members = decl->b.v; /* a field or case: the key_b-th member, comments not counted */
    long at = -1;
    for (long i = 0, k = 0; i < members->n && at < 0; i++) {
        if (((Node *)vec_get(members, i))->kind == N_COMMENT) continue;
        if (k++ == key_b) at = i;
    }
    if (at < 0) return 0;
    Node *m = vec_get(members, at);
    doc_comments(file, members, at, found);
    int record = decl->kind == N_RECORD;
    SB *s = sb_new(); /* x: float / circle(float) / none */
    sb_str(s, m->a.n->a.s);
    if (m->b.n) {
        sb_cstr(s, record ? ": " : "(");
        ty_name_into(s, m->b.n->type);
        if (!record) sb_byte(s, ')');
    }
    *sig = sb_finish(s);
    *desc = found[0];
    sb_cstr(sb, "\"module\":");
    json_str_into(sb, module);
    sb_cstr(sb, J_NAME);
    json_str_into(sb, m->a.n->a.s);
    sb_cstr(sb, J_ITEM);
    sb_cstr(sb, record ? "field" : "case");
    sb_cstr(sb, "\",\"owner\":");
    json_str_into(sb, decl->a.n->a.s);
    sb_cstr(sb, ",\"signature\":");
    json_str_into(sb, *sig);
    doc_desc_json(sb, found[0], found[1]);
    return 1;
}
