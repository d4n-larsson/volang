#!/usr/bin/env python3
"""Spec 073: rooms with state and a tick loop (websocket.with_rooms, open_room, join_room, set_tick).

  rooms.py                   every group but speed
  rooms.py --quick           what `make test` runs (small numbers)
  rooms.py --group NAME      one group: state, ticks, bounds, stop, replay, one, speed
  rooms.py --demo            starts the counter program on a free port, prints the port

Each group runs a vo server on a free port (VoServer of tests/events.py) whose program is kept in this
file, and talks to it with WebSocket clients (tests/held_ws.py's Client).
"""
import json
import os
import signal
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import events as ev  # noqa: E402  VoServer, case, lines, SLOW
from events import VoServer, case, lines  # noqa: E402

QUICK = "--quick" in sys.argv
SLOW = ev.SLOW * (10 if os.environ.get("VO_GC_STRESS") else 1)  # qemu, or the collector at every allocation
import held_ws  # noqa: E402  its Client (it scales events.SLOW on import: set it back, once, for both)
ev.SLOW = held_ws.SLOW = SLOW

COUNTER = r"""import std.http;
import std.metrics;
import std.time;
import std.websocket;

record Count {
    n: int;
    ticks: int;
    skipped: int;
    pad: str;
}

fn setup() -> result[int] {
    return ok(0);
}

fn teardown(n: int) -> result[void] uses console {
    print("bye");
    return ok();
}

fn user_of(query: str) -> str {
    if len(query) > 5 and slice(query, 0, 5) == "user=" {
        return slice(query, 5, len(query));
    }
    return "";
}

fn handle(r: http.Request) -> http.Response uses serve, log {
    if r.path == "/metrics" {
        return new http.Response { status: 200, headers: new list[http.Header], body: metrics.metrics_text(new list[metrics.Metric]) };
    }
    let options = new websocket.HoldOptions { origins: new list[str], protocols: new list[str], max_message: 0, max_held: 0 };
    return websocket.ws_hold(r, options, ["lobby"], user_of(r.query), [websocket.Message.text("welcome")]);
}

fn say(id: websocket.HeldId, t: str) uses serve {
    match websocket.send_to(id, websocket.Message.text(t)) {
        case ok() {
        }
        case err(_) {
        }
    }
}

fn split2(t: str) -> list[str] {
    let sp = find(t, " ");
    if sp < 0 {
        return [t, ""];
    }
    return [slice(t, 0, sp), slice(t, sp + 1, len(t))];
}

fn number(t: str) -> int {
    match parse_int(t) {
        case ok(n) {
            return n;
        }
        case err(_) {
            return 0;
        }
    }
}

fn on_message(n: int, c: websocket.HeldConversation, m: websocket.Incoming) -> result[void] uses serve, console, clock {
    match m {
        case text(t) {
            let w = split2(t);
            if w[0] == "open" {
                match websocket.open_room(w[1], new Count { n: 0, ticks: 0, skipped: 0, pad: "" }, [c.id], 0) {
                    case ok(_) {
                        print("opened " + w[1]);
                    }
                    case err(e) {
                        say(c.id, websocket.room_error_text(e));
                    }
                }
                return ok();
            }
            if w[0] == "openint" {
                match websocket.open_room(w[1], 0, [c.id], 0) {
                    case ok(_) {
                        print("opened " + w[1]);
                    }
                    case err(e) {
                        say(c.id, websocket.room_error_text(e));
                    }
                }
                return ok();
            }
            if w[0] == "join" {
                match websocket.join_room(new websocket.Room { name: w[1] }, c.id) {
                    case ok() {
                    }
                    case err(e) {
                        say(c.id, websocket.room_error_text(e));
                    }
                }
                return ok();
            }
            if w[0] == "sleep" {
                time.sleep(number(w[1]));
                return ok();
            }
            if t == "whoami" {
                say(c.id, "id " + str(c.id.value));
                return ok();
            }
            print("plain " + c.text + " " + t);
            say(c.id, "plain " + t);
            return ok();
        }
        case binary(_) {
            return ok();
        }
        case ended(_) {
            print("ended " + c.text);
            return ok();
        }
    }
}

fn on_room(n: int, room: websocket.Room, s: Count, e: websocket.RoomEvent) -> result[Count] uses serve, console, clock {
    match e {
        case joined(c) {
            print("room " + room.name + " joined " + c.text);
            return ok(s);
        }
        case left(c) {
            print("room " + room.name + " left " + c.text);
            return ok(s);
        }
        case gone(g) {
            print("room " + room.name + " gone " + g.who.text);
            return ok(s);
        }
        case tick(t) {
            print("room " + room.name + " tick " + str(t.skipped));
            return ok(new Count { n: s.n, ticks: s.ticks + 1, skipped: s.skipped + t.skipped, pad: s.pad });
        }
        case closing(why) {
            var reason = "closed";
            if why == websocket.RoomEnd.stopping {
                set reason = "stopping";
            }
            if s.pad == "slowclose" {
                time.sleep(1000);
            }
            print("room " + room.name + " closing " + reason + " " + str(s.n));
            return ok(s);
        }
        case message(m) {
            var t = "";
            match m.message {
                case text(x) {
                    set t = x;
                }
                case binary(_) {
                }
            }
            let w = split2(t);
            if t == "fail" {
                return err("asked to fail");
            }
            if t == "crash" {
                let zero = s.n - s.n;
                print(str(1 / zero));
            }
            if t == "close" {
                try map_err(websocket.close_room(room), websocket.room_error_text);
            }
            if w[0] == "leave" {
                try map_err(websocket.leave_room(room, m.from.id), websocket.room_error_text);
            }
            if w[0] == "move" {
                try map_err(websocket.join_room(new websocket.Room { name: w[1] }, m.from.id), websocket.room_error_text);
            }
            if w[0] == "tick" {
                try map_err(websocket.set_tick(room, number(w[1])), websocket.room_error_text);
            }
            if w[0] == "pull" {
                try map_err(websocket.join_room(room, new websocket.HeldId { value: number(w[1]) }), websocket.room_error_text);
            }
            if w[0] == "slow" {
                time.sleep(number(w[1]));
            }
            if w[0] == "grow" {
                var pad = "0123456789abcdef";
                while len(pad) < number(w[1]) {
                    set pad = pad + pad;
                }
                say(m.from.id, "grown " + str(len(pad)));
                return ok(new Count { n: s.n + 1, ticks: s.ticks, skipped: s.skipped, pad: pad });
            }
            if t == "slowclose" {
                say(m.from.id, "ok");
                return ok(new Count { n: s.n, ticks: s.ticks, skipped: s.skipped, pad: "slowclose" });
            }
            if w[0] == "state" {
                say(m.from.id, "n " + str(s.n) + " ticks " + str(s.ticks) + " skipped " + str(s.skipped) + " pad " + str(len(s.pad)));
                return ok(s);
            }
            let next = new Count { n: s.n + 1, ticks: s.ticks, skipped: s.skipped, pad: s.pad };
            print("room " + room.name + " message " + m.from.text + " " + t + " " + str(next.n));
            say(m.from.id, str(next.n));
            return ok(next);
        }
    }
}

fn main() -> result[void] uses console, clock, log, serve("{P}") {
    try websocket.serve_held("{P}", {W}, {SETUP}, fn(n, r) => handle(r), {ROOMS});
    print("stopped");
    return ok();
}
"""


def counter(w=2, teardown=False, limits=None):
    rooms = "websocket.with_rooms(on_message, on_room)" if not limits else \
        f"websocket.with_rooms_limited(on_message, on_room, {limits[0]}, {limits[1]})"
    return COUNTER.replace("{W}", str(w)).replace("{ROOMS}", rooms).replace(
        "{SETUP}", "http.with_teardown(setup, teardown)" if teardown else "setup")


def start(d, src, extra=()):
    srv = VoServer(d, src, extra=extra)
    if srv.p.poll() is not None:
        print(f"  the server ended at start ({srv.p.returncode}): {open(srv.err_path).read()[-1500:]}")
    return srv


def stop(srv, sig=signal.SIGTERM):
    t = time.time()
    code, out, err = srv.stop(sig)
    return code, out, err, time.time() - t


def records(err, message):
    out = []
    for line in err.splitlines():
        if line.startswith("{"):
            try:
                r = json.loads(line)
            except ValueError:
                continue
            if r.get("message") == message:
                out.append(r)
    return out


def stopped(err):
    r = records(err, "stopped")
    return r[-1] if r else {}


def subdir(d, name):
    p = os.path.join(d, name)
    os.makedirs(p)
    return p


def Client(port, path):
    return held_ws.Client(port, path)


def connect(port, user):
    c = Client(port, f"/join?user={user}")
    c.texts(1)  # welcome
    return c


def out_now(srv):
    return open(srv.out_path).read().splitlines()


def wait_out(srv, pred, timeout=10):
    end = time.time() + timeout * SLOW
    while time.time() < end:
        if pred(out_now(srv)):
            return True
        time.sleep(0.05)
    return False


def pulled_with_waiting_messages(d):
    """A conversation whose message waits on the ready list (no worker free) when it is pulled into a room:
    the message goes to the room, not to the message function."""
    srv = start(d, counter(3))
    a, c, x, y = (connect(srv.port, u) for u in ("ann", "cy", "xi", "yo"))
    c.send_text("whoami")
    cid = c.texts(1, 10)[0].split()[1]
    a.send_text("open p1")
    wait_out(srv, lambda o: "room p1 joined ann" in o)
    x.send_text(f"sleep {1500 * SLOW}")   # two workers busy
    y.send_text(f"sleep {1500 * SLOW}")
    time.sleep(0.2 * SLOW)
    a.send_text(f"slow {300 * SLOW}")    # the third busy with the room
    time.sleep(0.1 * SLOW)
    a.send_text(f"pull {cid}")           # the room's next call, older than cy's message
    time.sleep(0.05 * SLOW)
    c.send_text("hello")                 # waits for a worker, on the ready list
    wait_out(srv, lambda o: any(x2.startswith("room p1 message cy hello") or x2 == "plain cy hello" for x2 in o), 20)
    o = out_now(srv)
    case("state/a conversation pulled into a room while its message waits for a worker: it goes to the room", any(x2.startswith("room p1 message cy hello") for x2 in o) and "plain cy hello" not in o, str(o[-5:]))
    stop(srv)
    for k in (a, c, x, y):
        k.close()


def group_state(d):
    k = 100 if QUICK else 500
    srv = start(subdir(d, "order"), counter(2))
    a, b = connect(srv.port, "ann"), connect(srv.port, "bo")
    a.send_text("open r1")
    wait_out(srv, lambda o: "room r1 joined ann" in o)
    b.send_text("join r1")
    wait_out(srv, lambda o: "room r1 joined bo" in o)

    def send(c, who):
        for j in range(k):
            c.send_text(f"m{j}")

    ths = [threading.Thread(target=send, args=(a, "ann")), threading.Thread(target=send, args=(b, "bo"))]
    for th in ths:
        th.start()
    for th in ths:
        th.join(60)
    got_a, got_b = a.texts(k, 30), b.texts(k, 30)
    wait_out(srv, lambda o: sum(x.startswith("room r1 message") for x in o) >= 2 * k)
    o = out_now(srv)
    msgs = [x.split() for x in o if x.startswith("room r1 message")]
    lines(f"state/{2 * k} messages from two members: each once, the count 1 to {2 * k} in call order", [int(m[5]) for m in msgs], list(range(1, 2 * k + 1)))
    lines("state/each member's messages in the order it sent them", ([m[4] for m in msgs if m[3] == "ann"], [m[4] for m in msgs if m[3] == "bo"]), ([f"m{j}" for j in range(k)], [f"m{j}" for j in range(k)]))
    case("state/the joins came before the messages", o.index("room r1 joined bo") < next(i for i, x in enumerate(o) if x.startswith("room r1 message")), str(o[:6]))
    lines("state/each member was answered with the count after its message", (len(got_a), len(got_b), max(map(int, got_a + got_b))), (k, k, 2 * k))
    # a failing call and a crashing call leave the state as it was
    a.send_text("fail")
    a.send_text("crash")
    a.send_text("after")
    lines("state/after a failing and a crashing call the state is unchanged", a.texts(1, 10), [str(2 * k + 1)])
    # a conversation in no room goes to the message function
    c = connect(srv.port, "cy")
    c.send_text("hello")
    lines("state/a conversation in no room goes to the message function", c.texts(1, 10), ["plain hello"])
    # a second room with the same name
    c.send_text("open r1")
    lines("state/a room's name is unique among open rooms", c.texts(1, 10), ["taken: an open room has this name"])
    # moving a member: left in one room, joined in the other
    c.send_text("open r2")
    wait_out(srv, lambda o: "room r2 joined cy" in o)
    a.send_text("move r2")
    wait_out(srv, lambda o: "room r2 joined ann" in o)
    wait_out(srv, lambda o: "room r1 left ann" in o)
    o = out_now(srv)
    # (each room gets its call; the two rooms' calls run side by side, so their order between rooms is free)
    case("state/a member moved to another room: a left call in the first, a joined call in the second", "room r1 left ann" in o and "room r2 joined ann" in o, str(o[-6:]))
    a.texts(1, 5)  # (the answer to "move")
    # a member's end: one gone call
    b.close()
    wait_out(srv, lambda o: "room r1 gone bo" in o)
    lines("state/a member whose connection ends: one gone call", out_now(srv).count("room r1 gone bo"), 1)
    # closing: the closing call, then the members are back with the message function
    c.send_text("close")
    wait_out(srv, lambda o: any(x.startswith("room r2 closing closed") for x in o))
    a.send_text("hi")
    lines("state/after its room closed a member goes to the message function", a.texts(1, 10), ["plain hi"])
    code, out, err, took = stop(srv)
    fails = records(err, "room_failed")
    pulled_with_waiting_messages(subdir(d, "pull"))
    lines("state/room_failed for the failing and the crashing call", sorted((f["room"], f["event"]) for f in fails), [("r1", "message"), ("r1", "message")])
    case("state/the server stops cleanly", code == 0, f"{code} {err[-300:]}")
    for x in (a, c):
        x.close()


GROUPS = {"state": group_state}
OUTSIDE = {}

def state_of(c):
    """The room's state as the counter program reports it: n, ticks, skipped, pad length."""
    c.send_text("state")
    end = time.time() + 10 * SLOW
    while time.time() < end:
        got = c.texts(1, 10)
        if not got:
            break
        if got[0].startswith("n "):
            w = got[0].split()
            return int(w[1]), int(w[3]), int(w[5]), int(w[7])
    return None


def group_ticks(d):
    srv = start(subdir(d, "rate"), counter(2))
    a = connect(srv.port, "ann")
    a.send_text("open t1")
    wait_out(srv, lambda o: "room t1 joined ann" in o)
    span = 3 if QUICK else 10
    a.send_text("tick 50")
    a.texts(1, 5)
    t0 = time.time()
    time.sleep(span)
    s = state_of(a)
    took = time.time() - t0
    want = took * 1000 / 50
    # (on a slow build calls take longer than the period: ticks are skipped and counted, not queued)
    case(f"ticks/a 50 ms tick for {span} s: about one call per period", s and want - 4 <= s[1] + s[2] <= want + 1 and (SLOW > 1 or s[2] <= 2), f"{s}, {took:.2f} s, {want:.0f} due")
    # a slow call: ticks due meanwhile are skipped, not queued, and the next tick says how many
    before = state_of(a)
    a.send_text("slow 400")
    a.texts(1, 5)
    time.sleep(0.3)
    after = state_of(a)
    case("ticks/ticks due during a slow call are skipped and counted", after[2] - before[2] >= 4, f"{before} -> {after}")
    out = out_now(srv)
    case("ticks/the tick after the slow call carries the count", any(x.startswith("room t1 tick ") and int(x.split()[-1]) >= 4 for x in out), str([x for x in out if "tick" in x][-3:]))
    # cleared: no more ticks
    a.send_text("tick 0")
    a.texts(1, 5)
    c1 = state_of(a)
    time.sleep(0.4)
    c2 = state_of(a)
    lines("ticks/a cleared tick stops", c2[1], c1[1])
    # an empty room still ticks
    a.send_text("tick 30")
    a.texts(1, 5)
    a.send_text("leave")
    wait_out(srv, lambda o: "room t1 left ann" in o)
    n1 = sum(x.startswith("room t1 tick") for x in out_now(srv))
    time.sleep(0.5)
    n2 = sum(x.startswith("room t1 tick") for x in out_now(srv))
    case("ticks/a room with no members still ticks", n2 - n1 >= 8, f"{n1} -> {n2}")
    # messages between ticks: each handled once
    a.send_text("join t1")
    wait_out(srv, lambda o: o.count("room t1 joined ann") >= 2)
    for j in range(50):
        a.send_text(f"m{j}")
    got = a.texts(50, 20)
    lines("ticks/messages between ticks are each handled once", len(got), 50)
    code, out, err, took = stop(srv)
    a.close()


GROUPS["ticks"] = group_ticks

def rooms_gauge(port):
    from events import raw_get
    head, rest, _ = raw_get(port, "/metrics")
    for line in rest.decode(errors="replace").splitlines():
        if line.startswith("http_rooms_open "):
            return int(float(line.split()[1]))
    return None


def group_bounds(d):
    srv = start(subdir(d, "limits"), counter(2))
    a = connect(srv.port, "ann")
    a.send_text("open b1")
    wait_out(srv, lambda o: "room b1 joined ann" in o)
    a.send_text("grow 1000")
    a.texts(1, 5)
    a.send_text("grow 70000")
    a.texts(1, 10)
    lines("bounds/a state over 64 KiB is refused: the room keeps its last good state", state_of(a)[3], 1024)
    lines("bounds/the gauge counts open rooms", rooms_gauge(srv.port), 1)
    b = connect(srv.port, "bo")
    b.send_text("openint i1")
    wait_out(srv, lambda o: "opened i1" in o)
    time.sleep(0.3 * SLOW)
    code, out, err, took = stop(srv)
    fails = records(err, "room_failed")
    case("bounds/the refusal is logged with the size and the limit", any(f["room"] == "b1" and "more than the limit of 65536" in f["error"] for f in fails), str(fails)[:400])
    case("bounds/a room opened with another state type fails its calls (R0007)", any(f["room"] == "i1" and f["error"] == "R0007" for f in fails), str(fails)[:400])
    closed = {r["room"]: r for r in records(err, "room_closed")}
    lines("bounds/room_closed for each room, with its fields", sorted((k, sorted(v)) for k, v in closed.items()), [(k, sorted(["time", "level", "message", "room", "ms", "calls", "failed", "skipped", "end"])) for k in ("b1", "i1")])
    a.close()
    b.close()
    # limits set lower
    srv = start(subdir(d, "lower"), counter(2, limits=(1024, 2)))
    a, b, c = connect(srv.port, "ann"), connect(srv.port, "bo"), connect(srv.port, "cy")
    a.send_text("open x1")
    b.send_text("open x2")
    wait_out(srv, lambda o: "opened x1" in o and "opened x2" in o)
    c.send_text("open x3")
    lines("bounds/the room limit: the next room is refused", c.texts(1, 10), ["full: the server holds its limit of rooms"])
    a.send_text("grow 2000")
    a.texts(1, 10)
    lines("bounds/a lower state limit (1,024 bytes)", state_of(a)[3], 0)
    code, out, err, took = stop(srv)
    for x in (a, b, c):
        x.close()


def group_stop(d):
    n = 20 if QUICK else 50
    srv = start(subdir(d, "closing"), counter(2, teardown=True))
    cs = [connect(srv.port, f"u{j}") for j in range(n)]
    for j, c in enumerate(cs):
        c.send_text(f"open s{j}")
    wait_out(srv, lambda o: sum(x.startswith("opened ") for x in o) >= n)
    code, out, err, took = stop(srv)
    o = out.splitlines()
    closings = [x for x in o if " closing stopping " in x]
    lines(f"stop/{n} rooms: one closing call each, saying the server stops", len(closings), n)
    case("stop/all before the teardowns", max(i for i, x in enumerate(o) if " closing " in x) < min(i for i, x in enumerate(o) if x == "bye"), str(o[-5:]))
    case("stop/members get no end calls of their own", not any(x.startswith("ended ") for x in o), str([x for x in o if x.startswith("ended")][:3]))
    r = stopped(err)
    lines("stop/the stopped record counts them", (code, r.get("rooms"), r.get("rooms_cut_off")), (0, n, 0))
    lines("stop/room_closed with end stopping", sum(x["end"] == "stopping" for x in records(err, "room_closed")), n)
    for c in cs:
        c.close()
    # closing calls not made by the end of the end-call window are cut off
    srv = start(subdir(d, "cut"), counter(2, teardown=True), extra=("--drain", "3"))
    cs = [connect(srv.port, f"u{j}") for j in range(10)]
    for j, c in enumerate(cs):
        c.send_text(f"open c{j}")
    wait_out(srv, lambda o: sum(x.startswith("opened ") for x in o) >= 10)
    for c in cs:
        c.send_text("slowclose")
    for c in cs:
        c.texts(1, 10)
    code, out, err, took = stop(srv)
    r = stopped(err)
    case("stop/closing calls not made by the end-call window are cut off", r.get("rooms_cut_off", 0) > 0 and r.get("rooms", 0) + r.get("rooms_cut_off", 0) == 10 and r.get("level") == "warn", str(r))
    case("stop/and the stop ends within --drain", took < 3 + 1.5 * SLOW, f"{took:.2f} s")
    lines("stop/room_closed says cut_off for them", sum(x["end"] == "cut_off" for x in records(err, "room_closed")), r.get("rooms_cut_off"))
    for c in cs:
        c.close()
    # without a teardown: no closing calls
    srv = start(subdir(d, "none"), counter(2))
    a = connect(srv.port, "ann")
    a.send_text("open q1")
    wait_out(srv, lambda o: "opened q1" in o)
    code, out, err, took = stop(srv)
    lines("stop/without a teardown no closing call", [x for x in out.splitlines() if " closing " in x], [])
    a.close()


GROUPS["bounds"] = group_bounds
GROUPS["stop"] = group_stop

def scripted_session(srv):
    a, b = connect(srv.port, "ann"), connect(srv.port, "bo")
    a.send_text("open p1")
    wait_out(srv, lambda o: "room p1 joined ann" in o)
    b.send_text("join p1")
    wait_out(srv, lambda o: "room p1 joined bo" in o)
    a.send_text("tick 20")
    for j in range(20):
        (a if j % 2 else b).send_text(f"m{j}")
    a.send_text("fail")
    a.send_text("slow 100")
    time.sleep(0.3)
    b.close()
    wait_out(srv, lambda o: "room p1 gone bo" in o)
    a.send_text("close")
    wait_out(srv, lambda o: any(x.startswith("room p1 closing") for x in o))
    a.send_text("after")
    a.texts(30, 2)
    return a


def group_replay(d):
    runs = 3 if QUICK else 50
    same = 0
    for k in range(runs):
        sub = subdir(d, f"r{k}")
        srv = start(sub, counter(2), extra=("--record", "rec.jsonl"))
        a = scripted_session(srv)
        code, out, err, took = stop(srv)
        a.close()
        rcode, rout, rerr = ev.vo(sub, ["replay", "rec.jsonl"])
        run, rep = (code, sorted(out.splitlines())), (rcode, sorted(rout))
        if run == rep and any(" tick " in x for x in rout) and any(" closing " in x for x in rout):
            same += 1
        else:
            print(f"  differs: {run} vs {rep} {rerr[-400:]}")
    lines(f"replay/{runs} recordings of rooms with ticks, failures, ends and a close replay to their run", same, runs)


def group_one(d):
    srv = start(subdir(d, "one"), counter(2), extra=("--workers", "1"))
    a = scripted_session(srv)
    code, out, err, took = stop(srv)
    a.close()
    o = out.splitlines()
    msgs = [int(x.split()[-1]) for x in o if x.startswith("room p1 message")]
    lines("one/one worker: every message once, counted in order", msgs, list(range(1, len(msgs) + 1)))
    case("one/ticks, the end and the close as with several workers", any(" tick " in x for x in o) and "room p1 gone bo" in o and any(x.startswith("room p1 closing closed") for x in o) and "plain ann after" in o, str(o[-5:]))


GROUPS["replay"] = group_replay
GROUPS["one"] = group_one

def max_pause(err):
    """The longest collection (µs) a pause-timing build printed (lines `gcpause N`), or None."""
    ps = [int(x.split()[1]) for x in err.splitlines() if x.startswith("gcpause ")]
    return max(ps) if ps else None


def group_speed(d):
    import resource
    soft, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
    resource.setrlimit(resource.RLIMIT_NOFILE, (min(hard, 65536), hard))
    # SC-002: 200 rooms of 5 members, each member 5 messages a second: message to answer
    srv = start(subdir(d, "sc2"), counter(4))
    rooms, size = 200, 5
    crowd = held_ws.Crowd(srv.port, rooms * size, "/join?user=x")
    crowd.pump(lambda: all(crowd.got[k] for k in range(rooms * size)), 30)  # welcome
    for r in range(rooms):
        crowd.send(r * size, f"open q{r}")
    wait_out(srv, lambda o: sum(x.startswith("opened ") for x in o) >= rooms, 30)
    for r in range(rooms):
        for j in range(1, size):
            crowd.send(r * size + j, f"join q{r}")
    wait_out(srv, lambda o: sum(" joined " in x for x in o) >= rooms * size, 30)
    sent = [[] for _ in range(rooms * size)]
    base = [len(g) for g in crowd.got]
    t0 = time.time()
    while time.time() - t0 < 6:  # each client 5 a second, spread over each 0.2 s in 20 slices, replies read between
        window = time.time()
        for part in range(20):
            for k in range(part, rooms * size, 20):
                sent[k].append(time.time())
                crowd.send(k, "m")
            crowd.pump(lambda: False, max(0.0, window + (part + 1) * 0.01 - time.time()))
    crowd.pump(lambda: all(len(crowd.got[k]) - base[k] >= len(sent[k]) for k in range(rooms * size)), 30)
    lat = []
    for k in range(rooms * size):
        replies = crowd.got[k][base[k]:]
        for s_at, (text, r_at) in zip(sent[k], replies):
            lat.append((r_at - s_at) * 1000)
    lat.sort()
    p50, p99 = lat[len(lat) // 2], lat[int(len(lat) * 0.99)]
    total = sum(len(s) for s in sent)
    case("speed/SC-002: answers under 5 ms median, 50 ms at the 99th percentile", p50 < 5 and p99 < 50 and len(lat) == total, f"{len(lat)} of {total}, p50 {p50:.1f} p99 {p99:.1f}")
    print(f"  SC-002: {len(lat)} answers in {rooms} rooms of {size}: p50 {p50:.1f} ms, p99 {p99:.1f} ms")
    stop(srv)
    crowd.close()
    # SC-003: a 50 ms tick for 10 s, idle and with 20 messages a second
    for busy in (False, True):
        srv = start(subdir(d, f"sc3-{busy}"), counter(2))
        a = connect(srv.port, "ann")
        a.send_text("open t")
        wait_out(srv, lambda o: "room t joined ann" in o)
        a.send_text("tick 50")
        a.texts(1, 5)
        t0 = time.time()
        while time.time() - t0 < 10:
            if busy:
                a.send_text("m")
            time.sleep(0.05)
        s = state_of(a)
        lo = 190 if busy else 195
        case(f"speed/SC-003: 50 ms ticks in 10 s ({'with 20 messages a second' if busy else 'idle'})", s and s[1] >= lo and s[1] + s[2] <= 202, str(s))
        print(f"  SC-003 ({'busy' if busy else 'idle'}): {s[1]} ticks, {s[2]} skipped")
        stop(srv)
        a.close()
    # SC-004: 300 rooms of 4 KiB with a 50 ms tick for a minute on 4 workers
    pause_vo = os.environ.get("VO_PAUSE")  # a build that prints `gcpause N` (µs) per collection
    saved = ev.VO
    if pause_vo:
        ev.VO = pause_vo
    try:
        srv = start(subdir(d, "sc4"), counter(4))
    finally:
        ev.VO = saved
    n4 = 300
    crowd = held_ws.Crowd(srv.port, n4, "/join?user=x")
    crowd.pump(lambda: all(crowd.got[k] for k in range(n4)), 30)
    for k in range(n4):
        crowd.send(k, f"open s{k}")
    wait_out(srv, lambda o: sum(x.startswith("opened ") for x in o) >= n4, 60)
    for k in range(n4):
        crowd.send(k, "grow 4096")
        crowd.send(k, "tick 50")
    span = 60
    t0 = time.time()
    while time.time() - t0 < span:
        crowd.pump(lambda: False, 1)
    for k in range(n4):
        crowd.send(k, "state")
    crowd.pump(lambda: all(any(t.startswith("n ") for t, _ in crowd.got[k]) for k in range(n4)), 60)
    states = []
    for k in range(n4):
        for t, _ in crowd.got[k]:
            if t.startswith("n "):
                w = t.split()
                states.append((int(w[3]), int(w[5])))
    code, out, err, took = stop(srv)
    crowd.close()
    skipped = sum(s[1] for s in states)
    ticks = sum(s[0] for s in states)
    pause = max_pause(err)
    case("speed/SC-004: 300 rooms × 4 KiB × 50 ms ticks for a minute: no tick skipped (no gap over 100 ms)", len(states) == n4 and skipped == 0, f"{len(states)} rooms, {ticks} ticks, {skipped} skipped")
    if pause is not None:
        case("speed/SC-004: the longest collector pause under 10 ms", pause < 10000, f"{pause} µs")
    print(f"  SC-004: {len(states)} rooms, {ticks} ticks, {skipped} skipped; longest pause {pause} µs" if pause is not None else f"  SC-004: {len(states)} rooms, {ticks} ticks, {skipped} skipped (VO_PAUSE unset: pauses not measured)")
    # SC-006: 300 closing calls at a stop
    srv = start(subdir(d, "sc6"), counter(4, teardown=True))
    crowd = held_ws.Crowd(srv.port, 300, "/join?user=x")
    crowd.pump(lambda: all(crowd.got[k] for k in range(300)), 30)
    for k in range(300):
        crowd.send(k, f"open z{k}")
    wait_out(srv, lambda o: sum(x.startswith("opened ") for x in o) >= 300, 60)
    code, out, err, took = stop(srv)
    crowd.close()
    r = stopped(err)
    case("speed/SC-006: 300 closing calls before the teardowns, within 5 s", r.get("rooms") == 300 and took < 5, f"{r.get('rooms')} in {took:.2f} s")
    print(f"  SC-006: {r.get('rooms')} closing calls, the stop in {took:.2f} s")


OUTSIDE["speed"] = group_speed


def demo():
    d = tempfile.mkdtemp()
    srv = start(d, counter(2))
    print(f"port {srv.port} pid {srv.p.pid} dir {d}", flush=True)
    try:
        srv.p.wait()
    except KeyboardInterrupt:
        srv.stop()


def main():
    args = sys.argv[1:]
    if "--demo" in args:
        return demo()
    names = list(GROUPS)
    if "--group" in args:
        names = [a for i, a in enumerate(args) if i and args[i - 1] == "--group"]
    with tempfile.TemporaryDirectory() as d:
        for n in names:
            sub = os.path.join(d, n)
            os.mkdir(sub)
            (GROUPS.get(n) or OUTSIDE[n])(sub)
    print(f"rooms: {len(names)} groups, {ev.cases} cases, {len(ev.failures)} failures")
    return 1 if ev.failures else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(line_buffering=True)
    sys.exit(main())
