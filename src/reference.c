/* `vo reference`, all of it or by section (spec 160), and the help made from its command block. */
#include "vo.h"

#define MAX_SECS 96 /* (there are about 35; tests/reference_parts.py compares the list with the document) */

typedef struct Sec {
    char *at, *end; /* from its heading to the next heading of its level or above */
    Str *name;
    long parent; /* the section a subsection is in, or -1 */
} Sec;

static int starts(const char *p, const char *with)
{
    while (*with && *p == *with) p++, with++;
    return !*with;
}

static long sections(Sec *s)
{
    long n = 0, top = -1;
    int code = 0;
    for (char *p = (char *)ref_md; *p; p = doc_next_line(p)) {
        if (starts(p, "```")) code = !code;
        int sub = starts(p, "### ");
        if (code || n == MAX_SECS || (!sub && !starts(p, "## "))) continue;
        if (n && s[n - 1].parent >= 0) s[n - 1].end = p;
        if (!sub && top >= 0) s[top].end = p;
        char *name = p + (sub ? 4 : 3), *e = name;
        while (*e && *e != '\n') e++;
        s[n] = (Sec){p, (char *)ref_md + ref_md_len, str_new(name, e - name), sub ? top : -1};
        if (!sub) top = n;
        n++;
    }
    return n;
}

static long words(char *p, char *end)
{
    long n = 0;
    for (int in = 0; p < end; p++) {
        int space = *p == ' ' || *p == '\n' || *p == '\t';
        n += !space && !in;
        in = !space;
    }
    return n;
}

static int lower_of(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

/* 2: the heading is the name, 1: it contains it, 0: neither. ASCII letters in any case. */
static int fits(Str *heading, char *name)
{
    long n = cstr_len(name);
    for (long i = 0; n && i + n <= heading->len; i++) {
        long k = 0;
        while (k < n && lower_of(heading->data[i + k]) == lower_of(name[k])) k++;
        if (k == n) return n == heading->len ? 2 : 1;
    }
    return 0;
}

static Str *section_names(Sec *s, long n)
{
    SB *sb = sb_new();
    for (long i = 0; i < n; i++) {
        if (s[i].parent >= 0) continue;
        if (i) sb_cstr(sb, ", ");
        sb_str(sb, s[i].name);
    }
    return sb_finish(sb);
}

/* text as it is, or one record of the kind; the caller adds fields (`more`) in JSON. */
static void put(char *kind, Str *text, SB *more)
{
    if (!opt_json) {
        out_str(1, text);
        return;
    }
    SB *sb = sb_new();
    sb_cstr(sb, "{\"v\":1,\"kind\":\"");
    sb_cstr(sb, kind);
    sb_cstr(sb, "\",\"text\":");
    json_str_into(sb, text);
    if (more) sb_str(sb, sb_finish(more));
    sb_cstr(sb, "}\n");
    out_str(1, sb_finish(sb));
}

static void list_sections(Sec *s, long n)
{
    SB *sb = sb_new(), *more = sb_new();
    for (char *p = (char *)ref_md; p < s[0].at; p++) sb_byte(sb, *p);
    sb_cstr(more, ",\"sections\":[");
    if (!opt_json) sb_cstr(sb, "Sections, with their words. `vo reference NAME...` prints those you name; a part of a name is enough. Read one when "
                                "you need it, not all at the start.\n");
    for (long i = 0; i < n; i++) {
        int sub = s[i].parent >= 0;
        if (!opt_json) {
            sb_cstr(sb, !sub ? (i ? "\n  " : "  ") : s[i - 1].parent < 0 ? ": " : ", ");
            sb_str(sb, s[i].name);
            if (!sub) {
                sb_cstr(sb, " (");
                int_to_dec(sb, words(s[i].at, s[i].end));
                sb_byte(sb, ')');
            }
        }
        sb_cstr(more, i ? ",{\"name\":" : "{\"name\":");
        json_str_into(more, s[i].name);
        if (sub) {
            sb_cstr(more, ",\"in\":");
            json_str_into(more, s[s[i].parent].name);
        }
        sb_cstr(more, ",\"words\":");
        int_to_dec(more, words(s[i].at, s[i].end));
        sb_byte(more, '}');
    }
    if (!opt_json) sb_byte(sb, '\n');
    sb_byte(more, ']');
    put("reference", sb_finish(sb), more);
}

int cmd_reference(void)
{
    static Sec s[MAX_SECS];
    static char want[MAX_SECS];
    long n = sections(s);
    if (opt_list) {
        if (pos_n) usage_error(str_from_cstr("`reference --list` takes no section name."));
        list_sections(s, n);
        return 0;
    }
    if (!pos_n) {
        put("reference", str_new((char *)ref_md, ref_md_len), 0);
        return 0;
    }
    for (long a = 0; a < pos_n; a++) {
        char *name = ((char **)pos_args)[a];
        int best = 0;
        for (long i = 0; i < n; i++)
            if (fits(s[i].name, name) > best) best = fits(s[i].name, name);
        if (!best)
            usage_error(msg("No section of the reference has `$1` in its name. Sections: $2.", str_from_cstr(name),
                            section_names(s, n), 0));
        for (long i = 0; i < n; i++) want[i] |= fits(s[i].name, name) == best;
    }
    SB *sb = sb_new();
    char *done = (char *)ref_md;
    for (long i = 0; i < n; i++) {
        if (!want[i] || s[i].at < done) continue; /* (a subsection of one that is printed) */
        for (char *p = s[i].at; p < s[i].end; p++) sb_byte(sb, *p);
        done = s[i].end;
    }
    put("reference", sb_finish(sb), 0);
    return 0;
}

/* `vo --help` (cmd 0) and `vo COMMAND --help`: the lines of the reference's command block. */
int cmd_help(char *cmd)
{
    char *p = (char *)ref_md;
    while (!starts(p, "vo check     ")) p = doc_next_line(p);
    SB *sb = sb_new();
    for (; !starts(p, "```"); p = doc_next_line(p)) {
        char *w = p + 3;
        long k = 0;
        while (cmd && cmd[k] && w[k] == cmd[k]) k++;
        if (cmd && (cmd[k] || (w[k] != ' ' && w[k] != '\n'))) continue;
        for (char *q = p; q < doc_next_line(p); q++) sb_byte(sb, *q);
    }
    if (!cmd)
        sb_cstr(sb, "\nvo COMMAND --help shows one command, vo reference --list how to begin with the language.\n");
    put("help", sb_finish(sb), 0);
    return 0;
}
