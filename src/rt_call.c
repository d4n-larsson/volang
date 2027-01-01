/* Builtin dispatch: runs a builtin call on its argument values (ids: check_expr.c; ported from
 * src/rt_call.s, spec 008). The assembly's jump table `btab` is a switch over the same ids, bounded
 * by B_LAST.
 * ponytail: the bytecode engine reaches most builtins through builtin_call (cur_node, the effect
 * check, the switch), so builtin-heavy code gains little from spec 004; len, push and has have
 * their own instructions. Upgrade: more dedicated instructions where measurements show they pay. */
#include "vo.h"

enum {
    BU_PRINT = 1, BU_WRITE, BU_EPRINT, BU_READ_LINE, BU_READ_ALL, BU_READ_FILE, BU_WRITE_FILE, BU_ARGS,
    BU_EXIT, BU_NOW, BU_STR, BU_INT, BU_FLOAT, BU_PARSE_INT, BU_PARSE_FLOAT, BU_LEN,
    BU_SLICE, BU_FIND, BU_SPLIT, BU_JOIN, BU_TRIM, BU_CHARS, BU_PUSH, BU_POP,
    BU_SORT, BU_HAS, BU_REMOVE, BU_KEYS, BU_EXPECT, BU_EXPECT_EQ, BU_OK, BU_ERR,
    BU_ABS, BU_MIN, BU_MAX, BU_UPPER, BU_LOWER, BU_ORD, BU_CHR, BU_ENV, BU_RANDOM_INT,
    BU_SORT_BY, BU_MAP, BU_FILTER, BU_FOLD, BU_ANY, BU_ALL, BU_TODO, BU_ASSUME, BU_REQ_FAIL,
    BU_ENS_FAIL, BU_FLOAT_TEXT, BU_HTTP_EXCHANGE, BU_TEXT_FLOAT, BU_GET_OR, BU_SERVE_LISTEN, BU_SERVE_NEXT,
    BU_SERVE_REPLY, BU_SERVE_CALL, BU_HTTP_PART, BU_COLL, BU_CONCURRENT_MAP, BU_FS, BU_RUN, BU_HTTPS,
    BU_MATH, BU_MATH_INT, BU_BYTES_OF_TEXT, BU_TEXT_OF_BYTES, BU_BYTES_OF_INTS, BU_INTS_OF_BYTES, BU_BYTES_HEX,
    BU_BYTES_UNHEX, BU_BYTES_B64, BU_BYTES_UNB64, BU_STDIN_BYTES, BU_STDOUT_BYTES, BU_FSB, BU_RUN_BYTES, BU_RAW_TEXT, BU_SLEEP,
    BU_FORMAT, BU_FMT_PIECE, BU_RE_COMPILE, BU_RE, BU_RE_REPL,
    BU_SQL_OPEN, BU_SQL_CLOSE, BU_SQL_EXEC, BU_SQL_QUERY, BU_SQL_TX, BU_SQL_PREPARE, BU_SERVE_WORKERS, BU_TO_JSON, BU_FROM_JSON, BU_JSON_FIELDS, BU_JSON_TEXT,
    BU_JSON_PARSE, BU_JSON_WRITE, BU_BYTE_AT, BU_HTTP_TIMEOUT, BU_MAP_ERR,
    BU_SHA256, BU_HMAC_SHA256, BU_PBKDF2, BU_BYTES_SAME, BU_ENTROPY,
    BU_TCP, BU_TCP_IO,
    BU_FS_BLOCK, BU_FS_LINES, BU_PROC_START, BU_PROC, BU_BITS, BU_WORKER,
    BU_TZ, BU_LOCAL_TZ, BU_LOG, BU_METRIC, BU_WS, BU_SERVE_TAKE,
    BU_IMAGE, BU_SERVE_HOLD, BU_SERVE_BACKGROUND, BU_SERVE_HELD, BU_SERVE_TEARDOWN, BU_SERVE_STOPPING,
    BU_SERVE_ROOMS, BU_ROOM_STATE, BU_MIGRATION_SET, BU_SQL_SCRIPT, BU_TLS_LOAD, BU_GUNZIP, BU_ANCHOR, BU_RUN_DETACHED, BU_STARTED, BU_TEXT_WIDTH, BU_CLONE, BU_VALUE_OR, BU_ADVANCE, BU_EMBED, BU_EMBED_BYTES, BU_TEXT_CELLS, BU_TEXT_LETTER, BU_MATRIX, BU_SHA1, BU_HMAC_SHA1, BU_BYTES_LOSSY, BU_BYTES_BE, BU_BYTES_UNBE, BU_TCP_WAIT, BU_ED25519_PUBLIC, BU_ED25519_SIGN, BU_ED25519_VERIFY, BU_SELF_SIGNED, BU_EMBED_DIR, BU_SHARED_TAKE, BU_SEAL, BU_UNSEAL, BU_GZIP, BU_FIND_FROM, BU_BYTES_LE, BU_BYTES_UNLE, BU_FLOAT_BITS, BU_BITS_FLOAT, BU_RECORD_VALUES, BU_FLUSH, BU_ELAPSED, BU_STDIN_LINE, BU_EXPECT_OK, BU_CANVAS, BU_WINDOW
};
_Static_assert(BU_WINDOW == B_LAST && BU_WINDOW == B_WINDOW && BU_CANVAS == B_CANVAS && BU_EXPECT_OK == B_EXPECT_OK && BU_STDIN_LINE == B_STDIN_LINE && BU_ELAPSED == B_ELAPSED && BU_FLUSH == B_FLUSH && BU_RECORD_VALUES == B_RECORD_VALUES && BU_BITS_FLOAT == B_BITS_FLOAT && BU_FLOAT_BITS == B_FLOAT_BITS && BU_BYTES_UNLE == B_BYTES_UNLE && BU_BYTES_LE == B_BYTES_LE && BU_FIND_FROM == B_FIND_FROM && BU_GZIP == B_GZIP && BU_UNSEAL == B_UNSEAL && BU_SHARED_TAKE == B_SHARED_TAKE && BU_EMBED_DIR == B_EMBED_DIR && BU_SELF_SIGNED == B_SELF_SIGNED && BU_ED25519_VERIFY == B_ED25519_VERIFY && BU_ED25519_SIGN == B_ED25519_SIGN && BU_ED25519_PUBLIC == B_ED25519_PUBLIC && BU_TCP_WAIT == B_TCP_WAIT && BU_BYTES_UNBE == B_BYTES_UNBE && BU_BYTES_BE == B_BYTES_BE && BU_BYTES_LOSSY == B_BYTES_LOSSY && BU_HMAC_SHA1 == B_HMAC_SHA1 && BU_SHA1 == B_SHA1 && BU_MATRIX == B_MATRIX && BU_TEXT_LETTER == B_TEXT_LETTER && BU_TEXT_CELLS == B_TEXT_CELLS && BU_EMBED_BYTES == B_EMBED_BYTES && BU_EMBED == B_EMBED && BU_ADVANCE == B_ADVANCE && BU_VALUE_OR == B_VALUE_OR && BU_CLONE == B_CLONE && BU_TEXT_WIDTH == B_TEXT_WIDTH && BU_STARTED == B_STARTED && BU_RUN_DETACHED == B_RUN_DETACHED && BU_ANCHOR == B_ANCHOR && BU_GUNZIP == B_GUNZIP && BU_TLS_LOAD == B_TLS_LOAD && BU_SQL_SCRIPT == B_SQL_SCRIPT && BU_MIGRATION_SET == B_MIGRATION_SET && BU_ROOM_STATE == B_ROOM_STATE && BU_SERVE_ROOMS == B_SERVE_ROOMS && BU_SERVE_STOPPING == B_SERVE_STOPPING && BU_SERVE_TEARDOWN == B_SERVE_TEARDOWN && BU_SERVE_HELD == B_SERVE_HELD && BU_SERVE_BACKGROUND == B_SERVE_BACKGROUND && BU_SERVE_HOLD == B_SERVE_HOLD && BU_IMAGE == B_IMAGE && BU_SERVE_TAKE == B_SERVE_TAKE && BU_WS == B_WS && BU_METRIC == B_METRIC && BU_LOG == B_LOG && BU_LOCAL_TZ == B_LOCAL_TZ && BU_WORKER == B_WORKER && BU_BITS == B_BITS && BU_PROC == B_PROC && BU_TCP_IO == B_TCP_IO && BU_ENTROPY == B_ENTROPY && BU_SHA256 == B_SHA256 && BU_MAP_ERR == B_MAP_ERR && BU_HTTP_TIMEOUT == B_HTTP_TIMEOUT && BU_BYTE_AT == B_BYTE_AT && BU_JSON_WRITE == B_JSON_WRITE && BU_JSON_TEXT == B_JSON_TEXT && BU_JSON_FIELDS == B_JSON_FIELDS && BU_FROM_JSON == B_FROM_JSON && BU_TO_JSON == B_TO_JSON && BU_SERVE_WORKERS == B_SERVE_WORKERS && BU_SQL_PREPARE == B_SQL_PREPARE && BU_SQL_OPEN == B_SQL_OPEN && BU_RE_REPL == B_RE_REPL && BU_RE == B_RE && BU_RE_COMPILE == B_RE_COMPILE && BU_FMT_PIECE == B_FMT_PIECE && BU_FORMAT == B_FORMAT && BU_SLEEP == B_SLEEP && BU_RAW_TEXT == B_RAW_TEXT && BU_RUN_BYTES == B_RUN_BYTES && BU_FSB == B_FSB && BU_BYTES_OF_TEXT == B_BYTES_FIRST && BU_STDIN_BYTES == B_STDIN_BYTES && BU_MATH == B_MATH && BU_MATH_INT == B_MATH_INT && BU_HTTPS == B_HTTPS && BU_RUN == B_RUN && BU_FS == B_FS && BU_COLL == B_COLL, "the builtin ids end at B_LAST");
_Static_assert(BU_TODO == B_TODO && BU_REQ_FAIL == B_REQ_FAIL && BU_SORT_BY == B_SORT_BY, "builtin ids");

/* Spec 140 (D2): the builtins whose result depends on their arguments alone and that do nothing else,
 * and the rest: input and output, anything that reads state outside the program's values (workers,
 * connections, databases, the clock), calls of function values, test controls, and what handles secrets.
 * An effect bit of 0 does not say this: workers' receive has none. A new builtin goes into one of the
 * two lists, or this file does not compile. When in doubt: BUILTINS_NOT_REPEATED. */
#define BUILTINS_REPEATED(X) \
    X(BU_ARGS) X(BU_STR) X(BU_INT) X(BU_FLOAT) X(BU_PARSE_INT) X(BU_PARSE_FLOAT) X(BU_LEN) X(BU_SLICE) \
    X(BU_FIND) X(BU_FIND_FROM) X(BU_SPLIT) X(BU_JOIN) X(BU_TRIM) X(BU_CHARS) X(BU_PUSH) X(BU_POP) X(BU_SORT) X(BU_HAS) \
    X(BU_REMOVE) X(BU_KEYS) X(BU_OK) X(BU_ERR) X(BU_ABS) X(BU_MIN) X(BU_MAX) X(BU_UPPER) X(BU_LOWER) \
    X(BU_ORD) X(BU_CHR) X(BU_REQ_FAIL) X(BU_ENS_FAIL) X(BU_FLOAT_TEXT) X(BU_TEXT_FLOAT) X(BU_GET_OR) \
    X(BU_MATH) X(BU_MATH_INT) X(BU_BYTES_OF_TEXT) X(BU_TEXT_OF_BYTES) X(BU_BYTES_OF_INTS) \
    X(BU_INTS_OF_BYTES) X(BU_BYTES_HEX) X(BU_BYTES_UNHEX) X(BU_BYTES_B64) X(BU_BYTES_UNB64) X(BU_RAW_TEXT) \
    X(BU_FORMAT) X(BU_FMT_PIECE) X(BU_RE_COMPILE) X(BU_RE) X(BU_RE_REPL) X(BU_TO_JSON) X(BU_FROM_JSON) \
    X(BU_JSON_FIELDS) X(BU_JSON_TEXT) X(BU_JSON_PARSE) X(BU_JSON_WRITE) X(BU_BYTE_AT) X(BU_BITS) X(BU_TZ) \
    X(BU_GUNZIP) X(BU_GZIP) X(BU_TEXT_WIDTH) X(BU_CLONE) X(BU_VALUE_OR) X(BU_EMBED) X(BU_EMBED_BYTES) X(BU_EMBED_DIR) X(BU_TEXT_CELLS) \
    X(BU_TEXT_LETTER) X(BU_MATRIX) X(BU_BYTES_LOSSY) X(BU_BYTES_BE) X(BU_BYTES_UNBE) \
    X(BU_BYTES_LE) X(BU_BYTES_UNLE) X(BU_FLOAT_BITS) X(BU_BITS_FLOAT) X(BU_RECORD_VALUES)
#define BUILTINS_NOT_REPEATED(X) \
    X(BU_PRINT) X(BU_WRITE) X(BU_EPRINT) X(BU_READ_LINE) X(BU_READ_ALL) X(BU_READ_FILE) X(BU_WRITE_FILE) \
    X(BU_EXIT) X(BU_NOW) X(BU_EXPECT) X(BU_EXPECT_EQ) X(BU_ENV) X(BU_RANDOM_INT) X(BU_SORT_BY) X(BU_MAP) \
    X(BU_FILTER) X(BU_FOLD) X(BU_ANY) X(BU_ALL) X(BU_TODO) X(BU_ASSUME) X(BU_HTTP_EXCHANGE) \
    X(BU_SERVE_LISTEN) X(BU_SERVE_NEXT) X(BU_SERVE_REPLY) X(BU_SERVE_CALL) X(BU_HTTP_PART) X(BU_COLL) \
    X(BU_CONCURRENT_MAP) X(BU_FS) X(BU_RUN) X(BU_HTTPS) X(BU_STDIN_BYTES) X(BU_STDOUT_BYTES) X(BU_FSB) \
    X(BU_RUN_BYTES) X(BU_SLEEP) X(BU_SQL_OPEN) X(BU_SQL_CLOSE) X(BU_SQL_EXEC) X(BU_SQL_QUERY) X(BU_SQL_TX) \
    X(BU_SQL_PREPARE) X(BU_SERVE_WORKERS) X(BU_HTTP_TIMEOUT) X(BU_MAP_ERR) X(BU_SHA256) X(BU_HMAC_SHA256) \
    X(BU_PBKDF2) X(BU_BYTES_SAME) X(BU_ENTROPY) X(BU_TCP) X(BU_TCP_IO) X(BU_FS_BLOCK) X(BU_FS_LINES) \
    X(BU_PROC_START) X(BU_PROC) X(BU_WORKER) X(BU_LOCAL_TZ) X(BU_LOG) X(BU_METRIC) X(BU_WS) X(BU_SERVE_TAKE) \
    X(BU_IMAGE) X(BU_SERVE_HOLD) X(BU_SERVE_BACKGROUND) X(BU_SERVE_HELD) X(BU_SERVE_TEARDOWN) \
    X(BU_SERVE_STOPPING) X(BU_SERVE_ROOMS) X(BU_ROOM_STATE) X(BU_MIGRATION_SET) X(BU_SQL_SCRIPT) \
    X(BU_TLS_LOAD) X(BU_ANCHOR) X(BU_RUN_DETACHED) X(BU_STARTED) X(BU_ADVANCE) X(BU_SHA1) X(BU_HMAC_SHA1) \
    X(BU_TCP_WAIT) X(BU_ED25519_PUBLIC) X(BU_ED25519_SIGN) X(BU_ED25519_VERIFY) X(BU_SELF_SIGNED) \
    X(BU_SHARED_TAKE) X(BU_SEAL) X(BU_UNSEAL) X(BU_FLUSH) X(BU_ELAPSED) X(BU_STDIN_LINE) X(BU_EXPECT_OK) X(BU_CANVAS) X(BU_WINDOW)
#define BU_BIT(id, w) ((id) / 64 == (w) ? 1UL << (id) % 64 : 0UL)
#define BU_W0(id) | BU_BIT(id, 0)
#define BU_W1(id) | BU_BIT(id, 1)
#define BU_W2(id) | BU_BIT(id, 2)
#define BU_ONE(id) +1
static const unsigned long repeated[3] = {0 BUILTINS_REPEATED(BU_W0), 0 BUILTINS_REPEATED(BU_W1), 0 BUILTINS_REPEATED(BU_W2)};
_Static_assert((0 BUILTINS_REPEATED(BU_ONE) BUILTINS_NOT_REPEATED(BU_ONE)) == B_LAST &&
                   (0 BUILTINS_REPEATED(BU_W0) BUILTINS_NOT_REPEATED(BU_W0)) == ~1UL &&
                   (0 BUILTINS_REPEATED(BU_W1) BUILTINS_NOT_REPEATED(BU_W1)) == ~0UL &&
                   (0 BUILTINS_REPEATED(BU_W2) BUILTINS_NOT_REPEATED(BU_W2)) == (1UL << (B_LAST - 127)) - 1,
               "every builtin is in exactly one of the two lists");

int builtin_repeats(long id)
{
    return id > 0 && id <= B_LAST && (repeated[id / 64] >> id % 64 & 1);
}

/* The static type of the call's first argument. */
static Type *arg0_type(Node *call)
{
    return ((Node *)call->b.v->data[0].p)->type;
}

/* "<kind> `<condition, whitespace runs as one space>` of `<function>` does not hold." for a
 * compiled contract failure node (N_A the condition, N_C the function). */
static Str *contract_msg(Node *node, char *kind)
{
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_cstr(sb, kind);
    sb_byte(sb, '`');
    Str *text = src_text(node->a.n);
    GC_ROOT(&text);
    int space = 0; /* 1 after a whitespace character */
    for (long i = 0; i < text->len; i++) {
        int c = (unsigned char)text->data[i];
        if (c == ' ' || c == 10 || c == 9) {
            if (!space) sb_byte(sb, ' ');
            space = 1;
        } else {
            space = 0;
            sb_byte(sb, c);
        }
    }
    sb_cstr(sb, "` of `");
    sb_str(sb, node->c.n->a.n->a.s);
    sb_cstr(sb, "` does not hold.");
    GC_UNROOT(2);
    return sb_finish(sb);
}

/* Runs builtin call `call` on argument values (spec 004 research R8): sets cur_node, checks the
 * effect, then the body. */
long builtin_call(Node *call, long a0, long a1, long a2)
{
    cur_node = (long)call;
    long id = call->d.i;
    /* the effect must be declared (pure builtins: nothing to check); rt_check_bit allocates only
       when it raises, so the arguments need no roots across it */
    if (builtin_effects[id]) rt_check_bit(id);
    if ((unsigned long)(id - 1) >= B_LAST) return 0;
    switch (id) {
    case BU_TODO: { /* R0011: "Hole reached: <desc>." */
        SB *sb = sb_new();
        GC_ROOT(&sb); /* (rt_raise does not return: no unroot) */
        if (call->b.v->n == 2) { /* spec 064: todo(id, what) */
            SB *extra = sb_new();
            sb_cstr(extra, ",\"spec\":");
            json_str_into(extra, (Str *)a0);
            rt_err_extra = (long)sb_finish(extra);
            sb_cstr(sb, "Hole reached (");
            sb_str(sb, (Str *)a0);
            sb_cstr(sb, "): ");
            sb_str(sb, (Str *)a1);
        } else {
            sb_cstr(sb, "Hole reached: ");
            sb_str(sb, (Str *)a0);
        }
        sb_byte(sb, '.');
        rt_raise("R0011", sb_finish(sb), call);
        return 0;
    }
    case BU_ASSUME: /* false: discard this property case (prop.s) */
        if (!a0) rt_raise((char *)assume_code, 0, call);
        return 0;
    case BU_REQ_FAIL: { /* R0012 at the caller's call, the trace from the caller */
        Str *m = contract_msg(call, "Precondition ");
        Frame *f = (Frame *)cur_frame;
        Node *at = f->call ? f->call : call; /* no caller node (main): the condition itself */
        cur_frame = (long)f->parent;
        rt_raise("R0012", m, at);
        return 0;
    }
    case BU_ENS_FAIL: /* R0013 at the exit (a0: its node), the trace from the function */
        rt_raise("R0013", contract_msg(call, "Postcondition "), (void *)a0);
        return 0;
    case BU_PRINT: rt_print(1, (Str *)a0, 1); return 0;
    case BU_WRITE: rt_print(1, (Str *)a0, 0); return 0;
    case BU_EPRINT: rt_print(2, (Str *)a0, 1); return 0;
    /* spec 006: io_* record or replay inputs; spec 021: text from outside is checked as UTF-8 after */
    case BU_READ_LINE:
        return (long)strict_result(io_read_line(call), "not UTF-8 at byte $1 (std.bytes.read_stdin reads any bytes)");
    case BU_READ_ALL:
        return (long)strict_str(io_read_all(call), "Standard input is not UTF-8 at byte $1: read it with `std.bytes.read_stdin`.",
                                call);
    case BU_READ_FILE:
        return (long)strict_result(io_read_file((Str *)a0), "not UTF-8 at byte $1 (std.fs.read_bytes reads any bytes)");
    case BU_WRITE_FILE: return (long)io_write_file((Str *)a0, (Str *)a1);
    case BU_ARGS: return (long)strict_args(rt_args(), call);
    case BU_EXIT: rt_exit(a0, call); return 0;
    case BU_NOW: return io_now_ms();
    case BU_ENV: return (long)strict_result(io_env((Str *)a0), "not UTF-8 at byte $1");
    case BU_RANDOM_INT: return rt_random_int(a0, a1);
    case BU_SORT_BY: hof_sort_by((List *)a0, (void *)a1, call); return 0;
    case BU_MAP: return (long)hof_map((List *)a0, (void *)a1, call);
    case BU_MAP_ERR: return (long)hof_map_err((Variant *)a0, (void *)a1, call); /* spec 032 */
    case BU_CONCURRENT_MAP: return (long)task_map((List *)a0, a1, (void *)a2, call); /* spec 016 */
    case BU_FILTER: return (long)hof_filter((List *)a0, (void *)a1, call);
    case BU_FOLD: return hof_fold((List *)a0, a1, (void *)a2, call);
    case BU_ANY: return hof_any((List *)a0, (void *)a1, call, 0);
    case BU_ALL: return hof_any((List *)a0, (void *)a1, call, 1);
    case BU_STR: { /* by the argument's type */
        long kind = arg0_type(call)->kind;
        if (kind == TY_FLOAT) return (long)float_to_str(a0);
        if (kind == TY_BOOL) return (long)bool_str(a0);
        return (long)int_to_str(a0);
    }
    case BU_INT: return rt_int_of_float(a0, call);
    case BU_FLOAT: return rt_float_of_int(a0);
    case BU_FLOAT_TEXT: return (long)std_float_text(a0); /* spec 007: round-trip float text (std.json) */
    case BU_HTTP_EXCHANGE: return (long)io_http_exchange((void *)a0, a1, (void *)a2); /* std.http */
    case BU_SERVE_LISTEN: return (long)io_serve_listen((void *)a0); /* spec 011: std.http.serve */
    case BU_SERVE_NEXT: return (long)io_serve_next(a0);
    case BU_SERVE_REPLY: io_serve_reply((void *)a0); return 0;
    case BU_SERVE_CALL: return (long)rt_serve_call((void *)a0, a1, call);
    case BU_HTTP_PART: return (long)rt_http_part((Str *)a0, a1); /* spec 013 */
    case BU_COLL: return coll_op(call, a0, a1, a2); /* spec 014: std.collections */
    case BU_FS: return (long)io_fs(a0, (Str *)a1, (Str *)a2); /* spec 017: std.fs */
    case BU_RUN: return (long)io_run((List *)a0, (Str *)a1, (List *)a2, 0); /* spec 017: std.process */
    case BU_HTTPS: return (long)io_https_exchange((void *)a0, a1, (void *)a2); /* spec 019: std.http */
    case BU_MATH: return math_call(a0, a1, a2, call); /* spec 020: std.math */
    case BU_MATH_INT: return math_int(a0, a1, call);
    case BU_SHA256: return (long)crypto_sha256((Str *)a0); /* spec 035 */
    case BU_SHA1: return (long)crypto_sha1((Str *)a0); /* spec 116 */
    case BU_BYTES_LOSSY: return (long)bytes_lossy((Str *)a0); /* spec 117 */
    case BU_BYTES_BE: return (long)bytes_of_uint(a0, a1, 0, call); /* spec 118 */
    case BU_BYTES_UNBE: return bytes_to_uint((Str *)a0, a1, a2, 0, call);
    case BU_BYTES_LE: return (long)bytes_of_uint(a0, a1, 1, call); /* spec 155 */
    case BU_BYTES_UNLE: return bytes_to_uint((Str *)a0, a1, a2, 1, call);
    case BU_FLOAT_BITS: return float_to_bits(a0, a1, call);
    case BU_BITS_FLOAT: return float_of_bits(a0, a1, call);
    case BU_RECORD_VALUES: return (long)record_values((Record *)a0, call);
    case BU_HMAC_SHA1: return (long)crypto_hmac_sha1((Str *)a0, (Str *)a1);
    case BU_ED25519_PUBLIC: return (long)crypto_ed25519_public((Str *)a0); /* spec 126 */
    case BU_ED25519_SIGN: return (long)crypto_ed25519_sign_msg((Str *)a0, (Str *)a1);
    case BU_ED25519_VERIFY: return crypto_ed25519_verify((Str *)a0, (Str *)a1, (Str *)a2);
    case BU_SEAL: return (long)crypto_seal((Str *)a0, (Str *)a1, (Str *)a2, call); /* spec 150 */
    case BU_UNSEAL: return (long)crypto_unseal((Str *)a0, (Str *)a1, (Str *)a2);
    case BU_SELF_SIGNED: return (long)tls_self_signed((Str *)a0, (Str *)a1); /* spec 128 */
    case BU_HMAC_SHA256: return (long)crypto_hmac((Str *)a0, (Str *)a1);
    case BU_PBKDF2: return (long)crypto_pbkdf2((Str *)a0, (Str *)a1, a2, call);
    case BU_BYTES_SAME: return bytes_same(((Str *)a0)->data, ((Str *)a0)->len, ((Str *)a1)->data, ((Str *)a1)->len);
    case BU_ENTROPY: return (long)io_entropy(a0, call);
    case BU_TCP: return (long)rt_tcp(a0, a1, (Str *)a2); /* spec 039: std.tcp */
    case BU_TCP_IO: return (long)rt_tcp_io(a0, a1, (Str *)a2);
    case BU_TCP_WAIT: return (long)rt_tcp_wait((List *)a0, (List *)a1, (List *)a2); /* spec 121, 164 */
    case BU_FS_BLOCK: return (long)io_fs_block((Str *)a0, a1, a2); /* spec 040 */
    case BU_FS_LINES: return (long)io_fs_lines((Str *)a0, a1);
    case BU_PROC_START: return (long)io_proc_start((List *)a0, (Str *)a1, (List *)a2);
    case BU_PROC: return (long)io_proc(a0, a1);
    case BU_BITS: return bits_op(a0, a1, a2, call); /* spec 043: std.bits */
    case BU_WORKER: return worker_op(call, a0, a1, a2); /* spec 047: std.workers */
    case BU_TZ: return (long)rt_tz(a0, (Str *)a1); /* spec 048: std.time */
    case BU_LOCAL_TZ: return (long)io_local_tz();
    case BU_LOG: return (long)rt_log(a0, (Str *)a1, (Str *)a2); /* spec 055: std.log */
    case BU_SHARED_TAKE: return rt_shared_take((Str *)a0, a1, a2, call); /* std.shared */
    case BU_METRIC: return (long)rt_metric(a0, (Str *)a1, a2, call); /* std.metrics */
    case BU_WS: return (long)rt_ws(a0, (Str *)a1, (Str *)a2, call); /* spec 063: std.websocket */
    case BU_SERVE_TAKE: return (long)rt_serve_take(a0, a1);
    case BU_IMAGE: return (long)image_op(a0, (Str *)a1, a2, call); /* spec 068: std.image */
    case BU_SERVE_HOLD: return (long)rt_serve_hold(a0, (Str *)a1, (Str *)a2); /* spec 070: std.sse */
    case BU_SERVE_BACKGROUND: rt_serve_background((void *)a0); return 0;
    case BU_SERVE_HELD: rt_serve_held((void *)a0); return 0;
    case BU_SERVE_TEARDOWN: rt_serve_teardown((void *)a0); return 0; /* spec 072 */
    case BU_SERVE_STOPPING: return rt_serve_stopping(a0);
    case BU_SERVE_ROOMS: rt_serve_rooms((void *)a0, a1, a2); return 0; /* spec 073 */
    case BU_ROOM_STATE: return rt_room_state(a0, a1, call);
    case BU_BYTES_OF_TEXT: return a0; /* spec 021: the same object; UTF-8 is already bytes */
    case BU_TEXT_OF_BYTES: return (long)bytes_to_text((Str *)a0);
    case BU_BYTES_OF_INTS: return (long)bytes_from_ints((List *)a0, call);
    case BU_INTS_OF_BYTES: return (long)bytes_to_ints((Str *)a0);
    case BU_BYTES_HEX: return (long)bytes_to_hex((Str *)a0);
    case BU_BYTES_UNHEX: return (long)bytes_from_hex((Str *)a0);
    case BU_BYTES_B64: return (long)bytes_to_base64((Str *)a0);
    case BU_BYTES_UNB64: return (long)bytes_from_base64((Str *)a0);
    case BU_STDIN_BYTES: return (long)io_read_all(call); /* spec 021: any bytes (read_all checks its text) */
    case BU_STDOUT_BYTES: rt_print(1, (Str *)a0, 0); return 0;
    case BU_FLUSH: return (long)io_flush(); /* spec 163 */
    case BU_ELAPSED: return io_elapsed(a0); /* spec 164 */
    case BU_STDIN_LINE: return (long)io_stdin_line(a0, call);
    case BU_FSB: return (long)io_fsb(a0, (Str *)a1, (Str *)a2); /* spec 021: std.fs */
    case BU_SLEEP: rt_sleep(a0, call); return 0; /* spec 022: std.time */
    case BU_ADVANCE: rt_advance(a0, call); return 0; /* spec 105: std.time */
    case BU_FORMAT: return 0; /* spec 024: never reached (cformat lowers every call) */
    case BU_FMT_PIECE: return (long)fmt_piece(a0, arg0_type(call)->kind, call->e.i); /* spec 024 */
    case BU_RE_COMPILE: return (long)re_prim_compile((Str *)a0); /* spec 025: std.regex */
    case BU_RE: return (long)re_prim(a0, (Str *)a1, (Str *)a2, call);
    case BU_RE_REPL: return (long)re_prim_repl((Str *)a0, (Str *)a1, call);
    case BU_SQL_OPEN: return (long)sql_prim_open((Str *)a0, a1, call); /* spec 026: std.sqlite */
    case BU_SQL_CLOSE: sql_prim_close(a0, call); return 0;
    case BU_SQL_EXEC: return (long)sql_prim_exec(a0, (Str *)a1, (List *)a2, call);
    case BU_SQL_QUERY: return (long)sql_prim_query(a0, (Str *)a1, (List *)a2, call);
    case BU_SQL_TX: return (long)sql_prim_tx(a0, a1, call);
    case BU_SQL_PREPARE: return (long)sql_prim_prepare((Str *)a0);
    case BU_SQL_SCRIPT: return (long)sql_prim_script(a0, (Str *)a1, (Str *)a2, call); /* spec 074 */
    case BU_MIGRATION_SET: return (long)mg_set((Str *)a0, call);
    case BU_TLS_LOAD: return (long)rt_tls_load((Str *)a0, (Str *)a1, (Str *)a2, call); /* spec 083 */
    case BU_GZIP: return (long)bytes_to_gzip((Str *)a0, call); /* spec 151 */
    case BU_GUNZIP: return (long)bytes_from_gzip((Str *)a0, a1); /* spec 085 */
    case BU_ANCHOR: return (long)rt_anchor_path(a0, (Str *)a1); /* spec 086 */
    case BU_RUN_DETACHED: return (long)io_run_detached((List *)a0, (List *)a1); /* spec 087 */
    case BU_STARTED: return (long)rt_started();
    case BU_TEXT_WIDTH: return rt_text_width((Str *)a0); /* spec 088 */
    case BU_TEXT_CELLS: return (long)rt_text_cells((Str *)a0); /* spec 114 */
    case BU_TEXT_LETTER: return rt_text_letter(a0);
    case BU_MATRIX: return matrix_op(a0, a1, a2, call); /* spec 115 */
    case BU_WINDOW: return window_op(a0, a1, a2, call);
    case BU_CANVAS: return canvas_op(a0, a1, a2, call); /* spec 167 */
    case BU_CLONE: return rt_clone(a0, arg0_type(call), call); /* spec 089 */
    case BU_EMBED: /* spec 111: (embed becomes a literal when checked) */
    case BU_EMBED_BYTES: return (long)call->e.p; /* the bytes read when the program was checked */
    case BU_EMBED_DIR: return (long)embed_map(call->e.v); /* spec 147: a map of its own for each call */
    case BU_VALUE_OR: return (uint32_t)((Variant *)a0)->tag ? a1 : ((Variant *)a0)->pay.i; /* spec 101: ok is tag 0 */
    case BU_TO_JSON: return json_to(a0, call); /* spec 029 */
    case BU_FROM_JSON: return (long)json_from(a0, a1, call);
    case BU_JSON_FIELDS: return (long)json_fields(call, call->b.v->n > 1 ? a1 : 0);
    case BU_JSON_TEXT: return (long)json_text(a0, call);
    case BU_JSON_PARSE: return (long)json_parse((Str *)a0, call);
    case BU_JSON_WRITE: return (long)json_write(a0, a1, call);
    case BU_SERVE_WORKERS: return (long)rt_serve_workers(a0, (void *)a1, (void *)a2, call); /* spec 028 */
    case BU_RAW_TEXT: return a0; /* spec 021: std.http only; never reaches user code unchecked */
    case BU_RUN_BYTES: return (long)io_run((List *)a0, (Str *)a1, (List *)a2, 1); /* spec 021: std.process */
    case BU_TEXT_FLOAT: return std_text_float((Str *)a0); /* spec 007: up to 19 digits, exactly */
    case BU_PARSE_INT: return (long)rt_parse_int((Str *)a0);
    case BU_PARSE_FLOAT: return (long)rt_parse_float((Str *)a0);
    case BU_LEN: {
        long kind = arg0_type(call)->kind;
        if (kind == TY_STR || kind == TY_BYTES) return ((Str *)a0)->len;
        if (kind == TY_MAP) return ((Map *)a0)->count;
        return ((List *)a0)->len;
    }
    case BU_SLICE:
        if (arg0_type(call)->kind == TY_STR) return (long)rt_slice_str((Str *)a0, a1, a2, call);
        if (arg0_type(call)->kind == TY_BYTES) return (long)rt_slice_bytes((Str *)a0, a1, a2, call); /* spec 021 */
        return (long)list_slice((List *)a0, a1, a2, call);
    case BU_FIND: return rt_find((Str *)a0, (Str *)a1);
    case BU_FIND_FROM: return str_find_from((Str *)a0, (Str *)a1, a2 < 0 ? 0 : a2); /* spec 152 */
    case BU_SPLIT: return (long)rt_split((Str *)a0, (Str *)a1, call);
    case BU_JOIN: return (long)rt_join((List *)a0, (Str *)a1);
    case BU_TRIM: return (long)rt_trim((Str *)a0);
    case BU_CHARS: return (long)rt_chars((Str *)a0);
    case BU_PUSH:
        if (TY_IS_COLL(arg0_type(call)->kind)) coll_push((Coll *)a0, a1); /* spec 014 */
        else list_push((List *)a0, a1);
        return 0;
    case BU_POP: return TY_IS_COLL(arg0_type(call)->kind) ? (long)coll_pop((Coll *)a0) : (long)list_pop((List *)a0);
    case BU_SORT: { /* by the element type */
        Type *elem = rt_concrete(arg0_type(call)->a.t);
        elem_record_type = elem; /* spec 014: records field by field */
        list_sort((List *)a0, (int)elem->kind);
        return 0;
    }
    case BU_HAS:
        if (TY_IS_COLL(arg0_type(call)->kind)) return coll_has((Coll *)a0, a1); /* spec 014 */
        return map_find((Map *)a0, a1, map_key_type()) >= 0;
    case BU_GET_OR: { /* spec 009: the stored value, or the default; never inserts */
        if (TY_IS_COLL(arg0_type(call)->kind)) return coll_get_or((Coll *)a0, a1, a2);
        long e = map_find((Map *)a0, a1, map_key_type());
        return e >= 0 ? ((Map *)a0)->entries[e].val.i : a2;
    }
    case BU_REMOVE:
        if (TY_IS_COLL(arg0_type(call)->kind)) coll_remove((Coll *)a0, a1);
        else map_remove((Map *)a0, a1, map_key_type());
        return 0;
    case BU_KEYS: return TY_IS_COLL(arg0_type(call)->kind) ? (long)coll_snapshot((Coll *)a0) : (long)map_keys((Map *)a0);
    case BU_EXPECT:
        if (call->flags & NF_EXPECT_OPS) /* spec 018: with the comparison's operands */
            rt_expect_cmp(a0, a1, a2, call);
        else
            rt_expect(a0, call);
        return 0;
    case BU_EXPECT_EQ: rt_expect_eq(a0, a1, call); return 0;
    case BU_EXPECT_OK: return rt_expect_ok((Variant *)a0, call);
    case BU_OK: return (long)make_result(0, a0);
    case BU_ERR: return (long)make_result(1, a0);
    case BU_ABS: return rt_abs(a0, (int)arg0_kind(), call);
    case BU_MIN:
    case BU_MAX:
        elem_record_type = rt_concrete(arg0_type(call)); /* spec 014: records field by field */
        return rt_minmax(a0, a1, (int)arg0_kind(), id == BU_MAX);
    case BU_UPPER: return (long)rt_case((Str *)a0, 1);
    case BU_LOWER: return (long)rt_case((Str *)a0, 0);
    case BU_ORD: return rt_ord((Str *)a0, call);
    case BU_HTTP_TIMEOUT: net_timeout_next = a0; return 0; /* taken by the next exchange (io_exchange) */
    case BU_BYTE_AT: return rt_byte_at((Str *)a0, a1, call); /* (the compiler emits OPC_INDEX_BYTES) */
    case BU_CHR: return (long)rt_chr(a0, call);
    default: return 0;
    }
}

/* Key type of the map passed as the call's first argument (read from cur_node). */
Type *map_key_type(void)
{
    return arg0_type((Node *)cur_node)->a.t;
}

/* The type kind of the current builtin call's first argument. */
long arg0_kind(void)
{
    return rt_concrete(arg0_type((Node *)cur_node))->kind;
}
