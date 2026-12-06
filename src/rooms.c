/* Rooms (spec 073): a room's state kept by the server process, its events handed one at a time to a
 * worker with the state, the next state kept when the call succeeded (research R1, R5 to R10).
 *
 * The server process never decodes a state: it keeps the bytes a worker returned (an 8-byte fingerprint
 * of the state's type, then its transfer form, src/task.c) and measures their length. A room's events are
 * its own queue (joins, leaves, its closing), at most one pending tick, and its members' messages, which
 * stay in their conversations' queues (src/held_ws.c, with their arrival stamps). One call per room at a
 * time, the oldest event first. Per-room data are parallel static arrays (pointers in arrays of their
 * own, scanned by the collector as globals). */
#include "vo.h"

#define RM_MAX 4096

static long rm_gen[RM_MAX];
static Str *rm_name[RM_MAX], *rm_state[RM_MAX];
static SB *rm_events[RM_MAX];              /* kind ('j', 'l', 'c'), stamp, length, payload */
static long rm_eoff[RM_MAX];               /* how much of rm_events was taken */
static long rm_tick[RM_MAX];               /* the period in ms, 0 none */
static long rm_next_tick[RM_MAX];          /* when the next tick is due (monotonic ms) */
static long rm_tick_stamp[RM_MAX];         /* the pending tick's stamp, 0 none */
static long rm_tick_at[RM_MAX];            /* its time (the now_ms clock) */
static long rm_skipped[RM_MAX];            /* ticks skipped since the last tick call */
static char rm_used[RM_MAX], rm_busy[RM_MAX], rm_closing[RM_MAX];
static char rm_busy_kind[RM_MAX];          /* the running call's event: 'j', 'l', 'm', 'g', 't', 'c' */
static long rm_busy_conv[RM_MAX];          /* the conversation id whose message or end it handles, 0 */
static int rm_busy_end[RM_MAX];
static long rm_started[RM_MAX], rm_calls[RM_MAX], rm_failed[RM_MAX], rm_skipped_all[RM_MAX];
static char *rm_end_why[RM_MAX];           /* the closing call's reason: "closed", "stopping" */
static long rm_cand_row[RM_MAX];           /* scratch: the member row whose message is oldest */
static long rm_cand_stamp[RM_MAX];
static long rm_n, rm_hi;
static long rm_limit_bytes = 65536, rm_limit_rooms = 1024;
static int rm_has_fn; /* the server has a room function (__serve_rooms) */

void rm_set_limits(long bytes, long rooms)
{
    rm_limit_bytes = bytes;
    rm_limit_rooms = rooms;
    rm_has_fn = 1;
}

/* A new server: no room function unless __serve_rooms came before it; the table is empty. */
void rm_server_start(int has_fn)
{
    rm_has_fn = has_fn;
    if (!has_fn) rm_limit_bytes = 65536, rm_limit_rooms = 1024;
    for (long r = 0; r < rm_hi; r++) /* (a room a hard stop left behind is not this server's) */
        if (rm_used[r]) {
            rm_used[r] = rm_busy[r] = rm_closing[r] = 0;
            rm_name[r] = rm_state[r] = 0;
            rm_events[r] = 0;
            rm_tick[r] = rm_tick_stamp[r] = 0;
            rm_gen[r]++;
        }
    rm_n = rm_hi = 0;
}

int rm_server_has_rooms(void)
{
    return rm_has_fn;
}

long rm_open_count(void)
{
    return rm_n;
}

/* The gauge http_rooms_open (R10). */
static void rm_gauge(void)
{
    static const char key[] = "2\037http_rooms_open\037Rooms open.\037\037\037";
    Str *k = str_new((char *)key, sizeof key - 1);
    double x = (double)rm_n;
    long bits;
    mem_copy((char *)&bits, (char *)&x, 8);
    rt_metric(2, k, bits, (Node *)cur_node);
}

static long rm_find(char *p, long n)
{
    for (long r = 0; r < rm_hi; r++)
        if (rm_used[r] && rm_name[r]->len == n && mem_eq(rm_name[r]->data, p, n)) return r;
    return -1;
}

static void rm_event(long r, char kind, Str *payload)
{
    GC_ROOT(&payload);
    if (!rm_events[r]) {
        SB *sb = sb_new();
        rm_events[r] = sb;
        rm_eoff[r] = 0;
    }
    long st = sv_stamp(), n = payload ? payload->len : 0;
    sb_byte(rm_events[r], kind);
    sb_bytes(rm_events[r], (char *)&st, 8);
    sb_bytes(rm_events[r], (char *)&n, 8);
    if (n) sb_bytes(rm_events[r], payload->data, n);
    GC_UNROOT(1);
}

static long rm_event_stamp(long r)
{
    if (!rm_events[r] || rm_eoff[r] >= rm_events[r]->len) return 0;
    long st;
    mem_copy((char *)&st, rm_events[r]->ptr + rm_eoff[r] + 1, 8);
    return st;
}

/* Row i joins room r (it leaves any other first): its join event, the room's topic. */
static void rm_add_member(long r, long i)
{
    long was = hw_in_room[i] - 1;
    if (was == r) return;
    if (was >= 0) {
        hw_in_room[i] = 0;
        hw_topic(i, rm_name[was], 0);
        rm_event(was, 'l', hw_conv_text(i));
    }
    hw_in_room[i] = r + 1;
    hw_unready(i);
    hw_topic(i, rm_name[r], 1);
    rm_event(r, 'j', hw_conv_text(i));
}

/* Row i leaves its room r: its leave event (left: told), the topic, back to the message function. */
static void rm_drop_member(long r, long i, int told)
{
    hw_in_room[i] = 0;
    hw_topic(i, rm_name[r], 0);
    if (told) rm_event(r, 'l', hw_conv_text(i));
    hw_mark_ready(i);
}

/* One room_closed record (R10). */
static void rm_log_closed(long r, char *end)
{
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_cstr(sb, "\"room\":");
    json_str_into(sb, rm_name[r]);
    sb_cstr(sb, ",\"ms\":");
    sb_str(sb, int_to_str(sys_clock_ms() - rm_started[r]));
    sb_cstr(sb, ",\"calls\":");
    sb_str(sb, int_to_str(rm_calls[r]));
    sb_cstr(sb, ",\"failed\":");
    sb_str(sb, int_to_str(rm_failed[r]));
    sb_cstr(sb, ",\"skipped\":");
    sb_str(sb, int_to_str(rm_skipped_all[r]));
    sb_cstr(sb, ",\"end\":\"");
    sb_cstr(sb, end);
    sb_cstr(sb, "\"");
    Str *fields = sb_finish(sb);
    GC_ROOT(&fields);
    rt_log_no_request = 1;
    rt_log_write(end[0] == 'c' && end[1] == 'u' ? 2 : 1, str_from_cstr("\"room_closed\""), fields);
    rt_log_no_request = 0;
    GC_UNROOT(2);
}

/* Room r ends: logged; its members go back to the message function; its row and name are free. */
static void rm_free(long r, char *end)
{
    rm_log_closed(r, end);
    for (long i = 0; i < HELD_MAX; i++)
        if (hw_in_room[i] == r + 1) rm_drop_member(r, i, 0);
    rm_used[r] = rm_busy[r] = rm_closing[r] = 0;
    rm_name[r] = rm_state[r] = 0;
    rm_events[r] = 0;
    rm_tick[r] = rm_tick_stamp[r] = 0;
    rm_gen[r]++;
    rm_n--;
    rm_gauge();
}

static long rm_line_number(Str *s, long *at)
{
    long n = 0;
    while (*at < s->len && s->data[*at] != '\n') {
        if ((unsigned)(s->data[*at] - '0') <= 9 && n < 1L << 50) n = n * 10 + s->data[*at] - '0';
        (*at)++;
    }
    (*at)++;
    return n;
}

/* An operation (R7): 16 open (a: name, "\n", tick; b: member count, ids each a line, then the state),
 * 17 join and 18 leave (a: name; b: id), 19 close (a: name), 20 tick (a: name; b: ms). The answer: 1
 * done, 2 no such open room, 6 the name is taken, 7 the limit of rooms, 8 the state is over the limit,
 * 9 a member is not held, 10 no room function. */
int rm_op(long op, Str *a, Str *b, long *count)
{
    *count = 0;
    if (!rm_has_fn) return 10;
    GC_ROOT(&a);
    GC_ROOT(&b);
    int what = 1;
    long at = 0;
    while (at < a->len && a->data[at] != '\n') at++;
    long nlen = at;
    if (op == 16) {
        long tat = at + 1, tick = rm_line_number(a, &tat), bat = 0;
        long members = rm_line_number(b, &bat), first = bat;
        for (long m = 0; m < members; m++) { /* every member held, and with room for one more topic */
            long row = hw_row(rm_line_number(b, &bat));
            if (row < 0) what = 9;
            else if (!hw_topic_room(row) && hw_in_room[row] == 0) what = 5;
        }
        Str *state = str_new(bat <= b->len ? b->data + bat : "", bat <= b->len ? b->len - bat : 0);
        GC_ROOT(&state);
        if (rm_find(a->data, nlen) >= 0) what = 6;
        else if (rm_n >= rm_limit_rooms) what = 7;
        else if (state->len > rm_limit_bytes) what = 8;
        long r = -1;
        for (long q = 0; what == 1 && q < RM_MAX && r < 0; q++)
            if (!rm_used[q]) r = q;
        if (what == 1 && r >= 0) {
            rm_used[r] = 1;
            rm_name[r] = str_new(a->data, nlen);
            rm_state[r] = state;
            rm_events[r] = 0;
            rm_tick[r] = tick;
            rm_next_tick[r] = tick ? sys_clock_ms() + tick : 0;
            rm_tick_stamp[r] = rm_skipped[r] = 0;
            rm_busy[r] = rm_closing[r] = 0;
            rm_started[r] = sys_clock_ms();
            rm_calls[r] = rm_failed[r] = rm_skipped_all[r] = 0;
            if (r >= rm_hi) rm_hi = r + 1;
            rm_n++;
            long mat = first;
            for (long m = 0; m < members; m++) rm_add_member(r, hw_row(rm_line_number(b, &mat)));
            rm_gauge();
        }
        GC_UNROOT(3);
        return what;
    }
    long r = rm_find(a->data, nlen);
    if (r < 0 || rm_closing[r]) {
        GC_UNROOT(2);
        return 2;
    }
    if (op == 17 || op == 18) {
        long bat = 0, row = hw_row(rm_line_number(b, &bat));
        if (row < 0) what = 9;
        else if (op == 17 && hw_in_room[row] != r + 1 && hw_in_room[row] == 0 && !hw_topic_room(row)) what = 5;
        else if (op == 17) rm_add_member(r, row);
        else if (hw_in_room[row] == r + 1) rm_drop_member(r, row, 1);
    } else if (op == 19) {
        rm_closing[r] = 1;
        rm_tick[r] = rm_tick_stamp[r] = 0;
        rm_end_why[r] = "closed";
        rm_event(r, 'c', str_from_cstr("closed"));
    } else if (op == 20) {
        long bat = 0, tick = rm_line_number(b, &bat);
        rm_tick[r] = tick;
        rm_next_tick[r] = tick ? sys_clock_ms() + tick : 0;
        if (!tick) rm_tick_stamp[r] = rm_skipped[r] = 0; /* (a pending tick goes too) */
    }
    GC_UNROOT(2);
    return what;
}

/* Each round (R6): ticks that came due. A room with a tick pending or a tick call running skips it. */
void rm_tick_due(long now)
{
    for (long r = 0; r < rm_hi; r++) {
        if (!rm_used[r] || !rm_tick[r] || rm_closing[r] || now < rm_next_tick[r]) continue;
        if (rm_tick_stamp[r] || (rm_busy[r] && rm_busy_kind[r] == 't')) {
            rm_skipped[r]++;
            rm_skipped_all[r]++;
        } else {
            rm_tick_stamp[r] = sv_stamp();
            rm_tick_at[r] = sys_clock_real_ms();
        }
        long p = rm_tick[r];
        rm_next_tick[r] = now + p - (now - rm_next_tick[r]) % p; /* the next multiple of the period */
    }
}

/* When the next tick is due (monotonic ms), 0 when no room ticks: the serving loop waits until then. */
long rm_next_deadline(void)
{
    long d = 0;
    for (long r = 0; r < rm_hi; r++)
        if (rm_used[r] && rm_tick[r] && !rm_closing[r] && (!d || rm_next_tick[r] < d)) d = rm_next_tick[r];
    return d;
}

/* The room whose oldest event waited longest, and its stamp; -1 when no room is ready (R5).
 * ponytail: a scan over the conversation rows and the rooms; an index by stamp for many large rooms. */
long rm_ready_oldest(long *stamp)
{
    *stamp = 0;
    if (!rm_n) return -1;
    for (long r = 0; r < rm_hi; r++) rm_cand_stamp[r] = 0, rm_cand_row[r] = -1;
    for (long i = 0; i < HELD_MAX; i++) {
        long r = hw_in_room[i] - 1;
        if (r < 0) continue;
        long st = hw_head_stamp(i);
        if (st && (!rm_cand_stamp[r] || st < rm_cand_stamp[r])) rm_cand_stamp[r] = st, rm_cand_row[r] = i;
    }
    long best = -1;
    for (long r = 0; r < rm_hi; r++) {
        if (!rm_used[r] || rm_busy[r]) continue;
        long st = rm_event_stamp(r);
        if (rm_tick_stamp[r] && (!st || rm_tick_stamp[r] < st)) st = rm_tick_stamp[r];
        if (rm_cand_stamp[r] && (!st || rm_cand_stamp[r] < st)) st = rm_cand_stamp[r];
        if (st && (best < 0 || st < *stamp)) best = r, *stamp = st;
    }
    return best;
}

/* Rooms with a call running or an event waiting (the stop's end-call window waits for them). */
int rm_outstanding(void)
{
    long st;
    for (long r = 0; r < rm_hi; r++)
        if (rm_used[r] && rm_busy[r]) return 1;
    return rm_ready_oldest(&st) >= 0;
}

/* Room r's next call (data-model.md "A room call"), the oldest of its events; r is busy until
 * rm_answered. *gen: the room's generation. rm_ready_oldest ran just before. */
Str *rm_take(long r, long *gen)
{
    long est = rm_event_stamp(r), tst = rm_tick_stamp[r], mst = rm_cand_stamp[r];
    char src = 'e';
    long best = est;
    if (tst && (!best || tst < best)) src = 't', best = tst;
    if (mst && (!best || mst < best)) src = 'm', best = mst;
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_str(sb, rm_name[r]);
    sb_byte(sb, '\n');
    sb_str(sb, int_to_str(rm_state[r]->len));
    sb_byte(sb, '\n');
    sb_str(sb, rm_state[r]);
    rm_busy_conv[r] = 0;
    rm_busy_end[r] = 0;
    if (src == 't') {
        rm_busy_kind[r] = 't';
        sb_cstr(sb, "tick\n");
        sb_str(sb, int_to_str(rm_tick_at[r]));
        sb_byte(sb, '\n');
        sb_str(sb, int_to_str(rm_skipped[r]));
        sb_byte(sb, '\n');
        rm_tick_stamp[r] = 0;
        rm_skipped[r] = 0;
    } else if (src == 'm') {
        long i = rm_cand_row[r];
        int end = 0;
        rm_busy_conv[r] = hw_id(i);
        Str *d = hw_take(i, &end);
        GC_ROOT(&d);
        rm_busy_end[r] = end;
        rm_busy_kind[r] = end ? 'g' : 'm';
        sb_cstr(sb, end ? "gone\n" : "message\n");
        sb_str(sb, d);
        GC_UNROOT(1);
    } else {
        SB *q = rm_events[r];
        char kind = q->ptr[rm_eoff[r]];
        long n;
        mem_copy((char *)&n, q->ptr + rm_eoff[r] + 9, 8);
        long from = rm_eoff[r] + 17;
        rm_eoff[r] = from + n;
        rm_busy_kind[r] = kind;
        sb_cstr(sb, kind == 'j' ? "joined\n" : kind == 'l' ? "left\n" : "closing\n");
        sb_bytes(sb, q->ptr + from, n);
        if (kind == 'c') sb_byte(sb, '\n');
        if (rm_eoff[r] >= q->len) rm_events[r] = 0, rm_eoff[r] = 0;
    }
    rm_busy[r] = 1;
    *gen = rm_gen[r];
    Str *t = sb_finish(sb);
    GC_UNROOT(1);
    return t;
}

static const char *rm_event_word(char k)
{
    return k == 'j' ? "joined" : k == 'l' ? "left" : k == 'm' ? "message" : k == 'g' ? "gone" : k == 't' ? "tick" : "closing";
}

/* One room_failed record (R10). */
static void rm_log_failed(long r, Str *error)
{
    GC_ROOT(&error);
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_cstr(sb, "\"room\":");
    json_str_into(sb, rm_name[r]);
    sb_cstr(sb, ",\"event\":\"");
    sb_cstr(sb, (char *)rm_event_word(rm_busy_kind[r]));
    sb_cstr(sb, "\",\"error\":");
    json_str_into(sb, error);
    Str *fields = sb_finish(sb);
    GC_ROOT(&fields);
    rt_log_no_request = 1;
    rt_log_write(2, str_from_cstr("\"room_failed\""), fields);
    rt_log_no_request = 0;
    GC_UNROOT(3);
}

/* A call of room r (generation gen) ended (R8): ok with the next state, or the error's text. The state
 * is kept only when the call succeeded and it fits. Returns 1 when the room ended with it. */
int rm_answered(long r, long gen, int ok, Str *text)
{
    if (r < 0 || r >= RM_MAX || !rm_used[r] || rm_gen[r] != gen) return 0; /* (freed meanwhile: the stop) */
    GC_ROOT(&text);
    rm_busy[r] = 0;
    rm_calls[r]++;
    if (ok && text->len > rm_limit_bytes) {
        ok = 0;
        Str *size = int_to_str(text->len);
        GC_ROOT(&size);
        Str *limit = int_to_str(rm_limit_bytes);
        GC_ROOT(&limit);
        text = msg("the state has $1 bytes, more than the limit of $2", size, limit, 0);
        GC_UNROOT(2);
    }
    if (ok) {
        rm_state[r] = text;
    } else {
        rm_failed[r]++;
        rm_log_failed(r, text);
    }
    if (rm_busy_conv[r]) hw_delivered(rm_busy_conv[r], rm_busy_end[r], 1, 0); /* (its row: free, or its next message) */
    int ended = rm_busy_kind[r] == 'c';
    if (ended) rm_free(r, rm_end_why[r] ? rm_end_why[r] : "closed");
    GC_UNROOT(1);
    return ended;
}

/* A worker lost or ended at a limit during a call of room r: a failed call. 1 when the room ended. */
int rm_lost(long r, long gen, char *why)
{
    return rm_answered(r, gen, 0, str_from_cstr(why));
}

/* The stop with a teardown (R9): every open room's closing event (stopping); its ticks stop. */
void rm_stop_closing(void)
{
    for (long r = 0; r < rm_hi; r++) {
        if (!rm_used[r] || rm_closing[r]) continue;
        rm_closing[r] = 1;
        rm_tick[r] = rm_tick_stamp[r] = 0;
        rm_end_why[r] = "stopping";
        rm_event(r, 'c', str_from_cstr("stopping"));
    }
}

/* The stop: rooms still open are freed with no call (cut: logged cut_off; else stopping); how many. */
long rm_end_all(int cut)
{
    long n = 0;
    for (long r = 0; r < rm_hi; r++)
        if (rm_used[r]) {
            rm_free(r, cut ? "cut_off" : "stopping");
            n++;
        }
    return n;
}
