/* Checked requirements (spec 064): the requirements file `vo.spec`, the table of its IDs, the links
 * from the program to them (`@spec` on functions and tests, holes with an ID), budgets, and the
 * status report of `vo spec status`.
 *
 * The file is found like `vo.effects`: in the entry file's directory or the nearest one above. A
 * line is a comment (`#` first), an entry (`ID sentence`) or the budget of the entry above it (four
 * spaces, then `pure` or `uses ...`); contracts/vo-spec.md. With no `vo.spec` nothing here runs. */
#include "vo.h"

#define SPEC_FILE "/vo.spec"
#define SPEC_MAX_BYTES (1 << 20)
#define SPEC_MAX_LINE 1024
#define STATX_SIZE 0x200
#define STATX_TYPE 0x1
#define STATX_SIZE_OFF 40 /* struct statx: stx_size */
#define STATX_MODE_OFF 28 /* struct statx: stx_mode (u16) */

static Vec *reqs;         /* SpecReq *, in the order of the file; 0 when the program has no vo.spec */
static Vec *reqs_sorted;  /* the same, by ID */
static long req_file_id = -1;
static long req_entry = -1; /* the entry file of the program vo.spec was read for */
static long req_unread; /* vo.spec is there but was not read (too large): its IDs are unknown, not undefined */

int req_active(void)
{
    return reqs != 0;
}

Vec *req_all(void)
{
    return reqs;
}

long req_file(void)
{
    return req_file_id;
}

/* The requirement with this ID, or 0. */
SpecReq *req_find(Str *id)
{
    static long last; /* the index found last: a program mostly names an ID again, or the next one */
    long lo = 0, hi = reqs_sorted ? reqs_sorted->n : 0;
    for (long i = last; i < hi && i <= last + 1; i++)
        if (str_eq(((SpecReq *)vec_get(reqs_sorted, i))->id, id)) return vec_get(reqs_sorted, last = i);
    while (lo < hi) {
        long mid = (lo + hi) / 2;
        SpecReq *r = vec_get(reqs_sorted, mid);
        int c = str_cmp(r->id, id);
        if (!c) {
            last = mid;
            return r;
        }
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return 0;
}

static Diag *spec_err(long start, long end, char *text)
{
    return diag_add("E0123", SEV_ERROR, (int)req_file_id, start, end, str_from_cstr(text));
}

/* One line [s, e) of vo.spec, already known not to be empty, a comment at column 1 or too long.
 * *prev is the entry on the line above (0 when that line was not an entry); *budgeted is 1 when the
 * line above was a budget. */
static void spec_line(char *text, long s, long e, SpecReq **prev, int *budgeted)
{
    SpecReq *above = *prev;
    int second = *budgeted;
    *prev = 0;
    *budgeted = 0;
    long a = s, b = e; /* the line without the spacing around it */
    if (b > a && text[b - 1] == '\r') b--;
    while (b > a && (text[b - 1] == ' ' || text[b - 1] == '\t')) b--;
    while (a < b && (text[a] == ' ' || text[a] == '\t')) a++;
    long t = a; /* the first token ends at t */
    while (t < b && text[t] != ' ' && text[t] != '\t') t++;
    long rest = t; /* what follows it */
    while (rest < b && (text[rest] == ' ' || text[rest] == '\t')) rest++;
    /* the line is written as it must be: nothing around it, one space after the first token */
    int exact = b == e && (rest == b || (rest == t + 1 && text[t] == ' '));
    int is_uses = t - a == 4 && mem_eq(text + a, "uses", 4), is_pure = t - a == 4 && mem_eq(text + a, "pure", 4);
    if (a == b) { /* only spacing */
        diag_add_fix(spec_err(s, e, "This line of vo.spec holds only spaces: leave it empty."), (int)req_file_id, s, e,
                     str_from_cstr(""));
        return;
    }
    if (text[a] == '#') { /* a comment that does not start the line */
        diag_add_fix(spec_err(s, e, "A comment in vo.spec starts its line: put `#` in the first column."), (int)req_file_id,
                     s, e, str_new(text + a, e - a));
        return;
    }
    for (long i = rest; i < b; i++) {
        int c = (unsigned char)text[i];
        if (c < 0x20 || c == 0x7f) {
            spec_err(i, i + 1, "A line of vo.spec holds no control character: write the text on one line, with spaces.");
            return;
        }
    }
    if (is_uses || is_pure) {
        if (is_pure && rest < b) {
            spec_err(a, t, "`pure` is a budget and stands alone on its line; `pure` and `uses` cannot be requirement IDs.");
            return;
        }
        if (is_uses && rest == b) {
            spec_err(a, t, "A budget names its effects: `uses net(\"api.example.com\")`, or `pure` for none.");
            return;
        }
        if (!above) {
            *budgeted = second;
            spec_err(a, b, second ? "A requirement has one budget line: this is a second one."
                                  : "A budget belongs to the requirement on the line right above it: there is none.");
            return;
        }
        *budgeted = 1;
        above->budget_line = s;
        if (!exact || a != s + 4 || !mem_eq(text + s, "    ", 4)) {
            SB *fixed = sb_new(); /* the line as it must be written */
            sb_cstr(fixed, "    ");
            sb_bytes(fixed, text + a, t - a);
            if (is_uses) {
                sb_byte(fixed, ' ');
                sb_bytes(fixed, text + rest, b - rest);
            }
            diag_add_fix(spec_err(s, e, "A budget line is four spaces, then `pure` or `uses` and its effects, with no other "
                                        "spacing around it."),
                         (int)req_file_id, s, e, sb_finish(fixed));
            return;
        }
        above->has_budget = 1;
        above->budget_start = a; /* `uses ...` or `pure` */
        above->budget_end = b;
        if (is_pure) above->budget = es_new(0);
        return;
    }
    Str *id = str_new(text + a, t - a);
    if (!spec_id_ok(id)) {
        diag_add("E0123", SEV_ERROR, (int)req_file_id, a, t,
                 msg("`$1` is not a requirement ID: use letters, digits, `-` and `_`, parts separated by `/` (`FR-003`, "
                     "`US1/AC2`).",
                     id, 0, 0));
        return;
    }
    if (rest == b) {
        spec_err(a, b, "A requirement is an ID, one space and a sentence: `FR-001 What must hold.`");
        return;
    }
    if (utf8_validate(text + rest, b - rest) >= 0) {
        spec_err(rest, b, "The sentence of a requirement is UTF-8 text.");
        return;
    }
    if (!exact || a != s) {
        SB *fixed = sb_new(); /* the line as it must be written */
        sb_str(fixed, id);
        sb_byte(fixed, ' ');
        sb_bytes(fixed, text + rest, b - rest);
        diag_add_fix(spec_err(s, e, "A requirement line is its ID, one space and its sentence, with no other spacing around "
                                    "them."),
                     (int)req_file_id, s, e, sb_finish(fixed));
    }
    SpecReq *r = alloc(sizeof(SpecReq));
    r->id = id;
    r->sentence = str_new(text + rest, b - rest);
    r->start = a;
    r->end = b;
    r->line_start = s;
    r->line_end = e;
    r->budget_line = -1;
    r->fns = vec_new();
    r->tests = vec_new();
    r->holes = vec_new();
    r->results = vec_new();
    vec_push(reqs, r);
    *prev = r;
}

/* Finds and reads the program's vo.spec (E0123, E0124). Called once per checked program, before
 * its files are checked. */
void req_load(int entry)
{
    Str *dir = rt_resolve(file_get(entry)->dir);
    if (!dir) dir = rt_start_cwd();
    Str *path;
    long size = 0, ups = 0;
    for (;;) {
        SB *sb = sb_new();
        sb_str(sb, dir);
        sb_cstr(sb, SPEC_FILE);
        path = sb_finish(sb);
        long stx[32]; /* struct statx: the size is known before the text is read */
        long r = vo_syscall5(SYS_statx, AT_FDCWD, (long)path->data, 0, STATX_TYPE | STATX_SIZE, (long)stx);
        if (r >= 0 && (*(uint16_t *)((char *)stx + STATX_MODE_OFF) & 0170000) == 0100000) {
            size = *(long *)((char *)stx + STATX_SIZE_OFF);
            break;
        }
        long k = dir->len; /* up one directory */
        if (!k) {
            reqs = 0;
            reqs_sorted = 0;
            req_file_id = -1;
            return;
        }
        do k--;
        while (dir->data[k] != '/' && k);
        dir = str_new(dir->data, k);
        ups++;
    }
    Str *found = path; /* where it is; reports name it as they name the entry file: beside it, or `../` above */
    SB *shown = sb_new();
    Str *beside = file_get(entry)->dir;
    if (beside) sb_str(shown, beside); /* (ends with its `/`) */
    for (long i = 0; i < ups; i++) sb_cstr(shown, "../");
    sb_cstr(shown, SPEC_FILE + 1);
    path = sb_finish(shown);
    long known = file_find(path);
    if (reqs && known >= 0 && known == req_file_id) return; /* the file of the program before this one: read already */
    reqs = vec_new();
    reqs_sorted = vec_new();
    char *text = "";
    long len = size > SPEC_MAX_BYTES ? -1 : read_whole_file(found->data, &text);
    if (len > SPEC_MAX_BYTES) len = -1; /* (an editor's copy can be larger than the file) */
    req_file_id = file_add(path, len < 0 ? "" : text, len < 0 ? 0 : len);
    req_unread = len < 0;
    if (len < 0) {
        spec_err(0, 0, "vo.spec is larger than 1 MiB or cannot be read: nothing of it is used.");
        return;
    }
    req_entry = entry;
    SpecReq *prev = 0;
    int budgeted = 0;
    for (long s = 0; s < len;) {
        long e = s;
        while (e < len && text[e] != '\n') e++;
        if (e - s > SPEC_MAX_LINE) {
            spec_err(s, s + SPEC_MAX_LINE, "A line of vo.spec is at most 1,024 bytes.");
            prev = 0;
            budgeted = 0;
        } else if (s == e || text[s] == '#') {
            prev = 0;
            budgeted = 0;
        } else {
            spec_line(text, s, e, &prev, &budgeted);
        }
        s = e + 1;
    }
    /* the index by ID (a stable sort: of two equal IDs the first in the file comes first), then
       E0124 for an ID defined again; that definition is dropped */
    long n = reqs->n;
    int in_order = 1; /* a file written in ID order (the usual one) needs no sort */
    for (long i = 1; in_order && i < n; i++)
        in_order = str_cmp(((SpecReq *)vec_get(reqs, i - 1))->id, ((SpecReq *)vec_get(reqs, i))->id) <= 0;
    W *from = reqs->data, *to = 0;
    if (!in_order) {
        from = alloc((n + 1) * 8);
        to = alloc((n + 1) * 8);
        for (long i = 0; i < n; i++) from[i] = reqs->data[i];
    }
    for (long width = 1; !in_order && width < n; width *= 2) {
        for (long lo = 0; lo < n; lo += 2 * width) {
            long mid = lo + width < n ? lo + width : n, hi = lo + 2 * width < n ? lo + 2 * width : n;
            long i = lo, j = mid, k = lo;
            while (i < mid && j < hi)
                to[k++] = str_cmp(((SpecReq *)from[j].p)->id, ((SpecReq *)from[i].p)->id) < 0 ? from[j++] : from[i++];
            while (i < mid) to[k++] = from[i++];
            while (j < hi) to[k++] = from[j++];
        }
        W *swap = from;
        from = to;
        to = swap;
    }
    int repeated = 0;
    for (long i = 0; i < n; i++) {
        SpecReq *r = from[i].p, *first = reqs_sorted->n ? vec_get(reqs_sorted, reqs_sorted->n - 1) : 0;
        if (!first || !str_eq(first->id, r->id)) {
            vec_push(reqs_sorted, r);
            continue;
        }
        Diag *d = diag_add("E0124", SEV_ERROR, (int)req_file_id, r->start, r->start + r->id->len,
                           msg("`$1` is defined twice in vo.spec: a requirement has one line.", r->id, 0, 0));
        diag_add_related(d, (int)req_file_id, first->start, first->start + r->id->len,
                         msg("`$1` is first defined here.", r->id, 0, 0));
        r->id = 0;
        repeated = 1;
    }
    if (repeated) { /* out of the file-order list too */
        Vec *kept = vec_new();
        for (long i = 0; i < n; i++)
            if (((SpecReq *)vec_get(reqs, i))->id) vec_push(kept, vec_get(reqs, i));
        reqs = kept;
    }
}

/* 1 when the file is the program's own: not the standard library's and not a package's. */
int req_own_file(int file)
{
    FileRec *f = file_get(file);
    return !f->std && !pkg_relpath(f->path);
}

/* The digits of an ID, in order. */
static Str *id_digits(Str *id)
{
    SB *sb = sb_new();
    for (long i = 0; i < id->len; i++)
        if ((unsigned)(id->data[i] - '0') < 10) sb_byte(sb, (unsigned char)id->data[i]);
    return sb_finish(sb);
}

/* An ID in `@spec` or `todo` (a string literal node) that vo.spec does not define: E0125. The fix is
 * the closest ID when exactly one is within two edits and it has the same digits: `FR-003` for
 * `FR-001` is another requirement, not a typo, and a fix there would link the wrong one. */
void req_check_id(Node *id)
{
    if (!reqs || req_unread || !req_own_file((int)id->file) || req_find(id->a.s)) return;
    Str *want = id->a.s;
    SpecReq *best = 0;
    long best_d = 3, ties = 0;
    /* ponytail: every ID is compared; index IDs by length if a program has many thousands of unknown ones */
    for (long i = 0; i < reqs->n; i++) {
        SpecReq *r = vec_get(reqs, i);
        long d = levenshtein(r->id->data, r->id->len, want->data, want->len, 2);
        if (d < best_d) {
            best = r;
            best_d = d;
            ties = 1;
        } else if (d == best_d) {
            ties++;
        }
    }
    int fix = best && ties == 1 && str_eq(id_digits(best->id), id_digits(want));
    Diag *d = diag_add("E0125", SEV_ERROR, (int)id->file, id->start, id->end,
                       msg(fix ? "`vo.spec` defines no `$1`."
                               : "`vo.spec` defines no `$1`. Add the requirement to vo.spec or correct the ID.",
                           want, 0, 0));
    if (fix) diag_add_fix(d, (int)id->file, (long)id->start + 1, (long)id->end - 1, best->id);
}

/* ---- links: what in the program names which requirement ---- */

static Vec *holes; /* SpecHole *, every `todo` of the program's own files, in the order they were checked */

void req_program_begin(void)
{
    holes = vec_new();
}

Vec *req_holes(void)
{
    return holes;
}

/* A checked `todo` call; desc is its description argument. */
void req_hole(Node *call, Str *id, Node *desc, Str *type)
{
    if (!holes || !req_own_file((int)call->file)) return;
    for (long i = 0; i < holes->n; i++) /* (a generic function is checked once per use) */
        if (((SpecHole *)vec_get(holes, i))->call == call) return;
    SpecHole *h = alloc(sizeof(SpecHole));
    h->call = call;
    h->id = id;
    h->desc = desc->kind == N_STR ? desc->a.s : src_text(desc);
    h->type = type;
    h->item = ck_item;
    h->item_name = ck_item ? (ck_item->kind == N_FN ? ck_item->a.n->a.s : ck_item->a.s) : 0;
    vec_push(holes, h);
}

/* The `@spec` IDs of the annotations right above items[index] (str), each once, as written. */
Vec *spec_ids_above(Vec *items, long index)
{
    Vec *ids = vec_new();
    long a = index;
    while (a > 0 && ((Node *)vec_get(items, a - 1))->kind == N_ANNOTATION) a--;
    for (; a < index; a++) {
        Node *an = vec_get(items, a);
        if (!str_eq_cstr(an->a.n->a.s, "spec")) continue;
        for (long k = 0; k < an->b.v->n; k++) {
            Str *id = ((Node *)vec_get(an->b.v, k))->a.s;
            int dup = 0;
            for (long m = 0; m < ids->n; m++) dup |= str_eq(vec_get(ids, m), id);
            if (!dup) vec_push(ids, id);
        }
    }
    return ids;
}

static SpecReq *req_new(Str *id)
{
    SpecReq *r = alloc(sizeof(SpecReq));
    r->id = id;
    r->budget_line = -1;
    r->fns = vec_new();
    r->tests = vec_new();
    r->holes = vec_new();
    r->results = vec_new();
    return r;
}

/* The requirement an ID links to: the defined one; or, with no vo.spec, one made for the ID and
 * kept in `named`, sorted by bytes. 0 for an ID vo.spec does not define (E0125 was reported). */
static SpecReq *link_target(Vec *named, Str *id)
{
    if (reqs) return req_find(id);
    long at = 0;
    for (; at < named->n; at++) {
        int c = str_cmp(((SpecReq *)vec_get(named, at))->id, id);
        if (!c) return vec_get(named, at);
        if (c > 0) break;
    }
    SpecReq *r = req_new(id);
    vec_push(named, r);
    for (long j = named->n - 1; j > at; j--) named->data[j] = named->data[j - 1];
    named->data[at].p = r;
    return r;
}

/* The links of the checked program (its own files): for each requirement its annotated functions,
 * its tests and properties, and the holes that name it, each in source order. With a vo.spec: the
 * defined requirements in the order of the file; without one: the IDs something names, sorted. */
Vec *req_links(Vec *files)
{
    Vec *out = reqs ? reqs : vec_new();
    for (long i = 0; reqs && i < reqs->n; i++) {
        SpecReq *r = vec_get(reqs, i); /* (its lists are its own: emptied, not made again) */
        r->fns->n = r->tests->n = r->holes->n = r->results->n = 0;
        r->effects = 0;
    }
    for (long f = 0; f < files->n; f++) {
        int id = (int)(long)vec_get(files, f);
        if (!req_own_file(id) || !file_get(id)->ast) continue;
        Vec *items = file_get(id)->ast->a.v;
        for (long i = 0; i < items->n; i++) {
            Node *it = vec_get(items, i);
            if (it->kind != N_FN && it->kind != N_TEST) continue;
            Vec *ids = spec_ids_above(items, i);
            for (long k = 0; k < ids->n; k++) {
                SpecReq *r = link_target(out, vec_get(ids, k));
                if (!r) continue;
                vec_push(it->kind == N_FN ? r->fns : r->tests, it);
                if (it->kind == N_TEST) vec_push(r->results, 0);
            }
        }
    }
    for (long i = 0; holes && i < holes->n; i++) {
        SpecHole *h = vec_get(holes, i);
        SpecReq *r = h->id ? link_target(out, h->id) : 0;
        if (r) vec_push(r->holes, h);
    }
    return out;
}

/* ---- budgets ---- */

/* `pure`, or `uses` and the effects. */
static Str *uses_text(EffSet *set)
{
    SB *sb = sb_new();
    rec_uses_text(sb, set);
    return str_new(sb->ptr + 1, sb->len - 1); /* without the leading space */
}

/* Called at the end of checking `file`: when it is the entry file, each `uses` budget is read as
 * the same text after a function's `)` would be in that file: its constants, effect sets and
 * imports (E0506 and E0509 point into vo.spec). */
void req_budgets(int file)
{
    if (!reqs || file != req_entry) return;
    for (long i = 0; i < reqs->n; i++) {
        SpecReq *r = vec_get(reqs, i);
        if (!r->has_budget) continue;
        if (!r->budget) {
            diag_mute++;
            Node *uses = parse_uses_only((int)req_file_id, lex_range((int)req_file_id, r->budget_start, r->budget_end), (int)req_entry);
            diag_mute--;
            long errors = diag_errors;
            EffSet *set = uses ? fx_build_set(uses, 0) : 0;
            if (!uses)
                spec_err(r->budget_start, r->budget_end,
                         "This budget cannot be read: after `uses` come effects as after a function's `)`, such as "
                         "`net(\"api.example.com\"), console`.");
            else if (set->evars && set->evars->n)
                spec_err(r->budget_start, r->budget_end, "A budget cannot name an effect parameter.");
            else if (diag_errors == errors)
                r->budget = set;
            if (!r->budget) {
                r->has_budget = 0;
                continue;
            }
        }
        r->budget_text = uses_text(r->budget);
    }
}

/* Spec 162: a budget holds for what is passed in as well. A limit says that the effect parameter `index` of
 * `fn` must stay inside r's budget, because `from`, annotated with r, is given its effects. */
typedef struct Limit {
    Node *fn;
    long index;
    SpecReq *r;
    Node *from;
} Limit;

static void limit_add(Vec *limits, Node *fn, long index, SpecReq *r, Node *from)
{
    for (long i = 0; i < limits->n; i++) {
        Limit *l = vec_get(limits, i);
        if (l->fn == fn && l->index == index && l->r == r) return;
    }
    Limit *l = alloc(sizeof(Limit));
    *l = (Limit){fn, index, r, from};
    vec_push(limits, l);
}

/* E0514 at each call outside the tests that gives a budgeted function, straight or through others, an effect
 * the budget does not cover. ponytail: a generic function used as a value (`let f = client;`) is not followed. */
static void review_passed(void)
{
    Vec *passes = fx_passes(), *limits = vec_new();
    if (!passes || !passes->n) return;
    for (long i = 0; i < reqs->n; i++) {
        SpecReq *r = vec_get(reqs, i);
        for (long k = 0; r->budget && k < r->fns->n; k++) {
            Node *fn = vec_get(r->fns, k);
            Vec *tps = ty_tparams_of(fn);
            for (long t = 0; tps && t < tps->n; t++)
                if (((Node *)vec_get(tps, t))->b.i == TPC_EFFECTS) limit_add(limits, fn, t, r, fn);
        }
    }
    for (long n = -1; n != limits->n;) { /* until nothing is added: a caller's own parameter passed on */
        n = limits->n;
        for (long i = 0; i < passes->n; i++) {
            W *p = vec_get(passes, i);
            for (long k = 0; k < limits->n; k++) {
                Limit *l = vec_get(limits, k);
                if (l->fn != p[1].n) continue;
                Type *t = vec_get(p[2].v, l->index);
                if (!t || t->kind != TY_EFFSET) continue;
                for (long e = 0; e < es_evar_count(t->decl.es); e++) {
                    Type *ev = vec_get(t->decl.es->evars, e);
                    limit_add(limits, ev->decl.n, ev->a.i, l->r, l->from);
                }
            }
        }
    }
    for (long i = 0; i < passes->n; i++) {
        W *p = vec_get(passes, i);
        for (long k = 0; k < limits->n; k++) {
            Limit *l = vec_get(limits, k);
            if (l->fn != p[1].n) continue;
            Type *t = vec_get(p[2].v, l->index);
            if (!t || t->kind != TY_EFFSET) continue;
            EffSet *given = es_union(es_new(0), t->decl.es);
            given->evars = 0;
            EffSet *outside = es_missing(l->r->budget, given);
            if (es_is_empty(outside)) continue;
            SB *m = sb_new();
            sb_str(m, msg("This call gives `$1` $2, outside the budget of $3 (`", l->fn->a.n->a.s, fx_render(outside), l->r->id));
            sb_str(m, l->r->budget_text);
            sb_cstr(m, "`).");
            Diag *d = diag_add("E0514", SEV_ERROR, (int)p[0].n->file, p[0].n->start, p[0].n->end, sb_finish(m));
            Node *name = l->from->a.n;
            diag_add_related(d, (int)l->from->file, name->start, name->end,
                             msg("`$1` is annotated with $2, and runs what it is given.", name->a.s, l->r->id, 0));
        }
    }
}

/* After a clean check (`vo check`, `vo build`, `vo spec status`): E0514 for each function annotated
 * with a budgeted requirement whose effects, its effect parameters left out, the budget does not
 * cover, and for each call that passes such an effect in. Also gives each requirement the effects its functions use, for the status report. */
void req_review(Vec *files)
{
    if (!reqs) return;
    req_links(files);
    for (long i = 0; i < reqs->n; i++) {
        SpecReq *r = vec_get(reqs, i);
        for (long k = 0; k < r->fns->n; k++) {
            Node *item = vec_get(r->fns, k);
            Fx *fx = item_fx(item);
            EffSet *set = es_new(0);
            if (fx && fx->declared) set = es_union(set, fx->declared);
            set->evars = 0;
            r->effects = r->effects ? es_union(r->effects, set) : set;
            if (!r->budget) continue;
            EffSet *outside = es_missing(r->budget, set);
            if (es_is_empty(outside)) continue;
            Str *name = item->a.n->a.s;
            SB *m = sb_new();
            sb_byte(m, '`');
            sb_str(m, name);
            sb_cstr(m, "` is outside the budget of ");
            sb_str(m, r->id);
            sb_cstr(m, " (`");
            sb_str(m, r->budget_text);
            sb_cstr(m, "`): it also uses ");
            sb_str(m, fx_render(outside));
            sb_byte(m, '.');
            Diag *d = diag_add("E0514", SEV_ERROR, (int)item->file, item->a.n->start, item->a.n->end, sb_finish(m));
            rec_via(d, 0, rec_entry_of(item), r->budget);
        }
    }
    review_passed();
    for (long i = 0; i < reqs->n; i++) {
        SpecReq *r = vec_get(reqs, i);
        r->effects_text = r->effects ? uses_text(r->effects) : 0;
    }
}

/* ---- `vo spec status` ---- */

enum { RS_OPEN, RS_FAILING, RS_UNPROVEN, RS_PROVEN, RS_NONE };
static const char *const state_words[] = {"open", "failing", "unproven", "proven"};
static const char *const state_padded[] = {"open     ", "failing  ", "unproven ", "proven   "};
static const char *const result_words[] = {"pass", "fail", "error", "timeout"};
static const char *const result_upper[] = {"PASS ", "FAIL ", "ERROR ", "TIMEOUT "};

/* 1 when id is `of` or extends it by `/` parts. */
static int id_under(Str *id, Str *of)
{
    if (str_eq(id, of)) return 1;
    return id->len > of->len && id->data[of->len] == '/' && mem_eq(id->data, of->data, of->len);
}

/* Before the tests run: the links, each requirement's parent, and which requirements are shown
 * (all, or `only` and its descendants). T0015 with no vo.spec, T0011 for an ID it does not define.
 * Everything the report needs that allocates is made here: the tests run on heaps of their own. */
void req_status_begin(Str *only)
{
    if (!reqs) {
        toolchain_error((int)opt_json, (int)report_fd, "T0015",
                        str_from_cstr("This program has no vo.spec: create `vo.spec` beside the entry file with one line "
                                      "per requirement, `ID sentence`."),
                        0);
        vo_exit(EXIT_NOINPUT);
    }
    if (only && !req_find(only)) {
        Vec *ids = vec_new();
        for (long i = 0; i < reqs->n; i++) vec_push(ids, ((SpecReq *)vec_get(reqs, i))->id);
        toolchain_error((int)opt_json, (int)report_fd, "T0011",
                        msg("`vo.spec` defines no `$1`.$2", only, closest_note(ids, only), 0), 0);
        vo_exit(EXIT_NOINPUT);
    }
    req_links(ld_files());
    for (long i = 0; i < reqs->n; i++) {
        SpecReq *r = vec_get(reqs, i);
        r->shown = !only || id_under(r->id, only);
        r->parent = 0;
        for (long k = r->id->len - 1; k > 0 && !r->parent; k--) /* the longest defined prefix */
            if (r->id->data[k] == '/') r->parent = req_find(str_new(r->id->data, k));
    }
}

/* ponytail: both scan every requirement's tests for each test; index tests by item if a program
 * has many thousands of annotated tests. */
int req_test_shown(Node *test)
{
    for (long i = 0; i < reqs->n; i++) {
        SpecReq *r = vec_get(reqs, i);
        if (!r->shown) continue;
        for (long k = 0; k < r->tests->n; k++)
            if (vec_get(r->tests, k) == test) return 1;
    }
    return 0;
}

/* A test's result (0 pass, 1 fail, 2 error, 3 timeout), kept for every requirement it names. Runs
 * between tests: it allocates nothing. */
void req_result(Node *test, int status)
{
    for (long i = 0; i < reqs->n; i++) {
        SpecReq *r = vec_get(reqs, i);
        for (long k = 0; k < r->tests->n; k++)
            if (vec_get(r->tests, k) == test) r->results->data[k].i = status + 1;
    }
}

/* data-model.md "State": the own state (first match of open, failing, unproven, proven), or none
 * for a requirement with children that nothing but functions names. */
static long own_state(SpecReq *r, int has_children)
{
    if (r->holes->n) return RS_OPEN;
    for (long k = 0; k < r->tests->n; k++)
        if (r->results->data[k].i != 1) return RS_FAILING;
    if (r->tests->n) return RS_PROVEN;
    return has_children ? RS_NONE : RS_UNPROVEN;
}

static void status_pos(SB *sb, int file, long start)
{
    sb_cstr(sb, ",\"file\":");
    json_str_into(sb, file_get(file)->path);
    sb_cstr(sb, ",\"start\":");
    json_pos(sb, file, start);
}

/* Spec 156: where a requirement's state comes from when it is not its own: the next requirement under
 * it, from index `from` on, whose own state is the same; -1 when there is none. */
static long held_back_by(SpecReq *r, long from)
{
    if (r->state == r->own || r->state == RS_PROVEN) return -1;
    for (long i = from; i < reqs->n; i++) {
        SpecReq *c = vec_get(reqs, i);
        if (c != r && c->own == r->state && id_under(c->id, r->id)) return i;
    }
    return -1;
}

static void status_json(SB *sb, SpecReq *r)
{
    sb_cstr(sb, "{\"v\":1,\"kind\":\"requirement\",\"id\":");
    json_str_into(sb, r->id);
    sb_cstr(sb, ",\"sentence\":");
    json_str_into(sb, r->sentence);
    sb_cstr(sb, ",\"state\":\"");
    sb_cstr(sb, (char *)state_words[r->state]);
    sb_byte(sb, '"');
    status_pos(sb, (int)req_file_id, r->start);
    if (r->parent) {
        sb_cstr(sb, ",\"parent\":");
        json_str_into(sb, r->parent->id);
    }
    long by = held_back_by(r, 0);
    if (by >= 0) {
        sb_cstr(sb, ",\"held_back_by\":");
        for (char *sep = "["; by >= 0; by = held_back_by(r, by + 1), sep = ",") {
            sb_cstr(sb, sep);
            json_str_into(sb, ((SpecReq *)vec_get(reqs, by))->id);
        }
        sb_byte(sb, ']');
    }
    sb_cstr(sb, ",\"holes\":[");
    for (long k = 0; k < r->holes->n; k++) {
        SpecHole *h = vec_get(r->holes, k);
        sb_cstr(sb, k ? ",{\"file\":" : "{\"file\":");
        json_str_into(sb, file_get((int)h->call->file)->path);
        sb_cstr(sb, ",\"start\":");
        json_pos(sb, (int)h->call->file, h->call->start);
        if (h->item) {
            sb_cstr(sb, ",\"function\":");
            json_str_into(sb, h->item_name);
        }
        sb_cstr(sb, ",\"description\":");
        json_str_into(sb, h->desc);
        sb_cstr(sb, ",\"expected\":");
        json_str_into(sb, h->type);
        sb_byte(sb, '}');
    }
    sb_cstr(sb, "],\"tests\":[");
    for (long k = 0; k < r->tests->n; k++) {
        Node *t = vec_get(r->tests, k);
        long res = r->results->data[k].i;
        sb_cstr(sb, k ? ",{\"id\":" : "{\"id\":");
        json_test_id_into(sb, t);
        sb_cstr(sb, t->flags & NF_PROP ? ",\"kind\":\"prop\",\"status\":\"" : ",\"kind\":\"test\",\"status\":\"");
        sb_cstr(sb, res ? (char *)result_words[res - 1] : "not_run");
        sb_cstr(sb, "\"}");
    }
    sb_cstr(sb, "],\"functions\":[");
    for (long k = 0; k < r->fns->n; k++) {
        Node *fn = vec_get(r->fns, k);
        sb_cstr(sb, k ? ",{\"name\":" : "{\"name\":");
        json_str_into(sb, fn->a.n->a.s);
        status_pos(sb, (int)fn->file, fn->start);
        sb_byte(sb, '}');
    }
    sb_byte(sb, ']');
    if (r->budget_text) {
        sb_cstr(sb, ",\"budget\":");
        json_str_into(sb, r->budget_text);
    }
    if (r->effects_text) {
        sb_cstr(sb, ",\"effects\":");
        json_str_into(sb, r->effects_text);
    }
    sb_cstr(sb, "}\n");
}

static void status_text(SB *sb, SpecReq *r)
{
    sb_cstr(sb, (char *)state_padded[r->state]);
    sb_str(sb, r->id);
    sb_byte(sb, ' ');
    sb_str(sb, r->sentence);
    sb_byte(sb, '\n');
    long by = held_back_by(r, 0);
    if (by >= 0) {
        long more = 0;
        for (long i = held_back_by(r, by + 1); i >= 0; i = held_back_by(r, i + 1)) more++;
        sb_cstr(sb, "    held back by ");
        sb_str(sb, ((SpecReq *)vec_get(reqs, by))->id);
        if (more) {
            sb_cstr(sb, " and ");
            int_to_dec(sb, more);
            sb_cstr(sb, " more");
        }
        sb_byte(sb, '\n');
    }
    for (long k = 0; r->state == RS_OPEN && k < r->holes->n; k++) {
        SpecHole *h = vec_get(r->holes, k);
        sb_cstr(sb, "    hole ");
        human_loc(sb, (int)h->call->file, h->call->start);
        if (h->item) {
            sb_cstr(sb, " in ");
            sb_str(sb, h->item_name);
        }
        sb_cstr(sb, ": ");
        sb_str(sb, h->desc);
        sb_cstr(sb, " (");
        sb_str(sb, h->type);
        sb_cstr(sb, ")\n");
    }
    for (long k = 0; k < r->tests->n; k++) {
        long res = r->results->data[k].i;
        if (res < 2) continue;
        Node *t = vec_get(r->tests, k);
        sb_cstr(sb, "    ");
        sb_cstr(sb, (char *)result_upper[res - 1]);
        sb_str(sb, file_get((int)t->file)->path);
        sb_cstr(sb, "::");
        sb_str(sb, t->a.s);
        sb_byte(sb, '\n');
    }
}

static void count_word(SB *sb, long n, char *word, char *sep)
{
    int_to_dec(sb, n);
    sb_byte(sb, ' ');
    sb_cstr(sb, word);
    sb_cstr(sb, sep);
}

/* After the tests: each shown requirement's state and block, then the summary. 0 when every shown
 * requirement is proven. Only the one rooted buffer is allocated here. */
int req_status_report(void)
{
    SB *sb = sb_new();
    GC_ROOT(&sb);
    long n = reqs->n;
    for (long i = 0; i < n; i++) ((SpecReq *)vec_get(reqs, i))->state = RS_NONE;
    /* a parent takes the least advanced state of itself and its children; the deepest IDs first.
       ponytail: one pass over all requirements per level of `/`; sort by depth if files get deep */
    long depth = 0;
    for (long i = 0; i < n; i++) {
        SpecReq *r = vec_get(reqs, i);
        long d = 0;
        for (SpecReq *p = r->parent; p; p = p->parent) d++;
        r->depth = d;
        if (d > depth) depth = d;
    }
    for (long d = depth; d >= 0; d--) {
        for (long i = 0; i < n; i++) {
            SpecReq *r = vec_get(reqs, i);
            if (r->depth != d) continue;
            r->own = own_state(r, r->state != RS_NONE); /* a child has set it already */
            if (r->own < r->state) r->state = r->own;
            if (r->parent && r->state < r->parent->state) r->parent->state = r->state;
        }
    }
    long counts[4] = {0, 0, 0, 0}, shown = 0, unnamed = 0;
    for (long i = 0; holes && i < holes->n; i++) unnamed += !((SpecHole *)vec_get(holes, i))->id;
    for (long i = 0; i < n; i++) {
        SpecReq *r = vec_get(reqs, i);
        if (!r->shown) continue;
        shown++;
        counts[r->state]++;
        if (opt_json)
            status_json(sb, r);
        else
            status_text(sb, r);
        out_bytes(1, sb->ptr, sb->len);
        sb->len = 0;
    }
    int ok = counts[RS_PROVEN] == shown;
    if (opt_json) {
        sb_cstr(sb, ",\"requirements\":");
        int_to_dec(sb, shown);
        sb_cstr(sb, ",\"open\":");
        int_to_dec(sb, counts[RS_OPEN]);
        sb_cstr(sb, ",\"failing\":");
        int_to_dec(sb, counts[RS_FAILING]);
        sb_cstr(sb, ",\"unproven\":");
        int_to_dec(sb, counts[RS_UNPROVEN]);
        sb_cstr(sb, ",\"proven\":");
        int_to_dec(sb, counts[RS_PROVEN]);
        sb_cstr(sb, ",\"unnamed_holes\":");
        int_to_dec(sb, unnamed);
        GC_UNROOT(1);
        summary_emit(1, 1, "spec", ld_files()->n, sb_finish(sb));
        return ok ? 0 : EXIT_FAIL;
    }
    count_word(sb, shown, shown == 1 ? "requirement" : "requirements", ": ");
    count_word(sb, counts[RS_OPEN], "open", ", ");
    count_word(sb, counts[RS_FAILING], "failing", ", ");
    count_word(sb, counts[RS_UNPROVEN], "unproven", ", ");
    count_word(sb, counts[RS_PROVEN], "proven", "; ");
    count_word(sb, unnamed, unnamed == 1 ? "hole names" : "holes name", " no requirement\n");
    out_bytes(1, sb->ptr, sb->len);
    GC_UNROOT(1);
    return ok ? 0 : EXIT_FAIL;
}
