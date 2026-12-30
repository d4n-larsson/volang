/* Spec 074: schema migrations. A program keeps numbered SQL files in named sets, in `migrations/SET/`
 * beside its entry file (research R1: no ancestor is searched). They are part of the program, as its
 * source is: read under check, run, test and build, carried by a built executable as payload records of
 * kind 6 (src/build.c), and never in the diagnostics' file table unless a diagnostic points into one
 * (R2: the table is fixed). The checks of every set (E0126 to E0128) run when they are loaded; E0129 is
 * the checker's, for `migrations.named`; a set that a std.sqlite migration call names as
 * `migrations.named(LITERAL)` is applied to a scratch database after the program is checked, its first
 * failure E0323 in the file (R10). `__migration_set(name)` hands a set to std.migrations: each file's
 * name, text and SHA-256 (hex), in number order. */
#include "vo.h"

#define E_NOENT 2
#define E_NOTDIR 20

#define MG_FILE_MAX (1L << 20)
#define MG_FILES_MAX 4096
#define MG_TOTAL_MAX (64L << 20)

typedef struct {
    long number;
    Str *name, *path;
    char *text;
    long len;
    int file; /* its diagnostics' file id, -1 until one points into it */
} MgFile;

typedef struct {
    Str *name, *path;
    Vec *files; /* MgFile *, in number order */
    int sqlite, bad;
} MgSet;

static Vec *mg_sets; /* MgSet *; 0 until loaded (perm arena: loaded before the program runs) */
static Str *mg_loaded_for;
static Vec *mg_app; /* a built executable's (path, bytes) pairs, from its payload */
static long mg_count, mg_total;

/* ---- diagnostics ---- */

static int mg_file_id(MgFile *f)
{
    if (f->file < 0) f->file = file_add(f->path, f->text, f->len);
    return f->file;
}

/* A report about a path that is not a migration file's text (a directory, a stray entry). */
static void mg_diag_path(Str *path, char *code, Str *m)
{
    diag_add(code, SEV_ERROR, file_add(path, "", 0), 0, 0, m);
}

static void mg_diag(MgFile *f, char *code, long start, long end, Str *m)
{
    diag_add(code, SEV_ERROR, mg_file_id(f), start, end, m);
}

/* ---- names ---- */

static int set_name_ok(Str *s)
{
    if (!s->len) return 0;
    for (long i = 0; i < s->len; i++)
        if (!is_word_char((unsigned char)s->data[i])) return 0;
    return 1;
}

/* NNN_name.sql: its number (leading zeros ignored), or -1 when the name is not of the form. */
static long file_number(Str *s)
{
    long i = 0, n = 0;
    while (i < s->len && s->data[i] >= '0' && s->data[i] <= '9') {
        if (n < 100000000) n = n * 10 + (s->data[i] - '0');
        i++;
    }
    if (!i || i >= s->len || s->data[i] != '_') return -1;
    long end = s->len - 4;
    if (end <= i + 1 || !mem_eq(s->data + end, ".sql", 4)) return -1;
    for (long k = i + 1; k < end; k++)
        if (!is_word_char((unsigned char)s->data[k])) return -1;
    return n;
}

static int str_before(Str *a, Str *b)
{
    long n = a->len < b->len ? a->len : b->len;
    for (long i = 0; i < n; i++)
        if (a->data[i] != b->data[i]) return (unsigned char)a->data[i] < (unsigned char)b->data[i];
    return a->len < b->len;
}

/* A directory's entries (names, dot files left out), sorted by bytes; 0 when there is none, and T0002 when it cannot
 * be read. kinds gets 1 per directory. */
static Vec *dir_entries(Str *dir, Vec **kinds)
{
    long fd = sys_open(dir->data, O_DIRECTORY | O_CLOEXEC);
    if (fd == -E_NOENT || fd == -E_NOTDIR) return 0;
    if (fd < 0) cannot_read(dir);
    Vec *names = vec_new(), *k = vec_new();
    char *buf = alloc(32768);
    for (long got; (got = sys_getdents64((int)fd, buf, 32768)) != 0;) {
        if (got < 0) cannot_read(dir);
        for (long off = 0; off < got;) {
            char *ent = buf + off; /* linux_dirent64: reclen at 16, type at 18, name at 19 */
            off += *(uint16_t *)(ent + 16);
            if (ent[19] == '.') continue;
            Str *name = str_from_cstr(ent + 19);
            long at = names->n;
            vec_push(names, name);
            vec_push(k, (void *)(long)(ent[18] == 4));
            while (at > 0 && str_before(name, vec_get(names, at - 1))) { /* insertion into order */
                names->data[at].p = names->data[at - 1].p;
                k->data[at].p = k->data[at - 1].p;
                at--;
            }
            names->data[at].p = name;
            k->data[at].p = (void *)(long)(ent[18] == 4);
        }
    }
    sys_close((int)fd);
    *kinds = k;
    return names;
}

/* ---- the content of one file (E0128) ---- */

static long skip_space(char *s, long n, long i)
{
    for (;;) {
        while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
        if (i + 1 < n && s[i] == '-' && s[i + 1] == '-') {
            while (i < n && s[i] != '\n') i++;
        } else if (i + 1 < n && s[i] == '/' && s[i + 1] == '*') {
            long j = i + 2;
            while (j + 1 < n && !(s[j] == '*' && s[j + 1] == '/')) j++;
            if (j + 1 >= n) return i; /* unclosed: the scanner reports it */
            i = j + 2;
        } else {
            return i;
        }
    }
}

static int word_is(char *s, long n, long at, long len, char *w)
{
    long k = 0;
    for (; k < len && w[k]; k++)
        if ((s[at + k] | 0x20) != w[k]) return 0;
    (void)n;
    return k == len && !w[k];
}

/* The first problem with a migration file's text: 0 when there is none, else the message, with *at and
 * *end the bytes it is about. Quotes, comments and $tag$ bodies are skipped; a statement may not begin
 * or end a transaction (`end` is allowed: a SQLite trigger's body ends with it).
 * ponytail: a Postgres `begin atomic` body is not split-aware; its inner statements are checked as
 * statements (none begins with a transaction word in practice). */
static char *content_problem(char *s, long n, long *at, long *end)
{
    *at = 0;
    *end = 0;
    if (!n) return "The migration file is empty: a migration with nothing to do is a mistake; remove the file "
                   "or write its statements.";
    if (n > MG_FILE_MAX)
        return "The migration file is over 1 MiB: a migration carries schema, not data; load data with the "
               "program.";
    long bad = utf8_validate(s, n);
    if (bad >= 0) {
        *at = bad;
        *end = bad + 1;
        return "The migration file is not valid UTF-8.";
    }
    int statements = 0;
    for (long i = skip_space(s, n, 0); i < n;) {
        /* the start of a statement: its first word */
        long w = i;
        while (w < n && is_word_char((unsigned char)s[w])) w++;
        static char *const tx[] = {"begin", "commit", "rollback", "savepoint", "release", "start", "abort", 0};
        for (int k = 0; tx[k]; k++)
            if (w > i && word_is(s, n, i, w - i, tx[k])) {
                *at = i;
                *end = w;
                return "A migration file runs in a transaction of its own: remove the statements that begin "
                       "or end one.";
            }
        statements = 1;
        /* to the end of the statement */
        while (i < n && s[i] != ';') {
            char c = s[i];
            if (c == '\'' || c == '"' || c == '`') {
                long q = i++;
                while (i < n && !(s[i] == c && !(i + 1 < n && s[i + 1] == c))) i += s[i] == c ? 2 : 1;
                if (i >= n) {
                    *at = q;
                    *end = q + 1;
                    return c == '\'' ? "This quote is not closed: the file ends inside a string."
                                     : "This quote is not closed: the file ends inside a quoted name.";
                }
                i++;
            } else if (c == '-' && i + 1 < n && s[i + 1] == '-') {
                while (i < n && s[i] != '\n') i++;
            } else if (c == '/' && i + 1 < n && s[i + 1] == '*') {
                long q = i;
                i += 2;
                while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++;
                if (i + 1 >= n) {
                    *at = q;
                    *end = q + 2;
                    return "This comment is not closed: the file ends inside it.";
                }
                i += 2;
            } else if (c == '$' && (i == 0 || !is_word_char((unsigned char)s[i - 1]))) {
                long t = i + 1; /* $tag$ ... $tag$ (Postgres): tag empty or a name */
                if (t < n && !(s[t] >= '0' && s[t] <= '9'))
                    while (t < n && is_word_char((unsigned char)s[t])) t++;
                if (t < n && s[t] == '$' && (t == i + 1 || !(s[i + 1] >= '0' && s[i + 1] <= '9'))) {
                    long tag = t + 1 - i, q = i, j = t + 1;
                    while (j + tag <= n && !mem_eq(s + j, s + i, tag)) j++;
                    if (j + tag > n) {
                        *at = q;
                        *end = q + tag;
                        return "This $-quoted body is not closed: the file ends inside it.";
                    }
                    i = j + tag;
                } else {
                    i++;
                }
            } else {
                i++;
            }
        }
        if (i < n) i++; /* the ';' */
        i = skip_space(s, n, i);
        while (i < n && s[i] == ';') i = skip_space(s, n, i + 1);
    }
    if (!statements)
        return "The migration file is empty: a migration with nothing to do is a mistake; remove the file or "
               "write its statements.";
    return 0;
}

/* ---- loading ---- */

static MgSet *set_new(Str *name, Str *path)
{
    MgSet *set = alloc(sizeof(MgSet));
    set->name = name;
    set->path = path;
    set->files = vec_new();
    set->sqlite = set->bad = 0;
    vec_push(mg_sets, set);
    return set;
}

static MgFile *file_new(MgSet *set, Str *name, Str *path, char *text, long len)
{
    MgFile *f = alloc(sizeof(MgFile));
    f->number = file_number(name);
    f->name = name;
    f->path = path;
    f->text = text;
    f->len = len;
    f->file = -1;
    long at = set->files->n; /* in number order, then by name */
    vec_push(set->files, f);
    while (at > 0) {
        MgFile *g = vec_get(set->files, at - 1);
        if (g->number < f->number || (g->number == f->number && !str_before(f->name, g->name))) break;
        set->files->data[at].p = g;
        at--;
    }
    set->files->data[at].p = f;
    return f;
}

static void load_set(MgSet *set)
{
    Vec *kinds;
    Vec *names = dir_entries(set->path, &kinds);
    if (!names) return;
    for (long i = 0; i < names->n; i++) {
        Str *name = vec_get(names, i);
        Str *path = str_join2(set->path, name);
        if ((long)vec_get(kinds, i) || file_number(name) < 0) {
            mg_diag_path(path, "E0126",
                         msg("`$1` is not a migration file: a set holds files named NUMBER_NAME.sql (`0001_initial.sql`), "
                             "the name letters, digits and `_`.",
                             name, 0, 0));
            set->bad = 1;
            continue;
        }
        if (++mg_count > MG_FILES_MAX) {
            mg_diag_path(path, "E0128", str_from_cstr("A program has at most 4,096 migration files."));
            set->bad = 1;
            return;
        }
        char *text;
        long len = read_whole_file(path->data, &text);
        if (len < 0) {
            mg_diag_path(path, "E0128", str_from_cstr("The migration file cannot be read."));
            set->bad = 1;
            continue;
        }
        mg_total += len;
        if (mg_total > MG_TOTAL_MAX) {
            mg_diag_path(path, "E0128", str_from_cstr("A program's migration files hold at most 64 MiB in all."));
            set->bad = 1;
            return;
        }
        MgFile *f = file_new(set, name, path, text, len);
        long at, end;
        char *m = content_problem(text, len, &at, &end);
        if (m) {
            mg_diag(f, "E0128", at, end, str_from_cstr(m));
            set->bad = 1;
        }
    }
}

/* E0127: numbers 1, 2, 3, ... with no gap and no repeat. */
static void check_numbering(MgSet *set)
{
    for (long i = 0; i < set->files->n; i++) {
        MgFile *f = vec_get(set->files, i), *prev = i ? vec_get(set->files, i - 1) : 0;
        long want = prev ? prev->number + 1 : 1;
        Str *m = 0;
        if (prev && f->number == prev->number)
            m = msg("`$1` and `$2` have the same number: give the later one the next free number.", prev->name, f->name, 0);
        else if (!prev && f->number != 1)
            m = msg("The first migration of `$1` is `$2`: numbers start at 1.", set->name, f->name, 0);
        else if (f->number != want)
            m = msg("Migration number $1 is missing before `$2`: number the files 1, 2, 3, ... with no gap.",
                    int_to_str(want), f->name, 0);
        if (m) {
            mg_diag(f, "E0127", 0, 0, m);
            set->bad = 1;
        }
    }
}

/* Loads the program's sets once (check, run, test, build, impact: check_program), reporting E0126 to
 * E0128; from the payload in a built executable. A program without `migrations/` gets none and no
 * report. */
void mg_load(FileRec *entry)
{
    if (mg_sets && mg_loaded_for && str_eq(mg_loaded_for, entry->path)) return;
    mg_loaded_for = entry->path;
    mg_sets = vec_new();
    mg_count = mg_total = 0;
    if (ld_app) {
        for (long i = 0; mg_app && i + 1 < mg_app->n; i += 2) {
            Str *p = vec_get(mg_app, i), *b = vec_get(mg_app, i + 1);
            long slash = 0;
            while (slash < p->len && p->data[slash] != '/') slash++;
            Str *sname = str_new(p->data, slash);
            MgSet *set = 0;
            for (long k = 0; k < mg_sets->n; k++)
                if (str_eq(((MgSet *)vec_get(mg_sets, k))->name, sname)) set = vec_get(mg_sets, k);
            if (!set) set = set_new(sname, sname);
            if (slash + 1 < p->len) file_new(set, str_new(p->data + slash + 1, p->len - slash - 1), p, b->data, b->len);
        }
        return;
    }
    Str *dir = str_join2(entry->dir, str_from_cstr("migrations/"));
    Vec *kinds;
    Vec *names = dir_entries(dir, &kinds);
    if (!names) return;
    for (long i = 0; i < names->n; i++) {
        Str *name = vec_get(names, i);
        Str *path = str_join2(dir, name);
        if (!(long)vec_get(kinds, i) || !set_name_ok(name)) {
            mg_diag_path(path, "E0126",
                         msg((long)vec_get(kinds, i)
                                 ? "`$1` is not a migration set's name: a set's name is letters, digits and `_`."
                                 : "`$1` is not a migration set: `migrations/` holds one directory per set, "
                                   "`migrations/SET/0001_initial.sql`.",
                             name, 0, 0));
            continue;
        }
        MgSet *set = set_new(name, str_join2(path, str_from_cstr("/")));
        load_set(set);
        check_numbering(set);
    }
}

/* A built executable's migration file (payload kind 6: SET/NAME, or SET/ for a set with no files). */
void mg_add_app(Str *path, Str *bytes)
{
    if (!mg_app) mg_app = vec_new();
    vec_push(mg_app, path);
    vec_push(mg_app, bytes);
}

static MgSet *set_named(Str *name)
{
    for (long i = 0; mg_sets && i < mg_sets->n; i++) {
        MgSet *s = vec_get(mg_sets, i);
        if (str_eq(s->name, name)) return s;
    }
    return 0;
}

/* vo build: one kind-6 record (SET/NAME) per file, its bytes after it (kind 4); SET/ alone for a set
 * with no files. The number of records. */
long mg_build_put(void (*put)(SB *sb, long kind, char *p, long n), SB *sb)
{
    long count = 0;
    for (long i = 0; mg_sets && i < mg_sets->n; i++) {
        MgSet *s = vec_get(mg_sets, i);
        if (!s->files->n) {
            Str *p = str_join2(s->name, str_from_cstr("/"));
            put(sb, 6, p->data, p->len);
            put(sb, 4, "", 0);
        }
        for (long k = 0; k < s->files->n; k++) {
            MgFile *f = vec_get(s->files, k);
            Str *p = str_join2(str_join2(s->name, str_from_cstr("/")), f->name);
            put(sb, 6, p->data, p->len);
            put(sb, 4, f->text, f->len);
            count++;
        }
    }
    return count;
}

/* ---- the runtime: __migration_set(name) ---- */

/* The set's files as [name, text, sha256 hex, ...] in number order; an unknown set stops the program
 * (R0007: vo check reports it when the name is written in the call). */
List *mg_set(Str *name, Node *call)
{
    MgSet *s = set_named(name);
    if (!s)
        rt_raise("R0007", msg("The program has no migration set `$1`: its files go in `migrations/$1/`.", name, 0, 0),
                 std_user_call(call));
    GC_ROOT(&name);
    List *l = list_new(s->files->n * 3 + 1);
    GC_ROOT(&l);
    for (long i = 0; i < s->files->n; i++) {
        MgFile *f = vec_get(s->files, i);
        char h[32], hex[64];
        sha256(f->text, f->len, h);
        for (int k = 0; k < 32; k++) {
            hex[2 * k] = "0123456789abcdef"[(unsigned char)h[k] >> 4];
            hex[2 * k + 1] = "0123456789abcdef"[h[k] & 15];
        }
        Str *x = str_new(f->name->data, f->name->len);
        list_push(l, (long)x);
        x = str_new(f->text, f->len);
        list_push(l, (long)x);
        x = str_new(hex, 64);
        list_push(l, (long)x);
    }
    GC_UNROOT(2);
    return l;
}

/* ---- the checker ---- */

static int is_std_fn(Node *decl, char *file, char *name)
{
    if (!decl || decl->kind != N_FN) return 0;
    FileRec *f = file_get((int)decl->file);
    long n = 0;
    while (file[n]) n++;
    Str *p = f->path;
    if (!f->std || p->len < n + 1 || !mem_eq(p->data + p->len - n, file, n) || p->data[p->len - n - 1] != '/')
        return 0;
    return str_eq_cstr(decl->a.n->a.s, name);
}

/* The set a `migrations.named(LITERAL)` call names, or 0 (not such a call, or reported). */
static MgSet *named_set(Node *arg)
{
    if (!arg || arg->kind != N_CALL || !is_std_fn(arg->c.n, "migrations.vo", "named") || arg->b.v->n != 1) return 0;
    Node *lit = vec_get(arg->b.v, 0);
    if (lit->kind != N_STR && !const_template(lit)) return 0;
    char *buf;
    long *offs;
    if (lit->flags & NF_CONST) diag_const_node = lit;
    long n = lit_decode(lit, &buf, &offs);
    diag_const_node = 0;
    return n < 0 ? 0 : set_named(str_new(buf, n));
}

/* `migrations.named(x)`: E0129 unless x is a literal or constant naming one of the program's sets. A
 * std.sqlite migration operation given `migrations.named(LITERAL)`: the set is SQLite's (checked after
 * the program, mg_check_sqlite). */
void mg_check_call(Node *call)
{
    Node *decl = call->c.n;
    if (is_std_fn(decl, "migrations.vo", "named") && call->b.v->n == 1) {
        Node *lit = vec_get(call->b.v, 0);
        if (lit->kind != N_STR && !const_template(lit)) {
            ck_err("E0129", lit, str_from_cstr("A migration set is named by a literal or a constant, so `vo check` "
                                               "can check its files: `migrations.named(\"store\")`."));
            return;
        }
        char *buf;
        long *offs;
        if (lit->flags & NF_CONST) diag_const_node = lit;
        long n = lit_decode(lit, &buf, &offs);
        diag_const_node = 0;
        if (n >= 0 && !set_named(str_new(buf, n)))
            ck_err("E0129", lit, msg("The program has no migration set `$1`: its files go in `migrations/$1/`, beside the "
                                     "entry file.",
                                     str_new(buf, n), 0, 0));
        return;
    }
    static char *const ops[] = {"migrate", "migrate_to", "migration_status", "take_over", 0};
    for (int k = 0; ops[k]; k++)
        if (is_std_fn(decl, "sqlite.vo", ops[k]) && call->b.v->n >= 2) {
            MgSet *s = named_set(vec_get(call->b.v, 1));
            if (s) s->sqlite = 1;
        }
}

/* After the program is checked: each set a std.sqlite call names is applied, in order, to a fresh
 * in-memory database; its first failure is E0323 in the file (schema errors included: the set builds
 * its own schema). Once per set. */
void mg_check_sqlite(void)
{
    for (long i = 0; mg_sets && i < mg_sets->n; i++) {
        MgSet *s = vec_get(mg_sets, i);
        if (!s->sqlite || s->bad) continue;
        s->sqlite = 2;
        for (long k = 0; k < s->files->n; k++) {
            MgFile *f = vec_get(s->files, k);
            long at, end;
            char *m = sql_check_script(k == 0, f->text, f->len, &at, &end);
            if (m) {
                mg_diag(f, "E0323", at, end, str_from_cstr(m));
                break;
            }
        }
    }
}

/* Spec 074 (R11): whether path (as a diff names it, relative to the repository) is a migration file
 * of the program whose entry is in dir: under DIR/migrations/SET/. */
int mg_path_is_migration(Str *path)
{
    for (long i = 0; i + 11 <= path->len; i++)
        if ((i == 0 || path->data[i - 1] == '/') && mem_eq(path->data + i, "migrations/", 11)) {
            long j = i + 11, slash = 0;
            for (; j < path->len; j++) slash += path->data[j] == '/';
            return slash == 1 && path->len > 4 && mem_eq(path->data + path->len - 4, ".sql", 4);
        }
    return 0;
}
