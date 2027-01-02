/* Mutation testing (spec 018 US4, research R10, R11): small type-preserving changes to the program's
 * own functions, one at a time, each run in a forked child that compiles the changed program again and
 * runs only the tests that reached the changed function. A change no test notices is reported.
 * ponytail: one child at a time, and a full recompile in each; a bounded pool of children (results
 * reordered as tasks do) and recompiling only the changed item if run times need it. */
#include "vo.h"

/* Everything here outlives the tests, whose heap is reset before each one: permanent memory. */

enum { MK_OP, MK_BOOL, MK_NOT, MK_INT };

typedef struct Mutant {
    Node *node;
    Node *fn;      /* the named function it belongs to */
    long fn_index; /* that function's index in the reach matrix */
    long kind;     /* MK_* */
    long value;    /* the new operator code (MK_OP) or integer (MK_INT) */
} Mutant;

static Mutant *muts;
static long mut_n, mut_cap;
static Node **mt_test; /* the baseline's tests in run order, their item index and time */
static long *mt_index, *mt_ms;
static long mt_n, mt_cap;
static long surv_n, m_caught, m_not_tried, m_total;

/* Spec 172: the changes tried in a function, and the survivors; fn without NF_LIVE: left out, tried 0. */
typedef struct FnCount {
    Node *fn;
    long tried, survived;
} FnCount;
static FnCount *fc;
static long fc_n;

/* Marks the functions that the program reaches without its tests (NF_LIVE): main and the exported ones, and
 * what these reach, by the reference log. */
void mut_find_helpers(long *files, long n)
{
    for (long f = 0; f < n; f++) {
        Vec *items = file_get((int)files[f])->ast->a.v;
        for (long i = 0; i < items->n; i++) {
            Node *it = vec_get(items, i);
            if (it->kind == N_FN && ((it->flags & NF_EXPORT) || str_eq_cstr(it->a.n->a.s, "main"))) it->flags |= NF_LIVE;
        }
    }
    for (int more = 1; more;) {
        more = 0;
        for (long i = 0; q_log && i < q_log->n; i++) {
            RefLog *r = vec_get(q_log, i);
            if ((r->role != RR_CALL && r->role != RR_VALUE) || r->key_b.i != -1 || !r->key_a.p) continue;
            Node *to = r->key_a.p;
            if (to->kind != N_FN || (to->flags & NF_LIVE) || !r->item || r->item->kind != N_FN || !(r->item->flags & NF_LIVE)) continue;
            to->flags |= NF_LIVE;
            more = 1;
        }
    }
}

/* In a file where the tests reach nothing that the program uses, what they do reach is what they test: no helpers there. */
static void keep_tested_files(void)
{
    for (long lo = 0, hi; lo < mut_n; lo = hi) { /* (the changes are in order: those of a file are together) */
        int live = 0;
        for (hi = lo; hi < mut_n && muts[hi].node->file == muts[lo].node->file; hi++)
            for (long t = 0; t < mt_n && !live; t++) live = (muts[hi].fn->flags & NF_LIVE) && cov_reach[t * cov_nfn + muts[hi].fn_index];
        for (long k = lo; k < hi && !live; k++) muts[k].fn->flags |= NF_LIVE;
    }
}

static FnCount *count_of(Node *fn)
{
    for (long i = fc_n - 1; i >= 0; i--) /* (the changes come in order: nearly always the last) */
        if (fc[i].fn == fn) return &fc[i];
    fc[fc_n] = (FnCount){fn, 0, 0};
    return &fc[fc_n++];
}

/* The other operator of the R10 table, or 0. */
static long swap_op(long op)
{
    if (op >= OP_LT_INT && op <= OP_GE_STR) return ((op - OP_LT_INT) % 2) ? op - 1 : op + 1; /* < <=, > >= */
    switch (op) {
    case OP_EQ: return OP_NE;
    case OP_NE: return OP_EQ;
    case OP_ADD_INT: return OP_SUB_INT;
    case OP_SUB_INT: return OP_ADD_INT;
    case OP_MUL_INT: return OP_DIV_INT;
    case OP_DIV_INT: return OP_MUL_INT;
    case OP_ADD_FLOAT: return OP_SUB_FLOAT;
    case OP_SUB_FLOAT: return OP_ADD_FLOAT;
    case OP_MUL_FLOAT: return OP_DIV_FLOAT;
    case OP_DIV_FLOAT: return OP_MUL_FLOAT;
    case OP_AND: return OP_OR;
    case OP_OR: return OP_AND;
    default: return 0;
    }
}

static const char *op_text(long op)
{
    if (op >= OP_LT_INT && op <= OP_GE_STR) {
        static const char *const cmp[] = {"<", "<=", ">", ">="};
        return cmp[(op - OP_LT_INT) % 4];
    }
    switch (op) {
    case OP_EQ: return "==";
    case OP_NE: return "!=";
    case OP_ADD_INT:
    case OP_ADD_FLOAT: return "+";
    case OP_SUB_INT:
    case OP_SUB_FLOAT: return "-";
    case OP_MUL_INT:
    case OP_MUL_FLOAT: return "*";
    case OP_DIV_INT:
    case OP_DIV_FLOAT: return "/";
    case OP_AND: return "and";
    default: return "or";
    }
}

static void push_mut(Node *n, Node *fn, long fn_index, long kind, long value)
{
    if (mut_n == mut_cap) {
        long cap = mut_cap ? mut_cap * 2 : 256;
        Mutant *m = perm_alloc(cap * (long)sizeof(Mutant));
        for (long i = 0; i < mut_n; i++) m[i] = muts[i];
        muts = m;
        mut_cap = cap;
    }
    muts[mut_n++] = (Mutant){n, fn, fn_index, kind, value};
}

/* Called by the compiler for each expression of the program's own functions (outside contracts). */
void mut_note(Node *n, Node *fn, long fn_index)
{
    for (long i = mut_n - 1; i >= 0 && i >= mut_n - 8; i--) /* (a node can be visited twice in a row) */
        if (muts[i].node == n) return;
    if (n->flags & NF_CONST) return; /* spec 031: a constant's use: its value is the declaration's */
    if (n->kind == N_BINARY) {
        long op = swap_op(n->d.i);
        if (op) push_mut(n, fn, fn_index, MK_OP, op);
    } else if (n->kind == N_BOOL) {
        push_mut(n, fn, fn_index, MK_BOOL, !n->a.i);
    } else if (n->kind == N_UNARY && n->d.i == OP_NOT) {
        push_mut(n, fn, fn_index, MK_NOT, 0);
    } else if (n->kind == N_INT && n->a.i != 0x7fffffffffffffffL) {
        push_mut(n, fn, fn_index, MK_INT, n->a.i + 1);
    }
}

void mut_note_test(Node *test, long index, long ms)
{
    if (mt_n == mt_cap) {
        long cap = mt_cap ? mt_cap * 2 : 64;
        Node **t = perm_alloc(cap * 8);
        long *x = perm_alloc(cap * 8), *y = perm_alloc(cap * 8);
        for (long i = 0; i < mt_n; i++) {
            t[i] = mt_test[i];
            x[i] = mt_index[i];
            y[i] = mt_ms[i];
        }
        mt_test = t;
        mt_index = x;
        mt_ms = y;
        mt_cap = cap;
    }
    mt_test[mt_n] = test;
    mt_index[mt_n] = index;
    mt_ms[mt_n++] = ms;
}

/* The source text of the change: the node's text with the operator token, literal or `not` replaced. */
static void mut_texts(Mutant *m, Str **text, Str **mutated)
{
    Node *n = m->node;
    char *src = file_get((int)n->file)->text;
    Str *t = str_new(src + n->start, (long)n->end - n->start);
    GC_ROOT(&t);
    SB *sb = sb_new();
    GC_ROOT(&sb);
    if (m->kind == MK_OP) {
        const char *old = op_text(n->d.i);
        long ol = cstr_len((char *)old);
        long at = n->a.n->end; /* the operator lies between the operands */
        while (at + ol <= (long)n->b.n->start && !mem_eq(src + at, (char *)old, ol)) at++;
        sb_bytes(sb, src + n->start, at - n->start);
        sb_cstr(sb, (char *)op_text(m->value));
        sb_bytes(sb, src + at + ol, (long)n->end - at - ol);
    } else if (m->kind == MK_BOOL) {
        sb_cstr(sb, m->value ? "true" : "false");
    } else if (m->kind == MK_NOT) {
        sb_bytes(sb, src + n->a.n->start, (long)n->a.n->end - n->a.n->start);
    } else {
        int_to_dec(sb, m->value);
    }
    Str *mut = sb_finish(sb);
    GC_UNROOT(2);
    *text = t;
    *mutated = mut;
}

static int mut_before(Mutant *a, Mutant *b)
{
    if (a->node->file != b->node->file) return a->node->file < b->node->file;
    return a->node->start < b->node->start;
}

/* Runs change m in a child: 1 when a test noticed it (failed, errored or timed out), 0 when not. */
static int mut_try(Mutant *m, long *tests, long nt, long limit_ms)
{
    out_flush(); /* the child must not write our buffered output again */
    int fds[2];
    if (sys_pipe(fds) < 0) return 1;
    long parent = vo_syscall0(SYS_getpid);
    long pid = sys_fork();
    if (pid < 0) {
        sys_close(fds[0]);
        sys_close(fds[1]);
        return 1;
    }
    if (pid == 0) { /* the child: the changed program, the reaching tests, quietly */
        sys_die_with_parent(parent);
        sys_close(fds[0]);
        long nul = sys_open("/dev/null", 1 /* O_WRONLY */);
        if (nul >= 0) {
            sys_dup_to((int)nul, 1);
            sys_dup_to((int)nul, 2);
        }
        Node *n = m->node;
        if (m->kind == MK_OP) n->d.i = m->value;
        else if (m->kind == MK_BOOL) n->a.i = m->value;
        else if (m->kind == MK_NOT) n->flags |= NF_MUT_SKIP;
        else n->a.i = m->value;
        cov_reach = 0; /* research R11: children never write the shared bytes */
        cov_hit = 0;
        gc_on = 0; /* compiled code and its nodes are permanent, as in the parent (each test starts the heap) */
        compile_reset();
        compile_program();
        for (long i = 0; i < nt; i++)
            if (run_one_test(mt_test[tests[i]], mt_index[tests[i]]) != 0) vo_syscall1(SYS_exit_group, 1);
        vo_syscall1(SYS_exit_group, 0);
    }
    sys_close(fds[1]);
    int timed_out = !sys_wait_fd(fds[0], 1 /* POLLIN: readable or closed when the child ends */, limit_ms);
    if (timed_out) sys_kill(pid);
    int status = 0;
    sys_wait(pid, &status);
    sys_close(fds[0]);
    if (timed_out) test_homes_remove(pid, nt);
    return timed_out || status != 0; /* exit 0 is the only "nothing noticed" */
}

/* The tests that reach the function of muts[k] as identifiers, into sb (JSON) or their count. */
static long mut_tests(SB *sb, Mutant *m)
{
    long n = 0;
    for (long t = 0; t < mt_n; t++) {
        if (!cov_reach[t * cov_nfn + m->fn_index]) continue;
        if (sb) {
            if (n) sb_byte(sb, ',');
            json_test_id_into(sb, mt_test[t]);
        }
        n++;
    }
    return n;
}

/* Prints a surviving change at once: a run takes minutes, and may be stopped (spec 164). */
static void survived(Mutant *m)
{
    SB *sb = sb_new();
    GC_ROOT(&sb);
    Str *text, *mutated;
    mut_texts(m, &text, &mutated);
    GC_ROOT(&text);
    GC_ROOT(&mutated);
    Node *n = m->node;
    Str *fname = m->fn->a.n->a.s;
    if (opt_json) {
        sb_cstr(sb, "{\"v\":1,\"kind\":\"mutant\",\"file\":");
        json_str_into(sb, file_get((int)n->file)->path);
        sb_cstr(sb, ",\"start\":");
        json_pos(sb, (int)n->file, n->start);
        sb_cstr(sb, ",\"end\":");
        json_pos(sb, (int)n->file, n->end);
        sb_cstr(sb, ",\"function\":");
        json_str_into(sb, fname);
        sb_cstr(sb, ",\"text\":");
        json_str_into(sb, text);
        sb_cstr(sb, ",\"mutated\":");
        json_str_into(sb, mutated);
        sb_cstr(sb, ",\"tests\":[");
        mut_tests(sb, m);
        sb_cstr(sb, "]}\n");
    } else {
        sb_cstr(sb, "SURVIVED ");
        human_loc(sb, (int)n->file, n->start);
        sb_cstr(sb, " in ");
        sb_str(sb, fname);
        sb_cstr(sb, ": `");
        sb_str(sb, text);
        sb_cstr(sb, "` -> `");
        sb_str(sb, mutated);
        long nt = mut_tests(0, m);
        sb_cstr(sb, "` (");
        int_to_dec(sb, nt);
        sb_cstr(sb, nt == 1 ? " test ran)\n" : " tests ran)\n");
    }
    out_bytes(1, sb->ptr, sb->len);
    out_flush();
    GC_UNROOT(3);
}

/* After a passing baseline: tries the changes in order (file, position), the first --max-mutants of
 * those whose function a selected test reached. Prints each survivor; returns how many. */
long mutate_run(void)
{
    for (long w = 1; w < mut_n; w *= 2) { /* a stable merge sort of the changes by position */
        Mutant *tmp = perm_alloc(mut_n * (long)sizeof(Mutant));
        for (long lo = 0; lo < mut_n; lo += 2 * w) {
            long mid = lo + w < mut_n ? lo + w : mut_n, hi = lo + 2 * w < mut_n ? lo + 2 * w : mut_n;
            long i = lo, j = mid, k = lo;
            while (i < mid || j < hi) tmp[k++] = (j >= hi || (i < mid && !mut_before(&muts[j], &muts[i]))) ? muts[i++] : muts[j++];
        }
        muts = tmp;
    }
    long *tests = perm_alloc((mt_n ? mt_n : 1) * 8);
    keep_tested_files();
    fc = perm_alloc((mut_n ? mut_n : 1) * (long)sizeof *fc);
    long tried = 0;
    for (long k = 0; k < mut_n; k++) {
        Mutant *m = &muts[k];
        if (opt_in && !str_eq(file_get((int)m->node->file)->path, opt_in)) continue; /* spec 168 */
        if (sel_diff_fns) { /* --diff: only functions the diff changes or adds */
            long in = 0;
            for (long i = 0; i < sel_diff_fns->n && !in; i++) in = vec_get(sel_diff_fns, i) == m->fn;
            if (!in) continue;
        }
        long nt = 0, ms = 0;
        for (long t = 0; t < mt_n; t++)
            if (cov_reach[t * cov_nfn + m->fn_index]) {
                tests[nt++] = t;
                ms += mt_ms[t];
            }
        if (!nt) continue; /* no test reaches it: coverage reports that */
        FnCount *count = count_of(m->fn);
        if (!(m->fn->flags & NF_LIVE)) continue; /* spec 172: the tests' own helper */
        m_total++;
        if (tried == opt_max_mutants) {
            m_not_tried++;
            continue;
        }
        tried++;
        count->tried++;
        if (mut_try(m, tests, nt, 10 * ms + 1000)) {
            m_caught++;
        } else {
            surv_n++;
            count->survived++;
            survived(m);
        }
    }
    return surv_n;
}

/* Spec 172: the functions with survivors, most first; then the helpers that were left out. */
static void functions_report(SB *sb)
{
    long with = 0, helpers = 0;
    for (long i = 1; i < fc_n; i++) /* an insertion sort: stable, and a program's functions are few */
        for (long k = i; k && fc[k - 1].survived < fc[k].survived; k--) {
            FnCount t = fc[k];
            fc[k] = fc[k - 1];
            fc[k - 1] = t;
        }
    for (long i = 0; i < fc_n; i++) {
        with += fc[i].survived > 0;
        helpers += !(fc[i].fn->flags & NF_LIVE);
    }
    if (opt_json) sb_cstr(sb, ",\"functions\":[");
    for (long i = 0; i < with && (opt_json || with > 1); i++) {
        Node *fn = fc[i].fn;
        if (opt_json) {
            sb_cstr(sb, i ? ",{\"function\":" : "{\"function\":");
            json_str_into(sb, fn->a.n->a.s);
            sb_cstr(sb, ",\"file\":");
            json_str_into(sb, file_get((int)fn->file)->path);
            sb_cstr(sb, ",\"start\":");
            json_pos(sb, (int)fn->file, fn->start);
            sb_cstr(sb, ",\"tried\":");
            int_to_dec(sb, fc[i].tried);
            sb_cstr(sb, ",\"survived\":");
            int_to_dec(sb, fc[i].survived);
            sb_byte(sb, '}');
        } else {
            sb_cstr(sb, "  ");
            int_to_dec(sb, fc[i].survived);
            sb_cstr(sb, " of ");
            int_to_dec(sb, fc[i].tried);
            sb_cstr(sb, " survived in ");
            sb_str(sb, fn->a.n->a.s);
            sb_cstr(sb, " (");
            human_loc(sb, (int)fn->file, fn->start);
            sb_cstr(sb, ")\n");
        }
    }
    if (opt_json) sb_cstr(sb, "],\"test_helpers\":[");
    else if (helpers) sb_cstr(sb, "not changed, only tests call them: ");
    for (long i = 0, k = 0; i < fc_n; i++) {
        if (fc[i].fn->flags & NF_LIVE) continue;
        if (k++) sb_cstr(sb, opt_json ? "," : ", ");
        if (opt_json) json_str_into(sb, fc[i].fn->a.n->a.s);
        else sb_str(sb, fc[i].fn->a.n->a.s);
    }
    if (opt_json) sb_byte(sb, ']');
    else if (helpers) sb_byte(sb, '\n');
}

/* The summary (contracts/cli.md). */
void mut_report(SB *sb)
{
    if (opt_json) {
        sb_cstr(sb, "{\"v\":1,\"kind\":\"mutation_summary\",\"mutants\":");
        int_to_dec(sb, m_total);
        sb_cstr(sb, ",\"caught\":");
        int_to_dec(sb, m_caught);
        sb_cstr(sb, ",\"survived\":");
        int_to_dec(sb, surv_n);
        sb_cstr(sb, ",\"not_tried\":");
        int_to_dec(sb, m_not_tried);
        functions_report(sb);
        sb_cstr(sb, "}\n");
        return;
    }
    sb_cstr(sb, "mutation: ");
    int_to_dec(sb, m_total);
    sb_cstr(sb, m_total == 1 ? " change, " : " changes, ");
    int_to_dec(sb, m_caught);
    sb_cstr(sb, " caught, ");
    int_to_dec(sb, surv_n);
    sb_cstr(sb, " survived, ");
    int_to_dec(sb, m_not_tried);
    sb_cstr(sb, " not tried\n");
    functions_report(sb);
    if (surv_n) sb_cstr(sb, "survivors are candidates: a change can behave exactly like the original\n");
}
