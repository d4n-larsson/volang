/* Held WebSocket conversations (spec 071): rows of the held table (held.c) that the serving process also
 * reads. The handshake is std.websocket's; here are the frames a client sends (spec 063's rules, research
 * R3), the messages waiting for a worker and the ready list (R4), the operations workers ask for (R5),
 * ends and ids (R6), failures (R7), liveness (R8) and the test registry (R13).
 *
 * Per-row data are parallel static arrays indexed by the held table's row (no static buffer over 64 KiB;
 * pointers in arrays of their own, which the collector scans as globals). */
#include "vo.h"

static long hw_count(Str *topics);
static int hw_has(Str *topics, char *t, long n);
static long hw_close_code(Str *frame);
static Str *hw_topics_with(Str *topics, Str *t, int add);

#define MSG_DONTWAIT 0x40
#define MSG_PEEK 2
#define MSG_NOSIGNAL 0x4000
#define E_INTR 4
#define E_AGAIN 11
#define EPOLL_CTL_MOD 3
#define READ_ROUND (64L << 10)   /* at most this much is read from one client per round */
#define QUEUE_MSGS 64            /* waiting messages: over it the client is not read until they drop */
#define QUEUE_BYTES (1L << 20)
#define PING_MS 25000
#define SILENCE_MS 60000
#define CLOSE_WAIT_MS 5000
#define STALL_MS 10000           /* while memory is short: a client this long quiet in the middle of a message is dropped */
#define MSG_HEAD 17              /* a queued message's kind, length and stamp: counted as memory it holds too */

static long hw_gen[HELD_MAX];       /* the row's generation: id = 1 + row + HELD_MAX * gen (0 is no one) */
static Str *hw_text[HELD_MAX], *hw_proto[HELD_MAX];
static long hw_limit[HELD_MAX];     /* the largest message */
static SB *hw_in[HELD_MAX];         /* bytes read and not yet a whole frame, or 0 */
static SB *hw_parts[HELD_MAX];      /* a fragmented message so far, or 0 */
static char hw_part_kind[HELD_MAX]; /* its kind: 1 text, 2 binary; 0 none */
static SB *hw_queue[HELD_MAX];      /* messages for the message function: kind, 8-byte length, bytes */
static long hw_qoff[HELD_MAX];      /* how much of hw_queue was taken */
static long hw_queued[HELD_MAX], hw_queue_bytes[HELD_MAX];
static char hw_busy[HELD_MAX];      /* a worker handles one of its messages */
static long hw_ready_at[HELD_MAX];  /* its stamp while it waits for a worker, else 0 */
static long hw_heard[HELD_MAX];     /* when the client last sent a frame */
static long hw_pinged[HELD_MAX];    /* when the server last sent a ping */
static long hw_closing[HELD_MAX];   /* when a close was sent and the client's is awaited, else 0 */
static char hw_ended[HELD_MAX];     /* its end is queued: nothing more is taken from the client */
static char hw_end_done[HELD_MAX];  /* its end was delivered: the row is free once its descriptor is closed */
static long hw_received[HELD_MAX], hw_sent[HELD_MAX];
static long hw_ready_n;             /* rows waiting for a worker */
static long hw_all_bytes;           /* what all hw_queue hold not yet taken: at most a quarter of the memory
                                     * limit, as held.c's output */
static long hw_in_n[HELD_MAX];      /* what the row's hw_in and hw_parts hold (hw_count_in) */
static long hw_in_all;              /* what all rows' do; with hw_all_bytes under the same quarter */
static long hw_first = -1;          /* the row that may finish its message when the unfinished ones fill it */
static long hw_moved[HELD_MAX];     /* when its client was last read */
static long hw_now;                 /* the clock at this read */
static int hw_squeezed;             /* a row is paused for the memory all rows hold */

/* Row i may take more from its client: few enough messages wait, for it and for all. When unfinished
 * messages fill the memory, clients in the middle of a large one wait, but for hw_first once the queues
 * are empty (else none could finish). */
static int hw_room(long i)
{
    if (hw_queued[i] >= QUEUE_MSGS || hw_queue_bytes[i] >= QUEUE_BYTES || hw_all_bytes >= gc_limit / 4) return 0;
    return hw_in_n[i] <= READ_ROUND || hw_all_bytes + hw_in_all < gc_limit / 4 || (i == hw_first && !hw_all_bytes);
}

/* Row i's client is read again (after back-pressure, or to hear the answer to our close). */
static void hw_resume(long i)
{
    if (h_reading[i] || h_fd[i] < 0) return;
    h_reading[i] = 1;
    held_ctl(EPOLL_CTL_MOD, i, h_waiting[i] != 0);
}

/* The rows paused for the memory all rows hold are read again, those with room now. */
static void hw_resume_squeezed(void)
{
    if (!hw_squeezed) return;
    hw_squeezed = 0;
    for (long i = 0; i < HELD_MAX; i++) {
        if (h_kind[i] != 2 || h_reading[i] || hw_ended[i] || h_fd[i] < 0) continue;
        if (hw_first < 0 && hw_in_n[i]) hw_first = i;
        if (hw_room(i)) hw_resume(i);
        else hw_squeezed = 1;
    }
}

/* Row i's hw_in or hw_parts changed: counted again. */
static void hw_count_in(long i)
{
    long n = (hw_in[i] ? hw_in[i]->cap : 0) + (hw_parts[i] ? hw_parts[i]->cap : 0), was = hw_in_n[i];
    hw_in_n[i] = n;
    hw_in_all += n - was;
    if (!n && i == hw_first) hw_first = -1;
    if (n < was) hw_resume_squeezed();
}

/* Row i's waiting messages are dropped. */
static void hw_queue_clear(long i)
{
    hw_all_bytes -= hw_queue_bytes[i];
    hw_queue[i] = 0;
    hw_qoff[i] = hw_queued[i] = hw_queue_bytes[i] = 0;
}

long hw_id(long i)
{
    return 1 + i + HELD_MAX * hw_gen[i];
}

/* The row of a conversation id that is held (not ended), or -1. */
long hw_row(long id)
{
    if (id < 1) return -1;
    long i = (id - 1) % HELD_MAX;
    return h_kind[i] == 2 && hw_gen[i] == (id - 1) / HELD_MAX && !hw_ended[i] ? i : -1;
}

long hw_joined[HELD_MAX];  /* the stamp of its joining that room: what waited before is the room's after it */
long hw_in_room[HELD_MAX]; /* spec 073: the room it is a member of (its row + 1), 0 none: off the ready list */

void hw_mark_ready(long i)
{
    if (hw_ready_at[i] || hw_busy[i] || hw_queued[i] == 0 || hw_in_room[i]) return;
    hw_ready_at[i] = sv_stamp();
    hw_ready_n++;
}

/* A message or an end for the message function (kind 't', 'b', 'e'). */
static void hw_queue_add(long i, char kind, char *p, long n)
{
    if (!hw_queue[i]) {
        SB *sb = sb_new();
        hw_queue[i] = sb;
        hw_qoff[i] = 0;
    }
    long stamp = sv_stamp(); /* spec 073: a room takes its members' messages in arrival order */
    sb_byte(hw_queue[i], kind);
    sb_bytes(hw_queue[i], (char *)&n, 8);
    sb_bytes(hw_queue[i], (char *)&stamp, 8);
    sb_bytes(hw_queue[i], p, n);
    hw_queued[i]++;
    hw_queue_bytes[i] += n + MSG_HEAD;
    hw_all_bytes += n + MSG_HEAD;
    if (kind != 'e') hw_received[i]++;
    if (kind != 'e' && h_reading[i] && !hw_room(i)) { /* R4: back-pressure */
        h_reading[i] = 0;
        hw_squeezed = 1;
        if (h_fd[i] >= 0) held_ctl(EPOLL_CTL_MOD, i, h_waiting[i] != 0);
    }
    hw_mark_ready(i);
}

/* A frame the server sends: opcode and payload. */
static Str *hw_frame(int opcode, char *p, long n)
{
    char head[4] = {(char)(0x80 | opcode), (char)n, 0, 0};
    long hn = 2;
    if (n >= 126) head[1] = 126, head[2] = (char)(n >> 8), head[3] = (char)n, hn = 4; /* (control frames only: n < 65536) */
    Str *f = alloc_obj(OBJ_STR, hn + n + 9);
    f->len = hn + n;
    mem_copy(f->data, head, hn);
    if (n) mem_copy(f->data + hn, p, n);
    return f;
}

/* One log record for the end of row i's conversation. */
static void hw_log_end(long i, char *why, long code)
{
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_cstr(sb, "\"request_id\":");
    json_str_into(sb, h_label[i] ? h_label[i] : str_new("", 0));
    sb_cstr(sb, ",\"id\":");
    int_to_dec(sb, hw_id(i));
    sb_cstr(sb, ",\"ms\":");
    int_to_dec(sb, sys_clock_ms() - h_started[i]);
    sb_cstr(sb, ",\"received\":");
    int_to_dec(sb, hw_received[i]);
    sb_cstr(sb, ",\"sent\":");
    int_to_dec(sb, hw_sent[i]);
    sb_cstr(sb, ",\"end\":\"");
    sb_cstr(sb, why);
    sb_cstr(sb, "\",\"code\":");
    int_to_dec(sb, code);
    Str *fields = sb_finish(sb);
    GC_ROOT(&fields);
    rt_log_no_request = 1;
    rt_log_write(1, str_from_cstr("\"held_ended\""), fields);
    rt_log_no_request = 0;
    GC_UNROOT(2);
}

/* The row is free when its end was delivered and its descriptor is closed. */
static void hw_release(long i)
{
    if (!hw_end_done[i] || h_fd[i] >= 0) return;
    if (hw_ready_at[i]) hw_ready_n--;
    hw_ready_at[i] = 0;
    hw_text[i] = hw_proto[i] = 0;
    hw_in[i] = hw_parts[i] = 0;
    hw_count_in(i);
    hw_queue_clear(i);
    hw_in_room[i] = 0;
    hw_gen[i]++;
    held_free_row(i);
}

/* Row i's conversation ends (research R6): logged; a close frame (code > 0) written as far as the
 * socket takes it; the socket closed now, or after the client's close (wait: the program closed it);
 * the end queued for the message function. reason: the Ending case; code: for the case and the log. */
static void hw_end(long i, char *reason, long code, Str *close_frame, int wait)
{
    int drop = wait || code == 1011 || code == 1001; /* the program closed it, its message function failed, or the server stops */
    if (hw_ended[i]) {
        if (!wait) {
            held_close_row(i);
            hw_release(i);
        }
        return;
    }
    GC_ROOT(&close_frame);
    hw_ended[i] = 1;
    hw_log_end(i, reason, code);
    if (close_frame && h_fd[i] >= 0) held_send(i, close_frame, 0);
    if (wait && h_fd[i] >= 0) {
        hw_closing[i] = sys_clock_ms();
        hw_resume(i); /* (reading may have been paused: the client's close must be read) */
    } else {
        held_close_row(i);
    }
    hw_in[i] = hw_parts[i] = 0;
    hw_count_in(i);
    hw_part_kind[i] = 0;
    /* closed by the server: the messages not yet handled are dropped (else they come before the end) */
    if (drop && hw_queue[i]) {
        hw_queue_clear(i);
        if (hw_ready_at[i]) hw_ready_n--;
        hw_ready_at[i] = 0;
    }
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_cstr(sb, reason);
    sb_byte(sb, '\n');
    int_to_dec(sb, code);
    sb_cstr(sb, "\n0\n");
    hw_queue_add(i, 'e', sb->ptr, sb->len);
    GC_UNROOT(2);
}

/* A protocol failure: the close frame with code, the socket closed at once (as std.websocket's fail). */
static void hw_fail(long i, long code)
{
    char c[2] = {(char)(code >> 8), (char)code};
    Str *f = hw_frame(8, c, 2);
    hw_end(i, code == 1009 ? "too_large" : "closed", code, f, 0);
}

/* held.c: the row is dropped (client_gone, not_reading). */
void hw_drop(long i, char *why)
{
    hw_end(i, why, 0, 0, 0);
}

/* The client's close frame (payload p[0..n)): checked as parse_close, answered with its code, ended. */
static void hw_closed_by_client(long i, char *p, long n)
{
    if (hw_closing[i]) { /* the answer to our close: done */
        hw_closing[i] = 0;
        held_close_row(i);
        hw_release(i);
        return;
    }
    long code = 1005;
    if (n == 1) {
        hw_fail(i, 1002);
        return;
    }
    if (n >= 2) {
        code = ((unsigned char)p[0] << 8) | (unsigned char)p[1];
        int may = (code >= 1000 && code <= 1003) || (code >= 1007 && code <= 1014) || (code >= 3000 && code <= 4999);
        if (!may) {
            hw_fail(i, 1002);
            return;
        }
        if (utf8_validate(p + 2, n - 2) >= 0) {
            hw_fail(i, 1007);
            return;
        }
    }
    Str *echo = hw_frame(8, p, n >= 2 ? 2 : 0);
    GC_ROOT(&echo);
    Str *reason = str_new(n > 2 ? p + 2 : "", n > 2 ? n - 2 : 0);
    GC_ROOT(&reason);
    if (hw_ended[i]) {
        GC_UNROOT(2);
        return;
    }
    hw_ended[i] = 1;
    hw_log_end(i, "closed", code);
    held_send(i, echo, 0);
    held_close_row(i);
    hw_in[i] = hw_parts[i] = 0;
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_cstr(sb, "closed\n");
    int_to_dec(sb, code);
    sb_byte(sb, '\n');
    int_to_dec(sb, reason->len);
    sb_byte(sb, '\n');
    sb_str(sb, reason);
    hw_queue_add(i, 'e', sb->ptr, sb->len);
    GC_UNROOT(3);
}

/* One whole frame of row i (payload already unmasked); 0 when the conversation ended. */
static int hw_frame_in(long i, int fin, int opcode, char *p, long n)
{
    hw_heard[i] = hw_now;
    if (hw_closing[i] && opcode != 8) return 1; /* after our close only the client's close counts */
    if (opcode == 9) {
        Str *pong = hw_frame(10, p, n);
        return held_send(i, pong, 0);
    }
    if (opcode == 10) return 1;
    if (opcode == 8) {
        hw_closed_by_client(i, p, n);
        return 0;
    }
    if (opcode == 0 && !hw_part_kind[i]) {
        hw_fail(i, 1002); /* a continuation frame without a message */
        return 0;
    }
    if (opcode != 0 && hw_part_kind[i]) {
        hw_fail(i, 1002); /* a new message began inside a fragmented one */
        return 0;
    }
    if (opcode) hw_part_kind[i] = (char)opcode;
    if (!fin || hw_parts[i]) {
        if (!hw_parts[i]) {
            SB *sb = sb_new();
            hw_parts[i] = sb;
        }
        sb_bytes(hw_parts[i], p, n);
        if (!fin) return 1;
        p = hw_parts[i]->ptr;
        n = hw_parts[i]->len;
    }
    int kind = hw_part_kind[i];
    hw_part_kind[i] = 0;
    SB *whole = hw_parts[i];
    GC_ROOT(&whole);
    hw_parts[i] = 0;
    if (kind == 1 && utf8_validate(p, n) >= 0) {
        GC_UNROOT(1);
        hw_fail(i, 1007);
        return 0;
    }
    hw_queue_add(i, kind == 1 ? 't' : 'b', p, n);
    GC_UNROOT(1);
    return 1;
}

/* The whole frames at the start of hw_in[i], taken off it; 0 when the conversation ended. */
static int hw_parse(long i)
{
    SB *in = hw_in[i];
    long at = 0;
    while (in && in->len - at >= 2) {
        unsigned char *q = (unsigned char *)in->ptr + at;
        long have = in->len - at;
        int fin = q[0] >> 7, opcode = q[0] & 15;
        if ((q[0] >> 4) & 7) return hw_fail(i, 1002), 0; /* reserved bits are set */
        if ((opcode >= 3 && opcode <= 7) || opcode >= 11) return hw_fail(i, 1002), 0; /* a reserved opcode */
        if (!(q[1] & 128)) return hw_fail(i, 1002), 0; /* a frame from the client is not masked */
        long size = q[1] & 127, head = 2;
        if (size == 126) {
            if (have < 4) break;
            size = (q[2] << 8) | q[3];
            head = 4;
            if (size < 126) return hw_fail(i, 1002), 0; /* not the shortest form */
        } else if (size == 127) {
            if (have < 10) break;
            if (q[2] & 128) return hw_fail(i, 1002), 0; /* the top bit is set */
            if (q[2] | q[3] | q[4]) return hw_fail(i, 1009), 0;
            size = 0;
            for (int k = 2; k < 10; k++) size = size << 8 | q[k];
            head = 10;
            if (size < 65536) return hw_fail(i, 1002), 0;
        }
        if (opcode >= 8 && (size > 125 || !fin)) return hw_fail(i, 1002), 0; /* a control frame too long or in fragments */
        if (opcode < 8 && size + (hw_parts[i] ? hw_parts[i]->len : 0) > hw_limit[i]) return hw_fail(i, 1009), 0;
        if (have < head + 4 + size) break;
        unsigned char *key = q + head, *pay = q + head + 4;
        for (long k = 0; k < size; k++) pay[k] ^= key[k & 3];
        GC_ROOT(&in);
        int going = hw_frame_in(i, fin, opcode, (char *)pay, size);
        GC_UNROOT(1);
        if (!going) return 0;
        at += head + 4 + size;
    }
    if (!in) return 1;
    if (at == in->len) {
        hw_in[i] = 0;
    } else if (at) {
        SB *rest = sb_new();
        GC_ROOT(&in);
        GC_ROOT(&rest);
        sb_bytes(rest, in->ptr + at, in->len - at);
        hw_in[i] = rest;
        GC_UNROOT(2);
    }
    return 1;
}

/* What row i's client sent is taken, or its hang-up (hup). */
static void hw_read(long i, int hup)
{
    char buf[16384];
    long total = 0;
    hw_moved[i] = hw_now = sys_clock_ms();
    while (h_fd[i] >= 0 && h_reading[i] && total < READ_ROUND) {
        long n = vo_syscall6(SYS_recvfrom, h_fd[i], (long)buf, sizeof buf, MSG_DONTWAIT, 0, 0);
        if (n == -E_INTR) continue;
        if (n == -E_AGAIN) break;
        if (n <= 0) { /* the client closed its side, or the connection broke */
            if (hw_closing[i]) {
                hw_closing[i] = 0;
                held_close_row(i);
                hw_release(i);
            } else {
                hw_drop(i, "client_gone");
            }
            return;
        }
        total += n;
        if (!hw_in[i]) {
            SB *sb = sb_new();
            hw_in[i] = sb;
        }
        sb_bytes(hw_in[i], buf, n);
        if (!hw_parse(i)) return;
    }
    if (hup && h_fd[i] >= 0) hw_drop(i, "client_gone");
}

/* held.c: row i is readable, or its client hung up (hup). */
void hw_readable(long i, int hup)
{
    if (hup || hw_ended[i] || hw_room(i)) { /* (without room not even one read: many rows' add up) */
        hw_read(i, hup);
        hw_count_in(i);
        if (h_kind[i] != 2 || h_fd[i] < 0 || !h_reading[i] || hw_ended[i]) return;
        if (hw_first < 0 && hw_in_n[i] > READ_ROUND) hw_first = i;
        if (hw_room(i)) return;
    }
    hw_squeezed = 1;
    h_reading[i] = 0;
    held_ctl(EPOLL_CTL_MOD, i, h_waiting[i] != 0);
}

/* held.c, once a second (R8): a ping when nothing was heard from the client for 25 s (and none was sent
 * for as long: a client that only reads is asked too, not only a quiet one); client_gone after 60 s
 * without a frame; a close the client has not answered in 5 s ends the wait. */
void hw_tick(long i, long now)
{
    if (hw_closing[i]) {
        if (now - hw_closing[i] >= CLOSE_WAIT_MS) {
            hw_closing[i] = 0;
            held_close_row(i);
            hw_release(i);
        }
        return;
    }
    if (hw_ended[i]) return;
    if (hw_in_n[i] > READ_ROUND && hw_all_bytes + hw_in_all >= gc_limit / 4) { /* it holds memory others wait for */
        char b;
        int more = vo_syscall6(SYS_recvfrom, h_fd[i], (long)&b, 1, MSG_DONTWAIT | MSG_PEEK, 0, 0) > 0;
        /* (one with more to read waits for its turn; three times as long, or those that never finish hold it) */
        if (now - hw_moved[i] >= (more ? 3 * STALL_MS : STALL_MS)) {
            hw_drop(i, "client_gone");
            return;
        }
    }
    if (!h_reading[i] && hw_room(i)) hw_resume(i); /* (paused for all: no take of its own resumes it) */
    if (!h_reading[i]) { /* paused: its frames, pongs too, wait unread; the server is slow, not the client */
        hw_heard[i] = now;
        return;
    }
    if (now - hw_heard[i] >= SILENCE_MS) {
        hw_drop(i, "client_gone");
        return;
    }
    if (now - hw_heard[i] >= PING_MS && now - hw_pinged[i] >= PING_MS) {
        hw_pinged[i] = now;
        Str *ping = hw_frame(9, "", 0);
        held_send(i, ping, 0);
    }
}

/* held.c, the server stops with a teardown (spec 072, R5): closed with 1001 at once (no closing exchange),
 * logged as today, waiting messages dropped, the end (stopping) queued for the message function. A row
 * already ended keeps its one end item; one waiting for the client's close stops waiting. */
void hw_stop_ending(long i)
{
    if (hw_ended[i]) {
        if (hw_closing[i]) {
            hw_closing[i] = 0;
            held_close_row(i);
            hw_release(i);
        }
        return;
    }
    char c[2] = {0x03, (char)0xE9}; /* 1001 */
    Str *f = hw_frame(8, c, 2);
    hw_end(i, "stopping", 1001, f, 0);
}

/* Spec 072: the stop's end-call window passed: every conversation row whose end was not delivered is
 * freed without it (as hw_stop); how many. */
long hw_cut_ends(void)
{
    long n = 0;
    for (long i = 0; i < HELD_MAX; i++) {
        if (h_kind[i] != 2 || hw_end_done[i]) continue;
        n++;
        hw_stop(i);
    }
    return n;
}

/* held.c, the server stops (FR-018): closed with 1001, logged, no end call, the row free at once. */
void hw_stop(long i)
{
    if (h_fd[i] >= 0) {
        if (!hw_ended[i]) {
            char c[2] = {0x03, (char)0xE9}; /* 1001 */
            Str *f = hw_frame(8, c, 2);
            held_send(i, f, 0);
            if (!hw_ended[i]) hw_log_end(i, "stopping", 1001);
        }
        held_close_row(i);
    }
    if (hw_ready_at[i]) hw_ready_n--;
    hw_ready_at[i] = 0;
    hw_busy[i] = 0;
    hw_queue_clear(i);
    hw_ended[i] = hw_end_done[i] = 1;
    hw_release(i);
}

/* Holds fd as a conversation (research R2): spec as std.websocket writes it ("bound\nlimit\nprotocol\n
 * label\nfirst count\ntext length\n" text, then the topics each followed by "\n"); first: the 101 answer
 * and the first frames. 1 with *id, or 0 with *why. */
int hw_hold(long fd, Str *spec, Str *first, long *id, char **why)
{
    GC_ROOT(&spec);
    GC_ROOT(&first);
    long at = 0;
    long bound = held_number(spec, &at), limit = held_number(spec, &at);
    long p0 = at;
    while (at < spec->len && spec->data[at] != '\n') at++;
    Str *proto = str_new(spec->data + p0, at - p0);
    GC_ROOT(&proto);
    at++;
    long l0 = at;
    while (at < spec->len && spec->data[at] != '\n') at++;
    Str *label = str_new(spec->data + l0, at - l0);
    GC_ROOT(&label);
    at++;
    long count = held_number(spec, &at), tlen = held_number(spec, &at);
    if (at + tlen > spec->len) tlen = spec->len - at > 0 ? spec->len - at : 0;
    Str *text = str_new(spec->data + at, tlen);
    GC_ROOT(&text);
    Str *topics = str_new(spec->data + at + tlen, spec->len - at - tlen);
    GC_ROOT(&topics);
    long i = held_add(fd, 2, bound, label, topics, str_new("", 0), count, why);
    if (i >= 0) { /* (set up before the first write, which may end the conversation at once) */
        hw_text[i] = text;
        hw_proto[i] = proto;
        hw_limit[i] = limit > 0 ? limit : 1L << 20;
        hw_in[i] = hw_parts[i] = hw_queue[i] = 0;
        hw_part_kind[i] = 0;
        hw_queue_clear(i);
        hw_busy[i] = 0;
        hw_ready_at[i] = 0;
        hw_heard[i] = sys_clock_ms();
        hw_pinged[i] = 0;
        hw_closing[i] = 0;
        hw_in_room[i] = 0; /* spec 073 */
        hw_ended[i] = hw_end_done[i] = 0;
        hw_received[i] = 0;
        hw_sent[i] = count;
        *id = hw_id(i);
        held_send(i, first, 0);
    }
    GC_UNROOT(6);
    return i >= 0;
}

long hw_ready_count(void)
{
    return hw_ready_n;
}

/* The row whose message waits longest for a worker, and its stamp; -1 when none waits.
 * ponytail: a scan over the used rows; a list kept in stamp order when servers hold many more. */
long hw_ready_oldest(long *stamp)
{
    long best = -1;
    for (long i = 0; hw_ready_n && i < HELD_MAX; i++)
        if (h_kind[i] == 2 && hw_ready_at[i] && (best < 0 || hw_ready_at[i] < hw_ready_at[best])) best = i;
    *stamp = best >= 0 ? hw_ready_at[best] : 0;
    return best;
}

/* The next delivery of row i for a worker (data-model.md "Delivery text"); the row is busy until
 * hw_delivered. *end: it is the end. */
/* Spec 073: row i's conversation as a delivery text begins: id, text, topics, protocol (each a line). */
static void hw_conv_into(SB *sb, long i)
{
    int_to_dec(sb, hw_id(i));
    sb_byte(sb, '\n');
    int_to_dec(sb, hw_text[i] ? hw_text[i]->len : 0);
    sb_byte(sb, '\n');
    if (hw_text[i]) sb_str(sb, hw_text[i]);
    int_to_dec(sb, hw_count(h_topics[i]));
    sb_byte(sb, '\n');
    if (h_topics[i]) sb_str(sb, h_topics[i]);
    if (hw_proto[i]) sb_str(sb, hw_proto[i]);
    sb_byte(sb, '\n');
}

Str *hw_conv_text(long i)
{
    SB *sb = sb_new();
    GC_ROOT(&sb);
    hw_conv_into(sb, i);
    Str *r = sb_finish(sb);
    GC_UNROOT(1);
    return r;
}

/* Spec 073: the arrival stamp of row i's next message (or end) for its room; 0 when it has none or one is
 * being handled. */
long hw_head_stamp(long i)
{
    if (hw_busy[i] || !hw_queued[i] || !hw_queue[i]) return 0;
    long st;
    mem_copy((char *)&st, hw_queue[i]->ptr + hw_qoff[i] + 9, 8);
    return st > hw_joined[i] ? st : hw_joined[i];
}

/* Spec 073: row i joins (add) or leaves topic t; 0 when it would have 17 (leaving a room's topic always
 * works, even when it was the last). */
int hw_topic(long i, Str *t, int add)
{
    if (h_kind[i] != 2) return 0;
    Str *r = hw_topics_with(h_topics[i], t, add);
    if (!r && add) return 0;
    h_topics[i] = r ? r : str_new("", 0);
    return 1;
}

/* Spec 073: whether row i may take one more topic. */
int hw_topic_room(long i)
{
    return hw_count(h_topics[i]) < 16;
}

/* Spec 073: row i joins a room: off the ready list (its messages are the room's now). */
void hw_unready(long i)
{
    if (hw_ready_at[i]) hw_ready_n--;
    hw_ready_at[i] = 0;
}

Str *hw_take(long i, int *end)
{
    SB *q = hw_queue[i];
    char kind = q->ptr[hw_qoff[i]];
    long n;
    mem_copy((char *)&n, q->ptr + hw_qoff[i] + 1, 8);
    long from = hw_qoff[i] + MSG_HEAD;
    hw_qoff[i] = from + n;
    hw_queued[i]--;
    hw_queue_bytes[i] -= n + MSG_HEAD;
    hw_all_bytes -= n + MSG_HEAD;
    hw_busy[i] = 1;
    if (hw_ready_at[i]) hw_ready_n--;
    hw_ready_at[i] = 0;
    *end = kind == 'e';
    SB *sb = sb_new();
    GC_ROOT(&sb);
    GC_ROOT(&q);
    hw_conv_into(sb, i);
    sb_byte(sb, kind);
    sb_byte(sb, '\n');
    sb_bytes(sb, q->ptr + from, n);
    if (hw_qoff[i] >= q->len) {
        hw_queue[i] = 0;
        hw_qoff[i] = 0;
    } else if (hw_qoff[i] > q->len / 2) { /* what was taken is let go (else a queue never empty grows) */
        SB *rest = sb_new();
        GC_ROOT(&rest);
        sb_bytes(rest, q->ptr + hw_qoff[i], q->len - hw_qoff[i]);
        hw_queue[i] = rest;
        hw_qoff[i] = 0;
        GC_UNROOT(1);
    }
    Str *r = sb_finish(sb);
    GC_UNROOT(2);
    if (!hw_ended[i] && hw_room(i)) hw_resume(i);
    hw_resume_squeezed();
    return r;
}

/* One held_failed record: the message function failed for row i. */
static void hw_log_failed(long i, Str *error)
{
    GC_ROOT(&error);
    SB *sb = sb_new();
    GC_ROOT(&sb);
    sb_cstr(sb, "\"request_id\":");
    json_str_into(sb, h_label[i] ? h_label[i] : str_new("", 0));
    sb_cstr(sb, ",\"id\":");
    int_to_dec(sb, hw_id(i));
    sb_cstr(sb, ",\"error\":");
    json_str_into(sb, error ? error : str_new("", 0));
    Str *fields = sb_finish(sb);
    GC_ROOT(&fields);
    rt_log_no_request = 1;
    rt_log_write(2, str_from_cstr("\"held_failed\""), fields);
    rt_log_no_request = 0;
    GC_UNROOT(3);
}

/* A worker finished row i's delivery (research R7): ok, or failed (a message: logged, closed with 1011);
 * an end delivered frees the row. */
void hw_delivered(long id, int end, int ok, Str *error)
{
    long i = (id - 1) % HELD_MAX;
    if (id < 1 || h_kind[i] != 2 || hw_gen[i] != (id - 1) / HELD_MAX) return; /* freed meanwhile (the stop) */
    GC_ROOT(&error);
    hw_busy[i] = 0;
    if (end) {
        hw_end_done[i] = 1;
        if (!ok) {
            hw_log_failed(i, error);
        }
        hw_release(i);
        GC_UNROOT(1);
        return;
    }
    if (!ok) {
        hw_log_failed(i, error);
        char c[2] = {0x03, (char)0xF3}; /* 1011 */
        Str *f = hw_frame(8, c, 2);
        if (!hw_ended[i]) hw_end(i, "closed_by_server", 1011, f, 0); /* (ended: its close goes on) */
    }
    hw_mark_ready(i);
    GC_UNROOT(1);
}

/* The id written as decimal text in a. */
static long hw_id_of(Str *a)
{
    long at = 0;
    return a->len ? held_number(a, &at) : -1;
}

/* An operation a worker or the background process asks for (research R5): 6 send (a: the id, b: the
 * frame), 7 publish (a: the topic, b: "left-out id\n" and the frame; *count), 8 join and 9 leave (a: the
 * id, b: the topic), 10 close (a: the id, b: the close frame). The answer byte: 1 done, 2 no such id,
 * 5 a 17th topic. */
int hw_op(long op, Str *a, Str *b, long *count)
{
    if (op >= 16) return rm_op(op, a, b, count); /* spec 073: rooms (src/rooms.c) */
    GC_ROOT(&a);
    GC_ROOT(&b);
    int what = 1;
    *count = 0;
    if (op == 7) {
        long at = 0, left = held_number(b, &at);
        Str *frame = str_new(b->data + at, b->len - at);
        GC_ROOT(&frame);
        for (long i = 0; i < HELD_MAX; i++) { /* ponytail: every row is scanned, as spec 070's publish */
            if (h_kind[i] != 2 || h_fd[i] < 0 || hw_ended[i] || hw_closing[i] || hw_id(i) == left) continue;
            if (!hw_has(h_topics[i], a->data, a->len)) continue;
            (*count)++;
            hw_sent[i]++;
            held_send(i, frame, 0);
        }
        GC_UNROOT(3);
        return 1;
    }
    long i = hw_row(hw_id_of(a));
    if (i < 0 || hw_closing[i]) {
        GC_UNROOT(2);
        return 2;
    }
    if (op == 6) {
        hw_sent[i]++;
        held_send(i, b, 0);
    } else if (op == 8 || op == 9) {
        Str *t = hw_topics_with(h_topics[i], b, op == 8);
        if (t) h_topics[i] = t;
        else what = 5;
    } else if (op == 10) {
        hw_end(i, "closed_by_server", hw_close_code(b), b, 1);
    }
    GC_UNROOT(2);
    return what;
}

/* ---- shared helpers ---- */

/* The decimal number at *at in s, ending at "\n" (passed); 0 for none. */
long held_number(Str *s, long *at)
{
    long n = 0;
    while (*at < s->len && s->data[*at] != '\n') {
        if ((unsigned)(s->data[*at] - '0') <= 9 && n < 1L << 50) n = n * 10 + s->data[*at] - '0';
        (*at)++;
    }
    (*at)++;
    return n;
}

/* 1 when topics (names, each followed by "\n") has the name t[0..n). */
static int hw_has(Str *topics, char *t, long n)
{
    for (long at = 0; topics && at < topics->len;) {
        long end = at;
        while (end < topics->len && topics->data[end] != '\n') end++;
        if (end - at == n && mem_eq(topics->data + at, t, n)) return 1;
        at = end + 1;
    }
    return 0;
}

static long hw_count(Str *topics)
{
    long n = 0;
    for (long i = 0; topics && i < topics->len; i++) n += topics->data[i] == '\n';
    return n;
}

/* topics with t added or removed; 0 when that would leave none or 17 (a conversation has 1 to 16). */
static Str *hw_topics_with(Str *topics, Str *t, int add)
{
    GC_ROOT(&topics);
    GC_ROOT(&t);
    Str *r = topics;
    if (add && !hw_has(topics, t->data, t->len)) {
        if (hw_count(topics) >= 16) {
            r = 0;
        } else {
            SB *sb = sb_new();
            GC_ROOT(&sb);
            sb_str(sb, topics);
            sb_str(sb, t);
            sb_byte(sb, '\n');
            r = sb_finish(sb);
            GC_UNROOT(1);
        }
    } else if (!add && hw_has(topics, t->data, t->len)) {
        SB *sb = sb_new();
        GC_ROOT(&sb);
        for (long at = 0; at < topics->len;) {
            long end = at;
            while (topics->data[end] != '\n') end++;
            if (!(end - at == t->len && mem_eq(topics->data + at, t->data, t->len))) sb_bytes(sb, topics->data + at, end + 1 - at);
            at = end + 1;
        }
        r = sb->len ? sb_finish(sb) : 0;
        GC_UNROOT(1);
    }
    GC_UNROOT(2);
    return r;
}

/* ---- the test registry (R13): under `vo test`, outside a server ---- */

#define HT_MAX 4096
static Str *ht_text[HT_MAX], *ht_topics[HT_MAX]; /* (globals are collector roots) */
static SB *ht_sent[HT_MAX];
static long ht_closed[HT_MAX];
static long ht_n;      /* conversations registered by this test; ids are 1 .. ht_n */
static SB *ht_accepted; /* per ws_hold: id, text length, text, topic count, topics, first length, first frames */
static SB *ht_published; /* per publish: topic, frame length (each a line), frame */

/* Spec 073 (research R11): the registry's rooms: by scripted_room and open_room under vo test. */
#define HR_MAX 256    /* (hr_mem: 256 x 32 x 8 bytes, 64 KiB) */
#define HR_MEMBERS 32
static Str *hr_name[HR_MAX], *hr_state[HR_MAX]; /* (hr_state: open_room's first state, else 0) */
static long hr_mem[HR_MAX][HR_MEMBERS], hr_nmem[HR_MAX], hr_tick[HR_MAX];
static char hr_open[HR_MAX];
static long hr_n;

void held_ws_test_reset(void)
{
    for (long i = 0; i < ht_n; i++) ht_text[i] = ht_topics[i] = 0, ht_sent[i] = 0, ht_closed[i] = 0;
    ht_n = 0;
    ht_accepted = ht_published = 0;
    for (long r = 0; r < hr_n; r++) hr_name[r] = hr_state[r] = 0;
    hr_n = 0;
}

/* A new conversation with text and topics (names each followed by "\n"); its id, 0 when full. */
static long ht_add(Str *text, Str *topics)
{
    if (ht_n >= HT_MAX) return 0;
    ht_text[ht_n] = text;
    ht_topics[ht_n] = topics;
    ht_closed[ht_n] = 0;
    ht_sent[ht_n] = 0;
    return ++ht_n;
}

/* The row of an open conversation id, or -1. */
static long ht_open(Str *id)
{
    long at = 0, n = held_number(id, &at);
    return n >= 1 && n <= ht_n && !ht_closed[n - 1] ? n - 1 : -1;
}

static void ht_send(long i, char *frame, long len)
{
    if (!ht_sent[i]) {
        SB *sb = sb_new();
        ht_sent[i] = sb;
    }
    sb_bytes(ht_sent[i], frame, len);
}

/* ws_hold under test: spec as std.websocket writes it ("bound\nlimit\nprotocol\nlabel\nfirst count\ntext
 * length\n" text, then the topics each followed by "\n"); first: the 101 answer and the first frames.
 * The conversation's id. */
static long ht_hold(Str *spec, Str *first)
{
    GC_ROOT(&spec);
    GC_ROOT(&first);
    long at = 0;
    for (int k = 0; k < 5; k++) held_number(spec, &at); /* bound, limit, protocol, label, count (unused here) */
    long tlen = held_number(spec, &at);
    if (at + tlen > spec->len) tlen = spec->len - at;
    Str *text = str_new(spec->data + at, tlen);
    GC_ROOT(&text);
    Str *topics = str_new(spec->data + at + tlen, spec->len - at - tlen);
    GC_ROOT(&topics);
    long id = ht_add(text, topics);
    long head = 0; /* the frames follow the 101 answer's blank line */
    while (head + 4 <= first->len && !mem_eq(first->data + head, "\r\n\r\n", 4)) head++;
    head = head + 4 <= first->len ? head + 4 : first->len;
    if (!ht_accepted) {
        SB *sb = sb_new();
        ht_accepted = sb;
    }
    held_line(ht_accepted, id);
    held_line(ht_accepted, text->len);
    sb_str(ht_accepted, text);
    held_line(ht_accepted, hw_count(topics));
    sb_str(ht_accepted, topics);
    held_line(ht_accepted, first->len - head);
    sb_bytes(ht_accepted, first->data + head, first->len - head);
    GC_UNROOT(4);
    return id;
}

/* A closing frame's code (1005 for none). */
static long hw_close_code(Str *frame)
{
    long at = (frame->len >= 2 && (frame->data[1] & 127) < 126) ? 2 : 4;
    if (frame->len < at + 2) return 1005;
    return ((unsigned char)frame->data[at] << 8) | (unsigned char)frame->data[at + 1];
}

/* Spec 073: the open registry room named n, or -1. */
static long hr_find(char *p, long n)
{
    for (long r = hr_n - 1; r >= 0; r--)
        if (hr_open[r] && hr_name[r]->len == n && mem_eq(hr_name[r]->data, p, n)) return r;
    return -1;
}

static void hr_member(long r, long id, int add);

/* Registry conversation id leaves any open room but r (as the server's rm_add_member does). */
static void hr_leave_others(long r, long id)
{
    for (long q = 0; q < hr_n; q++) {
        if (q == r || !hr_open[q]) continue;
        for (long k = 0; k < hr_nmem[q]; k++)
            if (hr_mem[q][k] == id) {
                hr_member(q, id, 0);
                break;
            }
    }
}

/* Registry conversation id joins (add) or leaves room r: its topics follow. 0 when r is full. */
static int hr_full;
static void hr_member(long r, long id, int add)
{
    long k = 0;
    while (k < hr_nmem[r] && hr_mem[r][k] != id) k++;
    if (add && k == hr_nmem[r] && k >= HR_MEMBERS) {
        hr_full = 1;
        return;
    }
    if (add && k == hr_nmem[r]) {
        hr_leave_others(r, id);
        hr_mem[r][hr_nmem[r]++] = id;
    }
    if (!add && k < hr_nmem[r]) hr_mem[r][k] = hr_mem[r][--hr_nmem[r]];
    if (id >= 1 && id <= ht_n) {
        Str *t = hw_topics_with(ht_topics[id - 1], hr_name[r], add);
        if (t || !add) ht_topics[id - 1] = t ? t : str_new("", 0);
    }
}

static long hr_new(Str *name, long tick)
{
    if (hr_n >= HR_MAX) return -1;
    long r = hr_n++;
    hr_name[r] = name;
    hr_state[r] = 0;
    hr_nmem[r] = 0;
    hr_tick[r] = tick;
    hr_open[r] = 1;
    return r;
}

/* Rooms' operations 16 to 25 under test (contracts/rooms.md): 16 open, 17 join, 18 leave, 19 close, 20 tick
 * (the server's forms), 21 scripted_room (a: name; b: ids each a line), 22 room_state (a: name: "open\n
 * tick\ncount\n" and the ids each a line; "" when none), 23 room_opened (the first states: count, then
 * each "length\n" and its bytes). */
static Str *hr_test_op(long op, Str *a, Str *b, int *bad)
{
    GC_ROOT(&a);
    GC_ROOT(&b);
    Str *r = 0;
    GC_ROOT(&r);
    long at = 0;
    while (at < a->len && a->data[at] != '\n') at++;
    long nlen = at, room = hr_find(a->data, nlen), bat = 0;
    hr_full = 0;
    if (op == 16 || op == 21) {
        long tat = at + 1, tick = op == 16 ? held_number(a, &tat) : 0;
        long count = op == 16 ? held_number(b, &bat) : -1;
        if (room >= 0) {
            r = str_from_cstr("taken");
        } else {
            Str *name = str_new(a->data, nlen);
            long nr = hr_new(name, tick);
            if (nr < 0) {
                r = str_from_cstr("full");
            } else {
                for (long m = 0; count < 0 ? bat < b->len : m < count; m++) hr_member(nr, held_number(b, &bat), 1);
                if (op == 16) hr_state[nr] = str_new(b->data + bat, b->len - bat);
                r = str_from_cstr("ok");
            }
        }
    } else if (op >= 17 && op <= 20) {
        if (room < 0) {
            r = str_from_cstr("gone");
        } else {
            long x = held_number(b, &bat);
            if (op == 17 || op == 18) hr_member(room, x, op == 17);
            if (op == 19) {
                while (hr_nmem[room]) hr_member(room, hr_mem[room][0], 0);
                hr_open[room] = 0;
            }
            if (op == 20) hr_tick[room] = x;
            r = str_from_cstr("ok");
        }
    } else if (op == 22) {
        long q = -1;
        for (long k = hr_n - 1; k >= 0 && q < 0; k--)
            if (hr_name[k]->len == nlen && mem_eq(hr_name[k]->data, a->data, nlen)) q = k;
        SB *sb = sb_new();
        GC_ROOT(&sb);
        if (q >= 0) {
            held_line(sb, hr_open[q]);
            held_line(sb, hr_tick[q]);
            held_line(sb, hr_nmem[q]);
            for (long k = 0; k < hr_nmem[q]; k++) held_line(sb, hr_mem[q][k]);
        }
        r = sb_finish(sb);
        GC_UNROOT(1);
    } else if (op == 23) {
        SB *sb = sb_new();
        GC_ROOT(&sb);
        long n = 0;
        for (long k = 0; k < hr_n; k++) n += hr_state[k] != 0;
        held_line(sb, n);
        for (long k = 0; k < hr_n; k++)
            if (hr_state[k]) {
                held_line(sb, hr_state[k]->len);
                sb_str(sb, hr_state[k]);
            }
        r = sb_finish(sb);
        GC_UNROOT(1);
    } else {
        r = str_new("", 0);
    }
    *bad = hr_full;
    if (hr_full) r = str_from_cstr("a test's room has at most 32 members");
    GC_UNROOT(3);
    return r;
}

/* __serve_hold ops 5 to 15 under test; *bad is set for an error value (its text the result). */
Str *held_ws_test_op(long op, Str *a, Str *b, int *bad)
{
    GC_ROOT(&a);
    GC_ROOT(&b);
    Str *r = 0;
    GC_ROOT(&r);
    *bad = 0;
    long i;
    switch (op) {
    case 5: r = int_to_str(ht_hold(a, b)); break;
    case 6:
        if ((i = ht_open(a)) < 0) {
            r = str_from_cstr("gone");
            break;
        }
        ht_send(i, b->data, b->len);
        r = str_from_cstr("ok");
        break;
    case 7: { /* b: "left-out id\n" and the frame */
        long at = 0, left = held_number(b, &at), n = 0;
        for (i = 0; i < ht_n; i++) {
            if (ht_closed[i] || i + 1 == left || !hw_has(ht_topics[i], a->data, a->len)) continue;
            ht_send(i, b->data + at, b->len - at);
            n++;
        }
        if (!ht_published) {
            SB *sb = sb_new();
            ht_published = sb;
        }
        sb_str(ht_published, a);
        sb_byte(ht_published, '\n');
        held_line(ht_published, b->len - at);
        sb_bytes(ht_published, b->data + at, b->len - at);
        r = int_to_str(n);
        break;
    }
    case 8:
    case 9: {
        if ((i = ht_open(a)) < 0) {
            r = str_from_cstr("gone");
            break;
        }
        Str *t = hw_topics_with(ht_topics[i], b, op == 8);
        if (!t) {
            *bad = 1;
            r = str_from_cstr("a conversation has 1 to 16 topics");
            break;
        }
        ht_topics[i] = t;
        r = str_from_cstr("ok");
        break;
    }
    case 10:
        if ((i = ht_open(a)) < 0) {
            r = str_from_cstr("gone");
            break;
        }
        ht_closed[i] = hw_close_code(b);
        r = str_from_cstr("ok");
        break;
    case 11: { /* a: the text; b: the topics, one per line */
        SB *sb = sb_new();
        GC_ROOT(&sb);
        if (b->len) {
            sb_str(sb, b);
            sb_byte(sb, '\n');
        }
        Str *topics = sb_finish(sb);
        r = int_to_str(ht_add(a, topics));
        GC_UNROOT(1);
        break;
    }
    case 12: r = ht_accepted ? str_new(ht_accepted->ptr, ht_accepted->len) : str_new("", 0); break;
    case 13: {
        long at = 0, n = held_number(a, &at);
        r = n >= 1 && n <= ht_n && ht_sent[n - 1] ? str_new(ht_sent[n - 1]->ptr, ht_sent[n - 1]->len) : str_new("", 0);
        break;
    }
    case 14: {
        SB *out = sb_new();
        GC_ROOT(&out);
        SB *p = ht_published;
        for (long at = 0; p && at < p->len;) {
            long end = at, len = 0;
            while (p->ptr[end] != '\n') end++;
            int hit = end - at == a->len && mem_eq(p->ptr + at, a->data, a->len);
            for (at = end + 1; p->ptr[at] != '\n'; at++) len = len * 10 + p->ptr[at] - '0';
            at++;
            if (hit) sb_bytes(out, p->ptr + at, len);
            at += len;
        }
        r = sb_finish(out);
        GC_UNROOT(1);
        break;
    }
    case 15: {
        long at = 0, n = held_number(a, &at);
        if (n < 1 || n > ht_n) {
            r = str_new("", 0);
            break;
        }
        SB *sb = sb_new();
        GC_ROOT(&sb);
        held_line(sb, ht_closed[n - 1]);
        held_line(sb, hw_count(ht_topics[n - 1]));
        sb_str(sb, ht_topics[n - 1]);
        r = sb_finish(sb);
        GC_UNROOT(1);
        break;
    }
    default: r = op >= 16 ? hr_test_op(op, a, b, bad) : str_new("", 0);
    }
    GC_UNROOT(3);
    return r;
}
