/* `vo init [TEMPLATE]` (spec 096): writes a template's files, embedded from templates/ by tools/embed.py,
 * into the current directory. Every target is checked first: anything there (a link included) is T0016
 * and nothing is written. A write that fails removes what this run wrote and made: T0009. */
#include "vo.h"

#define MAX_TPL_FILES 32 /* ponytail: a template's files beyond this are left out; tests/init_templates.py compares
                            * every written tree with templates/, so a bigger template fails there first */
#define MAX_PATH 256

static void copy_path(char *d, const char *s) /* (paths in templates/ are short: tools/embed.py's tree) */
{
    long n = cstr_len((char *)s);
    if (n >= MAX_PATH) n = MAX_PATH - 1;
    memcpy(d, s, n);
    d[n] = 0;
}

static long lstat_mode(char *path) /* the file type bits, without following a link; -1: nothing there */
{
    long st[32]; /* struct statx: stx_mode, u16 at 28 */
    if (vo_syscall5(SYS_statx, AT_FDCWD, (long)path, 0x100 /* AT_SYMLINK_NOFOLLOW */, 1 /* STATX_TYPE */,
                    (long)st) < 0)
        return -1;
    return *(uint16_t *)((char *)st + 28) & 0170000;
}

/* The line of templates/list naming `name` (its start, and the end of its first word), or 0. */
static const char *template_line(Str *name, long *word_end)
{
    for (const char *p = template_list; *p;) {
        long w = 0;
        while (p[w] && p[w] != ' ' && p[w] != '\n') w++;
        if (w == name->len && !memcmp(p, name->data, w)) {
            *word_end = w;
            return p;
        }
        while (*p && *p++ != '\n') {}
    }
    return 0;
}

static Str *template_names(void) /* "hello, web" */
{
    SB *sb = sb_new();
    for (const char *p = template_list; *p;) {
        if (p != template_list) sb_cstr(sb, ", ");
        while (*p && *p != ' ' && *p != '\n') sb_byte(sb, *p++);
        while (*p && *p++ != '\n') {}
    }
    return sb_finish(sb);
}

static int cmd_init_list(void)
{
    if (!opt_json) {
        out_cstr(1, (char *)template_list);
        return 0;
    }
    for (const char *p = template_list; *p;) {
        long w = 0, d, e;
        while (p[w] && p[w] != ' ' && p[w] != '\n') w++;
        for (d = w; p[d] == ' '; d++) {}
        for (e = d; p[e] && p[e] != '\n'; e++) {}
        SB *sb = sb_new();
        sb_cstr(sb, "{\"v\":1,\"kind\":\"template\",\"name\":");
        json_str_into(sb, str_new((char *)p, w));
        sb_cstr(sb, ",\"description\":");
        json_str_into(sb, str_new((char *)p + d, e - d));
        sb_cstr(sb, "}\n");
        out_str(1, sb_finish(sb));
        p += e + (p[e] == '\n');
    }
    return 0;
}

/* The next commands: the header comment lines of src/main.vo that start with "#   ", without it. */
static void print_next(const char *main_vo)
{
    int first = 1;
    for (const char *p = main_vo; *p == '#';) {
        const char *e = p;
        while (*e && *e != '\n') e++;
        if (e - p > 4 && !memcmp(p, "#   ", 4)) {
            out_cstr(1, first ? "next: " : "      ");
            out_str(1, str_new((char *)p + 4, e - p - 4));
            out_cstr(1, "\n");
            first = 0;
        }
        p = e + (*e == '\n');
    }
}

int cmd_init(void)
{
    if (opt_list) {
        if (pos_n) usage_error(str_from_cstr("`init --list` takes no template name."));
        return cmd_init_list();
    }
    if (pos_n > 1) usage_error(str_from_cstr("`init` takes at most one template name; it writes into the current directory."));
    Str *name = str_from_cstr(pos_n ? ((char **)pos_args)[0] : "hello");
    long w;
    if (!template_line(name, &w)) /* (only the names in templates/list) */
        usage_error(msg("Unknown template `$1`. Templates: $2.", name, template_names(), 0));
    const StdFile *files[MAX_TPL_FILES];
    long n = 0;
    for (const StdFile *f = template_files; f->path; f++)
        if (!memcmp(f->path, name->data, name->len) && f->path[name->len] == '/' && n < MAX_TPL_FILES) files[n++] = f;
    /* check: every file target and every directory on the way that is not a directory */
    char taken[MAX_TPL_FILES][MAX_PATH];
    long n_taken = 0;
    for (long i = 0; i < n; i++) {
        char path[MAX_PATH];
        copy_path(path, files[i]->path + name->len + 1);
        long m = -1;
        for (char *s = path; *s && (m < 0 || m == 0040000); s++) {
            if (*s != '/') continue;
            *s = 0; /* a file or a link where a directory goes: named as such */
            if ((m = lstat_mode(path)) < 0 || m == 0040000) *s = '/';
        }
        if (m < 0 || m == 0040000) m = lstat_mode(path);
        if (m < 0) continue;
        long k = 0;
        while (k < n_taken && !cstr_eq(taken[k], path)) k++;
        if (k == n_taken) copy_path(taken[n_taken++], path);
    }
    if (n_taken) {
        SB *sb = sb_new();
        for (long k = 0; k < n_taken; k++) {
            sb_cstr(sb, k ? ", `" : "`");
            sb_cstr(sb, taken[k]);
            sb_cstr(sb, "`");
        }
        toolchain_error((int)opt_json, (int)report_fd, "T0016",
                        msg("`vo init` would overwrite $1: nothing was written. Run it in an empty directory, "
                            "or move those files away.",
                            sb_finish(sb), 0, 0),
                        0);
        return EXIT_CHECK;
    }
    /* write, recording what this run made */
    char made_dirs[MAX_TPL_FILES][MAX_PATH], made_files[MAX_TPL_FILES][MAX_PATH];
    long n_dirs = 0, n_files = 0;
    char *failed = 0;
    for (long i = 0; i < n && !failed; i++) {
        char *path = made_files[n_files];
        copy_path(path, files[i]->path + name->len + 1);
        for (char *s = path; *s; s++) {
            if (*s != '/') continue;
            *s = 0;
            if (lstat_mode(path) < 0) {
                if (vo_syscall3(SYS_mkdirat, AT_FDCWD, (long)path, 0755) < 0) failed = path;
                else copy_path(made_dirs[n_dirs++], path);
            }
            *s = '/';
            if (failed) break;
        }
        if (failed) break;
        long fd = open_tmp(str_from_cstr(path)); /* O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW, 0644 */
        if (fd < 0) {
            failed = path;
            break;
        }
        n_files++;
        if (write_checked((int)fd, (char *)files[i]->text, files[i]->len) | (sys_close((int)fd) < 0)) failed = path;
    }
    if (failed) {
        Str *p = str_from_cstr(failed);
        while (n_files) sys_unlink(made_files[--n_files]);
        while (n_dirs) vo_syscall3(SYS_unlinkat, AT_FDCWD, (long)made_dirs[--n_dirs], 0x200 /* AT_REMOVEDIR */);
        toolchain_error((int)opt_json, (int)report_fd, "T0009", msg("Cannot write `$1`.", p, 0, 0), p);
        return EXIT_OUTPUT;
    }
    if (opt_json) {
        SB *sb = sb_new();
        sb_cstr(sb, "{\"v\":1,\"kind\":\"init\",\"template\":");
        json_str_into(sb, name);
        sb_cstr(sb, ",\"files\":[");
        for (long i = 0; i < n; i++) {
            if (i) sb_byte(sb, ',');
            json_str_into(sb, str_from_cstr(made_files[i]));
        }
        sb_cstr(sb, "]}\n");
        out_str(1, sb_finish(sb));
        return 0;
    }
    const char *main_vo = "";
    for (long i = 0; i < n; i++) {
        out_cstr(1, "wrote ");
        out_cstr(1, made_files[i]);
        out_cstr(1, "\n");
        if (cstr_eq(made_files[i], "src/main.vo")) main_vo = files[i]->text;
    }
    print_next(main_vo);
    return 0;
}
