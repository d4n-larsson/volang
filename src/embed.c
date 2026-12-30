/* Spec 111: files embedded in a program, `embed(PATH) -> str` and `embed_bytes(PATH) -> bytes`.
 *
 * The checker reads each file once (embed_load) and the call becomes its value: `embed` an N_STR literal
 * (NF_CONST, so a constant, a `sql(...)` or a template may take it), `embed_bytes` keeps the bytes in the
 * call's N_E for the builtin to return. Nothing is read at run time and no effect is needed.
 *
 * A path is relative to the directory of the file that names it, and the file must lie, links
 * resolved, inside the entry file's git repository (entry_repo), or the entry's directory without one.
 * Package files cannot embed (a pin covers only .vo files). Every file a check embedded is listed in
 * em_list, in check order: `vo build` carries them (K_EMBED records), the program's fingerprint covers
 * them, and `vo impact` maps a diff of one to the items that embed it. A built program takes its files
 * from the payload (em_app) instead of the disk.
 *
 * Spec 147: `embed_dir(PATH, ENDINGS) -> map[str, bytes]` is embed_bytes of each file under a folder whose name has
 * one of the endings, so all of the above holds for each (embed_folder); the call's N_E keeps them. */
#include "vo.h"

#define EM_MAX (16L << 20)
#define EM_TOTAL (64L << 20)
#define EM_FILES 1000 /* in one folder */
#define M_WHAT "`$1` embeds files inside the entry file's git repository (not one at or above the home directory), or inside the entry's directory without one: "

typedef struct {
    Str *path;  /* as the loader would name it: the naming file's directory and PATH */
    Str *real;  /* resolved (0 in a built program) */
    Str *bytes; /* the content */
    long file;  /* the call's file and start, for vo impact */
    long start;
    int first;  /* the first with this path: counted and carried once */
} Embed;

typedef struct { /* spec 147: an embedded folder, for vo impact (a file that is gone is in no list) */
    Str *real;
    Vec *endings;
    long file;
    long start;
} Folder;

static Vec *em_list; /* this check's embedded files (Embed *) */
static Vec *em_folders; /* this check's embedded folders (Folder *) */
static Vec *em_app;  /* a built program's: path, bytes, path, bytes... */
static Vec *em_changed; /* vo impact: the Embed entries a diff changes */

/* A new check: nothing embedded yet. */
void embed_begin(void)
{
    em_list = vec_new();
    em_folders = vec_new();
    em_changed = 0;
}

/* A built executable's embedded file (src/build.c app_register). */
void embed_add_app(Str *path, Str *bytes)
{
    if (!em_app) em_app = vec_new();
    vec_push(em_app, path);
    vec_push(em_app, bytes);
}

/* The bytes of the regular file at path, at most EM_MAX, or 0 with *why set. The file is opened once and
 * judged by what was opened: its real path (/proc/self/fd) must lie under bound, so a link or a pipe
 * swapped in after the check is not read (security review of spec 111, finding 4). *real gets that path. */
static Str *em_read(Str *path, Str *bound, Str **real, char **why)
{
    long fd = sys_open(path->data, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        *why = fd == -2 || fd == -20 ? "missing" : "unreadable"; /* ENOENT, ENOTDIR */
        return 0;
    }
    SB *sb = sb_new();
    sb_cstr(sb, "/proc/self/fd/");
    int_to_dec(sb, fd);
    Str *link = sb_finish(sb);
    char *buf = alloc(4097);
    long n = sys_readlink(link->data, buf, 4096);
    Str *at = n > 0 ? str_new(buf, n) : 0;
    long stx[32]; /* struct statx */
    long r = vo_syscall5(SYS_statx, fd, (long)"", 0x1000 /* AT_EMPTY_PATH */, 0x201 /* STATX_TYPE | STATX_SIZE */, (long)stx);
    long mode = *(uint16_t *)((char *)stx + 28) & 0170000;
    long size = *(long *)((char *)stx + 40);
    Str *bytes = 0;
    *why = !at || r < 0 ? "unreadable" : !path_under(at, bound) ? "outside" : mode != 0100000 ? "not a file"
         : size > EM_MAX ? "too large" : 0;
    if (!*why) {
        char *data = alloc(size + 1);
        long got = 0, k = 1;
        while (got <= size && (k = sys_read((int)fd, data + got, size + 1 - got)) > 0) got += k;
        if (k < 0 || got > size) *why = "unreadable"; /* (it grew while read) */
        else bytes = str_new(data, got);
    }
    sys_close((int)fd);
    *real = at;
    return bytes;
}

/* E0218 at the call's argument. */
static Diag *em_err(Node *call, Str *message)
{
    return ck_err("E0218", vec_get(call->b.v, 0), message);
}

/* The directory of a file, with its `/` (f->dir is the entry's for a file of tests/, whose imports start there). */
static Str *em_dir(FileRec *f)
{
    long n = f->path->len;
    while (n > 0 && f->path->data[n - 1] != '/') n--;
    return str_new(f->path->data, n);
}

/* A NUL would end the path the system opens early (security review of spec 111, finding 1). */
static int em_control(Str *rel)
{
    for (long i = 0; i < rel->len; i++)
        if ((unsigned char)rel->data[i] < 0x20 || rel->data[i] == 0x7f) return 1;
    return 0;
}

/* The content of the file rel names for this call (as_text: `embed`, which needs UTF-8), registered in
 * em_list; 0 after reporting E0218. */
Str *embed_load(Node *call, Str *rel, int as_text)
{
    Str *name = call->a.n->a.s; /* embed or embed_bytes */
    FileRec *f = file_get((int)call->file);
    if (f->std) return 0;
    if (f->pkg || pkg_of_path(f->path)) {
        em_err(call, msg("`$1` is not available in a package: a package's pin covers only its .vo files.", name, 0, 0));
        return 0;
    }
    if (em_control(rel)) {
        em_err(call, msg("`$1` takes a path without control characters.", name, 0, 0));
        return 0;
    }
    if (!rel->len || rel->data[0] == '/') {
        em_err(call, msg("`$1` takes a path relative to this file's directory, and `$2` is not one.", name, rel, 0));
        return 0;
    }
    Str *dir = em_dir(f), *path = str_join2(dir, rel);
    Str *real = 0, *bytes = 0;
    char *why = 0;
    if (ld_app) { /* spec 034: a built program reads nothing from the disk */
        for (long i = 0; em_app && i + 1 < em_app->n; i += 2)
            if (str_eq(vec_get(em_app, i), path)) bytes = vec_get(em_app, i + 1);
        if (!bytes) why = "missing";
    } else {
        Str *bound = entry_repo();
        if (!bound) bound = entry_tree();
        Str *planned = rt_resolve(path); /* links followed, whether or not the file exists, so a path out of
                                            the bound is "outside" either way (review, finding 3) */
        if (!planned || !bound || !path_under(planned, bound)) why = "outside";
        else bytes = em_read(path, bound, &real, &why);
    }
    long total = bytes ? bytes->len : 0; /* (review, finding 5) */
    int first = 1;
    for (long i = 0; bytes && em_list && i < em_list->n; i++) {
        Embed *o = vec_get(em_list, i);
        if (str_eq(o->path, path)) first = 0;
        else if (o->first) total += o->bytes->len;
    }
    if (total > EM_TOTAL) {
        em_err(call, msg("`$1` would make the program embed more than 64 MiB in all.", name, 0, 0));
        return 0;
    }
    if (!bytes) {
        if (cstr_eq(why, "outside"))
            em_err(call, msg(M_WHAT "`$2` is outside it (links followed).", name, rel, 0));
        else if (cstr_eq(why, "missing"))
            em_err(call, msg("`$1` cannot find `$2`: there is no such file in `$3`.", name, rel, dir->len ? dir : str_from_cstr("./")));
        else if (cstr_eq(why, "not a file"))
            em_err(call, msg("`$1` embeds a file, and `$2` is not one.", name, rel, 0));
        else if (cstr_eq(why, "too large"))
            em_err(call, msg("`$1` embeds at most 16 MiB per file, and `$2` is larger.", name, rel, 0));
        else
            em_err(call, msg("`$1` cannot read `$2`.", name, rel, 0));
        return 0;
    }
    if (as_text && utf8_validate(bytes->data, bytes->len) >= 0) {
        Diag *d = em_err(call, msg("`$1` is not UTF-8 text: embed it as bytes with `embed_bytes`.", rel, 0, 0));
        if (!const_checking()) /* (a constant cannot be bytes) */
            diag_add_fix(d, (int)call->file, call->a.n->start, call->a.n->end, str_from_cstr("embed_bytes"));
        return 0;
    }
    Embed *e = alloc(sizeof(Embed));
    e->path = path;
    e->real = real;
    e->bytes = bytes;
    e->file = call->file;
    e->start = call->start;
    e->first = first;
    if (!em_list) em_list = vec_new();
    vec_push(em_list, e);
    return bytes;
}

/* ---- spec 147: a folder ---- */

/* Whether the file at rel in an embedded folder is one of its files: an ending of the list, and no name on the
 * way that begins with `.`. */
static int em_wanted(Str *rel, Vec *endings)
{
    for (long i = 0; i < rel->len; i++)
        if ((rel->data[i] == '.' || rel->data[i] == '/') && (!i || rel->data[i - 1] == '/')) return 0; /* (`//`: a path another embed wrote) */
    for (long i = 0; i < endings->n; i++) {
        Str *e = ((Node *)vec_get(endings, i))->a.s;
        if (rel->len > e->len + 1 && rel->data[rel->len - e->len - 1] == '.' &&
            rel->data[rel->len - e->len - 2] != '/' && mem_eq(rel->data + rel->len - e->len, e->data, e->len))
            return 1;
    }
    return 0;
}

/* The names under dir/prefix that em_wanted takes, into out; the folders there into todo (as "a/b/"). 0 after
 * reporting E0218: a link, a name that is not UTF-8, a folder that cannot be read. */
static int em_scan(Node *call, Str *dir, Str *prefix, Vec *endings, Vec *todo, Vec *out)
{
    Str *at = str_join2(dir, prefix);
    long fd = sys_open(at->data, O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) {
        em_err(call, msg("`embed_dir` cannot read the folder `$1`.", at, 0, 0));
        return 0;
    }
    static char buf[32768];
    int ok = 1;
    long got;
    while (ok && (got = sys_getdents64((int)fd, buf, 32768)) != 0) {
        if (got < 0) { /* a part of the folder is not the folder */
            em_err(call, msg("`embed_dir` cannot read the folder `$1`.", at, 0, 0));
            ok = 0;
        }
        for (long off = 0; ok && off < got;) {
            char *name = buf + off + 19; /* linux_dirent64: reclen at 16, name at 19 */
            off += *(uint16_t *)(buf + off + 16);
            if (name[0] == '.') continue;
            Str *rel = str_join2_c(prefix, name);
            if (utf8_validate(rel->data, rel->len) >= 0) {
                em_err(call, msg("`embed_dir` needs file names in UTF-8, and one in `$1` is not.", at, 0, 0));
                ok = 0;
                break;
            }
            long stx[32]; /* struct statx */
            long r = vo_syscall5(SYS_statx, fd, (long)name, 0x100 /* AT_SYMLINK_NOFOLLOW */, 1 /* STATX_TYPE */, (long)stx);
            long mode = r < 0 ? 0 : *(uint16_t *)((char *)stx + 28) & 0170000;
            if (mode == 0120000) {
                em_err(call, msg("`embed_dir` follows no links, and `$1` is one: put the file itself in the folder.",
                                 str_join2(dir, rel), 0, 0));
                ok = 0;
            } else if (mode == 0040000) {
                vec_push(todo, str_join2_c(rel, "/"));
            } else if (em_wanted(rel, endings)) {
                vec_push(out, rel);
            }
        }
    }
    sys_close((int)fd);
    return ok;
}

/* The files of the folder rel whose names have one of the endings (N_STR nodes): a vec of name, bytes, name,
 * bytes... in the order of the names, each registered as embed_bytes would; 0 after reporting E0218. */
Vec *embed_folder(Node *call, Str *rel, Vec *endings)
{
    for (long i = 0; i < endings->n; i++) {
        Str *e = ((Node *)vec_get(endings, i))->a.s;
        int bad = !e->len || e->data[0] == '.';
        for (long j = 0; j < e->len; j++) bad |= e->data[j] == '/' || e->data[j] == '*';
        if (bad) {
            ck_err("E0218", vec_get(endings, i), msg("An ending is what follows the `.` in a file's name, such as `\"js\"`, and `$1` is not one.", e, 0, 0));
            return 0;
        }
    }
    while (rel->len > 1 && rel->data[rel->len - 1] == '/') rel = str_new(rel->data, rel->len - 1);
    FileRec *f = file_get((int)call->file);
    Str *base = str_join2_c(rel, "/"), *dir = str_join2(em_dir(f), base);
    Vec *names = vec_new();
    if (f->pkg || pkg_of_path(f->path) || em_control(rel) || !rel->len || rel->data[0] == '/') {
        embed_load(call, rel, 0); /* (its errors) */
        return 0;
    }
    if (ld_app) {
        for (long i = 0; em_app && i + 1 < em_app->n; i += 2) {
            Str *p = vec_get(em_app, i);
            if (p->len <= dir->len || !mem_eq(p->data, dir->data, dir->len)) continue;
            Str *name = str_new(p->data + dir->len, p->len - dir->len);
            if (em_wanted(name, endings)) vec_push(names, name);
        }
    } else {
        Str *bound = entry_repo(), *real = rt_resolve(dir);
        if (!bound) bound = entry_tree();
        if (!real || !bound || !path_under(real, bound)) {
            em_err(call, msg(M_WHAT "`$2` is outside it (links followed).", call->a.n->a.s, rel, 0));
            return 0;
        }
        Vec *todo = vec_new();
        vec_push(todo, str_from_cstr(""));
        for (long i = 0; i < todo->n; i++)
            if (!em_scan(call, dir, vec_get(todo, i), endings, todo, names)) return 0;
        Folder *d = alloc(sizeof(Folder));
        *d = (Folder){real, endings, call->file, call->start};
        vec_push(em_folders, d);
    }
    if (!names->n || names->n > EM_FILES) {
        em_err(call, names->n ? msg("`embed_dir` embeds at most 1000 files, and `$1` has $2.", rel, int_to_str(names->n), 0)
                              : msg("`embed_dir` finds no file with these endings in `$1`.", rel, 0, 0));
        return 0;
    }
    for (long i = 1; i < names->n; i++) /* (insertion: at most EM_FILES) */
        for (long j = i; j > 0 && str_cmp(names->data[j - 1].p, names->data[j].p) > 0; j--) {
            W t = names->data[j];
            names->data[j] = names->data[j - 1];
            names->data[j - 1] = t;
        }
    Vec *files = vec_new();
    for (long i = 0; i < names->n; i++) {
        Str *bytes = embed_load(call, str_join2(base, vec_get(names, i)), 0);
        if (!bytes) return 0;
        vec_push(files, vec_get(names, i));
        vec_push(files, bytes);
    }
    return files;
}

/* The map of embed_folder's files: a new one for each call, since the program may change it. */
Map *embed_map(Vec *files)
{
    Map *m = map_new();
    GC_ROOT(&m);
    for (long i = 0; i + 1 < files->n; i += 2) map_set(m, files->data[i].i, files->data[i + 1].i, t_str);
    GC_UNROOT(1);
    return m;
}

/* The program fingerprint's part (src/replay.c rp_fingerprint): each embedded file's path and bytes. */
long embed_fingerprint(long h)
{
    for (long i = 0; em_list && i < em_list->n; i++) {
        Embed *e = vec_get(em_list, i);
        h = fnv_bytes(h, e->path->data, e->path->len);
        h = fnv_bytes(h, e->bytes->data, e->bytes->len);
    }
    return h;
}

/* vo build: one K_EMBED record and its K_BYTES per embedded file, each path once. */
void embed_build_put(void (*put)(SB *, long, char *, long), SB *sb, long k_embed, long k_bytes)
{
    for (long i = 0; em_list && i < em_list->n; i++) {
        Embed *e = vec_get(em_list, i);
        if (!e->first) continue;
        put(sb, k_embed, e->path->data, e->path->len);
        put(sb, k_bytes, e->bytes->data, e->bytes->len);
    }
}

/* vo impact: 1 when the diff's path names an embedded file (its entries go to em_changed). */
int embed_diff_path(Str *path)
{
    int any = 0;
    Str *root = entry_repo(), *whole = root ? msg("$1/$2", root, path, 0) : 0;
    long fd = whole ? sys_open(whole->data, 0x200000 | 0x80000 /* O_PATH, O_CLOEXEC */) : -1; /* a file at that path from the root: only it */
    if (fd >= 0) sys_close((int)fd);
    for (long i = 0; em_list && i < em_list->n; i++) {
        Embed *e = vec_get(em_list, i);
        if (!e->real || !(fd >= 0 ? str_eq(e->real, whole) : path_suffix_match(e->real, path))) continue;
        if (!em_changed) em_changed = vec_new();
        vec_push(em_changed, e);
        any = 1;
    }
    for (long i = 0; !any && whole && em_folders && i < em_folders->n; i++) { /* spec 147: a file that is gone from a folder */
        Folder *d = vec_get(em_folders, i);
        long n = d->real->len;
        if (whole->len <= n + 1 || !path_under(whole, d->real) ||
            !em_wanted(str_new(whole->data + n + 1, whole->len - n - 1), d->endings)) continue;
        Embed *e = alloc(sizeof(Embed));
        *e = (Embed){whole, whole, 0, d->file, d->start, 0};
        if (!em_changed) em_changed = vec_new();
        vec_push(em_changed, e);
        any = 1;
    }
    return any;
}

/* vo impact: 1 when an embedded file the diff changed is named in file between start and end. */
int embed_changed_in(long file, long start, long end)
{
    for (long i = 0; em_changed && i < em_changed->n; i++) {
        Embed *e = vec_get(em_changed, i);
        if (e->file == file && e->start >= start && e->start < end) return 1;
    }
    return 0;
}
