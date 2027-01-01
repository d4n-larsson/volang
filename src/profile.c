/* profile.c - vo run --profile (spec 159): where a run's CPU time goes, by function.
 *
 * The kernel's profiling timer sends SIGPROF while the program uses the CPU. The handler walks the value stack's
 * frames and counts their functions in a table made before the run: it allocates nothing and changes nothing else.
 * It can come at any instruction, so a frame can be half made or just gone. What is read is therefore always inside
 * the value stack, and what a frame says its function is counts only when the table has it. */
#include "vo.h"

#define SIGPROF 27
#define ITIMER_PROF 2
#define SA_SIGINFO 4
#define SA_RESTART 0x10000000UL
#define SA_RESTORER 0x04000000UL
#define EVERY_US 1000
#define MAX_DEPTH 2048 /* ponytail: in a deeper recursion the outermost functions' totals miss samples (main's doesn't) */
#define FEW 50
#define MAX_ROWS 30

typedef struct ProfFn {
    Node *fn;
    long self, total, last; /* last: the sample that counted it in total */
} ProfFn;

typedef struct ProfAction {
    void (*handler)(int, void *, void *);
    unsigned long flags;
#if SA_HAS_FIELD
    void (*restorer)(void);
#endif
    unsigned long mask;
} ProfAction;

long opt_profile;
static ProfFn *table;
static long table_mask, samples, cpu_from, owner;

static ProfFn *find(Node *fn)
{
    for (unsigned long i = ((unsigned long)fn >> 4) * 0x9E3779B97F4A7C15UL >> 20;; i++) {
        ProfFn *p = &table[i & (unsigned long)table_mask];
        if (p->fn == fn || !p->fn) return p;
    }
}

static int is_frame(long f)
{
    return f >= vbase && f <= vstack_end - (long)sizeof(Frame) && !(f & 7);
}

static void count_total(long f)
{
    ProfFn *p = find(((Frame *)f)->fn);
    if (!p->fn || p->last == samples) return;
    p->last = samples;
    p->total++;
}

static void on_sample(int sig, void *info, void *context)
{
    (void)sig;
    (void)info;
    long f = native_frame(context);
    if (!f || !is_frame(f)) f = cur_frame;
    if (!is_frame(f)) return;
    ProfFn *p = find(((Frame *)f)->fn);
    if (!p->fn) return;
    samples++;
    p->self++;
    for (long n = 0; n < MAX_DEPTH; n++) {
        count_total(f);
        long up = (long)((Frame *)f)->parent;
        if (up >= f || !is_frame(up)) return; /* (a caller's frame is always below) */
        f = up;
    }
    if (is_frame(rt_root_frame)) count_total(rt_root_frame);
}

static void timer(long us)
{
    long t[4] = {0, us, 0, us};
    vo_syscall3(SYS_setitimer, ITIMER_PROF, (long)t, 0);
}

/* Right before main runs, when everything is compiled. */
void profile_start(void)
{
    if (!opt_profile) return;
    long n = 0, size = 64;
    for (CompiledFn *f = c_all_fns(); f; f = f->next) n++;
    while (size < n * 2) size *= 2;
    table = sys_map(size * (long)sizeof *table);
    if (!table) rt_oom();
    table_mask = size - 1;
    for (CompiledFn *f = c_all_fns(); f; f = f->next) find(f->decl)->fn = f->decl;
    owner = sys_getpid();
    cpu_from = sys_cpu_ns();
    ProfAction a = {0};
    a.handler = on_sample;
    a.flags = SA_RESTART | SA_SIGINFO;
#if SA_HAS_RESTORER
    a.flags |= SA_RESTORER;
    a.restorer = vo_sigreturn;
#endif
    vo_syscall4(SYS_rt_sigaction, SIGPROF, (long)&a, 0, 8);
    timer(EVERY_US);
}

static int before(ProfFn *a, ProfFn *b)
{
    if (a->self != b->self) return a->self > b->self;
    if (a->total != b->total) return a->total > b->total;
    if (a->fn->file != b->fn->file) return a->fn->file < b->fn->file;
    return a->fn->start < b->fn->start;
}

static void percent(SB *sb, long n)
{
    long tenths = samples ? (n * 1000 + samples / 2) / samples : 0;
    for (long pad = tenths >= 1000 ? 2 : tenths >= 100 ? 3 : 4; pad; pad--) sb_byte(sb, ' ');
    int_to_dec(sb, tenths / 10);
    sb_byte(sb, '.');
    int_to_dec(sb, tenths % 10);
    sb_byte(sb, '%');
}

static void report_json(SB *sb, ProfFn *rows, long n, long ms)
{
    sb_cstr(sb, "{\"v\":1,\"kind\":\"profile\",\"command\":\"run\",\"cpu_ms\":");
    int_to_dec(sb, ms);
    sb_cstr(sb, ",\"samples\":");
    int_to_dec(sb, samples);
    sb_cstr(sb, ",\"functions\":[");
    for (long i = 0; i < n; i++) {
        Node *fn = rows[i].fn;
        sb_cstr(sb, i ? ",{\"name\":" : "{\"name\":");
        json_str_into(sb, fn->a.n->a.s);
        sb_cstr(sb, ",\"file\":");
        json_str_into(sb, file_get((int)fn->file)->path);
        sb_cstr(sb, ",\"start\":");
        json_pos(sb, (int)fn->file, fn->start);
        sb_cstr(sb, ",\"self\":");
        int_to_dec(sb, rows[i].self);
        sb_cstr(sb, ",\"total\":");
        int_to_dec(sb, rows[i].total);
        sb_byte(sb, '}');
    }
    sb_cstr(sb, "]}\n");
}

static void report_text(SB *sb, ProfFn *rows, long n, long ms)
{
    sb_cstr(sb, "profile: ");
    int_to_dec(sb, ms / 1000);
    sb_byte(sb, '.');
    sb_byte(sb, (int)('0' + ms / 100 % 10));
    sb_byte(sb, (int)('0' + ms / 10 % 10));
    sb_cstr(sb, " s of CPU time, ");
    int_to_dec(sb, samples);
    sb_cstr(sb, samples == 1 ? " sample" : " samples");
    if (samples < FEW) sb_cstr(sb, ": too short to tell");
    sb_byte(sb, '\n');
    if (!n) return;
    sb_cstr(sb, "   self   total  function\n");
    long shown = 0;
    for (long i = 0; i < n && shown < MAX_ROWS; i++) {
        ProfFn *p = &rows[i];
        if (p->total * 100 < samples) continue; /* (self is never more than total) */
        shown++;
        percent(sb, p->self);
        percent(sb, p->total);
        sb_cstr(sb, "  ");
        sb_str(sb, p->fn->a.n->a.s);
        sb_cstr(sb, " (");
        human_loc(sb, (int)p->fn->file, p->fn->start);
        sb_cstr(sb, ")\n");
    }
    if (shown == n) return;
    sb_cstr(sb, "  and ");
    int_to_dec(sb, n - shown);
    sb_cstr(sb, " more\n");
}

static void profile_report(void)
{
    if (!owner || owner != sys_getpid()) return; /* (not in a task or a worker: D4) */
    timer(0);
    owner = 0;
    long ms = (sys_cpu_ns() - cpu_from) / 1000000, n = 0;
    for (long i = 0; i <= table_mask; i++) { /* the functions seen, in order, at the table's start */
        ProfFn p = table[i];
        if (!p.total) continue;
        long at = n++;
        for (; at && before(&p, &table[at - 1]); at--) table[at] = table[at - 1];
        table[at] = p;
    }
    SB *sb = sb_new();
    GC_ROOT(&sb);
    if (opt_json) report_json(sb, table, n, ms);
    else report_text(sb, table, n, ms);
    out_bytes(2, sb->ptr, sb->len);
    GC_UNROOT(1);
}

/* The run of `vo run` ends here, however it ends: --mem-stats, then --profile. */
void run_report(void)
{
    gc_report(2, "run", 0);
    profile_report();
}
