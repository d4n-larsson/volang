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
 * from the payload (em_app) instead of the disk. */
#include "vo.h"

#define EM_MAX (16L << 20)
#define M_WHAT "`$1` embeds files inside the git repository of the program's entry file (or the entry's directory, without one): "

typedef struct {
    Str *path;  /* as the loader would name it: the naming file's directory and PATH */
    Str *real;  /* resolved (0 in a built program) */
    Str *bytes; /* the content */
    long file;  /* the call's file and start, for vo impact */
    long start;
} Embed;

static Vec *em_list; /* this check's embedded files (Embed *) */
static Vec *em_app;  /* a built program's: path, bytes, path, bytes... */
static Vec *em_changed; /* vo impact: the Embed entries a diff changes */

/* A new check: nothing embedded yet. */
void embed_begin(void)
{
    em_list = vec_new();
    em_changed = 0;
}

/* A built executable's embedded file (src/build.c app_register). */
void embed_add_app(Str *path, Str *bytes)
{
    if (!em_app) em_app = vec_new();
    vec_push(em_app, path);
    vec_push(em_app, bytes);
}

/* The bytes of a regular file of at most EM_MAX bytes, or 0 with *why set. */
static Str *em_read(Str *path, char **why)
{
    long fd = sys_open(path->data, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        *why = "missing";
        return 0;
    }
    long stx[32]; /* struct statx */
    long r = vo_syscall5(SYS_statx, fd, (long)"", 0x1000 /* AT_EMPTY_PATH */, 0x1 /* STATX_TYPE */, (long)stx);
    long mode = *(uint16_t *)((char *)stx + 28) & 0170000;
    long size = r < 0 ? -1 : sys_file_size((int)fd);
    sys_close((int)fd);
    if (r < 0 || size < 0) {
        *why = "unreadable";
        return 0;
    }
    if (mode != 0100000) {
        *why = "not a file";
        return 0;
    }
    if (size > EM_MAX) {
        *why = "too large";
        return 0;
    }
    char *text;
    long n = read_whole_file(path->data, &text);
    if (n < 0) {
        *why = "unreadable";
        return 0;
    }
    if (n > EM_MAX) {
        *why = "too large";
        return 0;
    }
    return str_new(text, n);
}

/* E0218 at the call's argument. */
static Diag *em_err(Node *call, Str *message)
{
    return ck_err("E0218", vec_get(call->b.v, 0), message);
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
    if (!rel->len || rel->data[0] == '/') {
        em_err(call, msg("`$1` takes a path relative to this file's directory, and `$2` is not one.", name, rel, 0));
        return 0;
    }
    Str *path = str_join2(f->dir, rel);
    Str *real = 0, *bytes = 0;
    char *why = 0;
    if (ld_app) { /* spec 034: a built program reads nothing from the disk */
        for (long i = 0; em_app && i + 1 < em_app->n; i += 2)
            if (str_eq(vec_get(em_app, i), path)) bytes = vec_get(em_app, i + 1);
        if (!bytes) why = "missing";
    } else {
        long fd = sys_open(path->data, O_PATH | O_CLOEXEC);
        if (fd >= 0) sys_close((int)fd);
        real = fd >= 0 ? rt_resolve(path) : 0;
        Str *bound = entry_repo();
        if (!bound) bound = entry_tree();
        if (fd < 0) why = "missing";
        else if (!real || !bound || !path_under(real, bound)) why = "outside";
        else bytes = em_read(path, &why);
    }
    if (!bytes) {
        if (cstr_eq(why, "outside"))
            em_err(call, msg(M_WHAT "`$2` is outside it (links followed).", name, rel, 0));
        else if (cstr_eq(why, "missing"))
            em_err(call, msg("`$1` cannot find `$2`: there is no such file in `$3`.", name, rel, f->dir->len ? f->dir : str_from_cstr("./")));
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
        diag_add_fix(d, (int)call->file, call->a.n->start, call->a.n->end, str_from_cstr("embed_bytes"));
        return 0;
    }
    Embed *e = alloc(sizeof(Embed));
    e->path = path;
    e->real = real;
    e->bytes = bytes;
    e->file = call->file;
    e->start = call->start;
    if (!em_list) em_list = vec_new();
    vec_push(em_list, e);
    return bytes;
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
        int seen = 0;
        for (long j = 0; j < i && !seen; j++) seen = str_eq(((Embed *)vec_get(em_list, j))->path, e->path);
        if (seen) continue;
        put(sb, k_embed, e->path->data, e->path->len);
        put(sb, k_bytes, e->bytes->data, e->bytes->len);
    }
}

/* vo impact: 1 when the diff's path names an embedded file (its entries go to em_changed). */
int embed_diff_path(Str *path)
{
    int any = 0;
    for (long i = 0; em_list && i < em_list->n; i++) {
        Embed *e = vec_get(em_list, i);
        if (!e->real || !path_suffix_match(e->real, path)) continue;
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
