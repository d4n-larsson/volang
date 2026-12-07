#!/usr/bin/env python3
"""Spec 072: teardown, cleanup when a server stops (http.with_teardown, http.stopping, Ending.stopping).

  teardown.py                   every group but timing
  teardown.py --quick           what `make test` runs (small numbers, short drains)
  teardown.py --group NAME      one group: workers, limits, held, background, record, replay, one, taken, timing
  teardown.py --demo            starts the workers program on a free port, prints port, pid and directory

Each group runs a vo server on a free port (VoServer of tests/events.py) whose program is kept in this
file, stops it with a signal and reads what the stop did: files the teardowns wrote, stdout, the log.
"""
import json
import os
import signal
import socket
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import events as ev  # noqa: E402  VoServer, raw_get, case, lines, SLOW
import ws_peer  # noqa: E402
from events import VoServer, raw_get, case, lines  # noqa: E402

QUICK = "--quick" in sys.argv
SLOW = ev.SLOW * (10 if os.environ.get("VO_GC_STRESS") else 1)  # qemu, or the collector at every allocation
import held_ws  # noqa: E402  its Client (it scales events.SLOW on import: set it back, once, for both)
ev.SLOW = held_ws.SLOW = SLOW


def start(d, src, extra=()):
    os.makedirs(os.path.join(d, "out"), exist_ok=True)
    srv = VoServer(d, src, extra=extra)
    if srv.p.poll() is not None:
        print(f"  the server ended at start ({srv.p.returncode}): {open(srv.err_path).read()[-1500:]}")
    return srv


def stop(srv, sig=signal.SIGTERM):
    """Stops srv with sig; (exit code, stdout, stderr, seconds the stop took)."""
    t = time.time()
    code, out, err = srv.stop(sig)
    return code, out, err, time.time() - t


def records(err, message):
    """The log records with that message among a server's stderr lines."""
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


def lines_of(path):
    try:
        return open(path).read().splitlines()
    except OSError:
        return []


def get(port, path, timeout=10):
    head, rest, _ = raw_get(port, path)
    return rest.decode(errors="replace")


GROUPS = {}
OUTSIDE = {}

WORKERS = r"""import std.fs;
import std.http;
import std.time;

fn setup() -> result[int] {
    if {V} == 5 {
        return err("no database");
    }
    return ok({V});
}

fn note(line: str) uses file.write("out/") {
    match fs.append_file("out/log.txt", line + "\n") {
        case ok() {
        }
        case err(_) {
        }
    }
}

fn stuck() uses clock {
    while true {
        time.sleep(1000);
    }
}

fn teardown(v: int) -> result[void] uses file.write("out/"), clock {
    if v == 1 {
        return err("cannot flush");
    }
    if v == 2 {
        let zero = v - v;
        note(str(1 / zero));
    }
    if v == 3 {
        stuck();
    }
    note("bye");
    if v == 4 {
        exit(3);
    }
    return ok();
}

fn handle(v: int, r: http.Request) -> http.Response uses file.write("out/"), clock, serve {
    if len(r.path) > 7 and slice(r.path, 0, 7) == "/sleep/" {
        match parse_int(slice(r.path, 7, len(r.path))) {
            case ok(ms) {
                time.sleep(ms);
            }
            case err(_) {
            }
        }
    }
    let answer = r.path + " " + str(http.stopping());
    note("req " + answer);
    return new http.Response { status: 200, headers: new list[http.Header], body: answer };
}

fn main() -> result[void] uses console, clock, file.write("out/"), serve("{P}") {
    try http.serve_workers("{P}", {W}, {SETUP}, handle);
    print("stopped");
    return ok();
}
"""


def printing(src):
    """The program with `note` printing each line too (a replay writes no files: its stdout shows what ran)."""
    src = src.replace('uses file.write("out/")', 'uses file.write("out/"), console')
    src = src.replace('uses console, clock, file.write("out/"), console, serve', 'uses console, clock, file.write("out/"), serve')
    return src.replace('fn note(line: str) uses file.write("out/"), console {\n', 'fn note(line: str) uses file.write("out/"), console {\n    print(line);\n')


def workers_program(w=3, v=0, teardown=True):
    return printing(WORKERS).replace("{W}", str(w)).replace("{V}", str(v)).replace(
        "{SETUP}", "http.with_teardown(setup, teardown)" if teardown else "setup")


def workers_of(srv):
    pids = subprocess.run(["pgrep", "-P", str(srv.p.pid)], capture_output=True, text=True).stdout.split()
    kids = []
    for p in pids:  # (bin/vo may be a wrapper: the workers are the children of the process that listens)
        kids += subprocess.run(["pgrep", "-P", p], capture_output=True, text=True).stdout.split()
    return [int(p) for p in (kids or pids)]


def in_background(f):
    import threading
    box = []
    th = threading.Thread(target=lambda: box.append(f()))
    th.start()
    return th, box


def byes_after_requests(log):
    """The `bye` lines all come after the last `req` line."""
    last_req = max([i for i, l in enumerate(log) if l.startswith("req ")], default=-1)
    first_bye = min([i for i, l in enumerate(log) if l == "bye"], default=len(log))
    return first_bye > last_req


def group_workers(d):
    # one teardown per worker, after the last request (story 1, scenario 1)
    srv = start(subdir(d, "ok"), workers_program(3, 0))
    for _ in range(5):
        get(srv.port, "/x")
    th, box = in_background(lambda: get(srv.port, f"/sleep/{400 * SLOW}"))  # (still running at the signal)
    time.sleep(0.15 * SLOW)
    code, out, err, took = stop(srv)
    th.join(10)
    log = lines_of(os.path.join(srv_dir(srv), "out", "log.txt"))
    case("workers/the stop is clean", code == 0 and "stopped" in out, f"{code} {err[-300:]}")
    lines("workers/each of 3 workers runs its teardown once", log.count("bye"), 3)
    case("workers/after the last request was answered", byes_after_requests(log) and box == [f"/sleep/{400 * SLOW} true"], str(log[-6:]) + str(box))
    r = stopped(err)
    lines("workers/the stopped record counts them", (r.get("level"), r.get("teardowns"), r.get("teardowns_failed"), r.get("teardowns_cut_off")), ("info", 3, 0, 0))
    case("workers/and the cleanup's time", isinstance(r.get("cleanup_ms"), int) and 0 <= r["cleanup_ms"] < 10000, str(r))
    case("workers/no ends or background fields without them", "ends" not in r and "background" not in r, str(r))
    # failures (scenario 2)
    for v, name, want in ((1, "an error value", "cannot flush"), (2, "a runtime error", "R0002"), (4, "exit", "the teardown ended the process")):
        srv = start(subdir(d, f"v{v}"), workers_program(2, v))
        get(srv.port, "/x")
        code, out, err, took = stop(srv)
        fails = records(err, "teardown_failed")
        case(f"workers/a teardown that fails with {name} is logged per worker", sorted(f["worker"] for f in fails) == [1, 2] and all(want in f["error"] for f in fails), str(fails)[:300])
        r = stopped(err)
        lines(f"workers/{name}: the stop still ends normally, warn", (code, r.get("level"), r.get("teardowns_failed")), (0, "warn", 2))
    # a worker that crashed and was replaced (scenario 4)
    srv = start(subdir(d, "crash"), workers_program(2, 0))
    get(srv.port, "/x")
    victim = workers_of(srv)[0]
    os.kill(victim, signal.SIGKILL)
    time.sleep(0.5 * SLOW)
    get(srv.port, "/x")
    code, out, err, took = stop(srv)
    log = lines_of(os.path.join(srv_dir(srv), "out", "log.txt"))
    lines("workers/a crashed worker runs no teardown; its replacement does", log.count("bye"), 2)
    # a setup that fails (scenario 5)
    srv = start(subdir(d, "setup"), workers_program(2, 5))
    try:
        srv.p.wait(30 * SLOW)  # (it ends by itself: its setup failed)
    except subprocess.TimeoutExpired:
        pass
    code, out, err, took = stop(srv)
    log = lines_of(os.path.join(srv_dir(srv), "out", "log.txt"))
    case("workers/a failed setup runs no teardown", code != 0 and log.count("bye") == 0, f"{code} {log}")
    # no teardown (scenario 6)
    srv = start(subdir(d, "none"), workers_program(2, 0, teardown=False))
    get(srv.port, "/x")
    code, out, err, took = stop(srv)
    r = stopped(err)
    lines("workers/without a teardown the record is as before", sorted(r), sorted(["time", "level", "message", "drain_s", "drained", "cut_off"]))


def group_limits(d):
    # a teardown that never returns is cut off at --drain
    srv = start(subdir(d, "stuck"), workers_program(2, 3), extra=("--drain", "3"))
    get(srv.port, "/x")
    code, out, err, took = stop(srv)
    r = stopped(err)
    lines("limits/a stuck teardown is ended at --drain", (code, r.get("teardowns_cut_off"), r.get("level")), (0, 2, "warn"))
    case("limits/the stop takes no longer than --drain", took < 3 + 1.5 * SLOW, f"{took:.2f} s")
    # --drain 3: requests have 2 s; a request still running then is cut off, the other workers clean up
    srv = start(subdir(d, "short"), workers_program(3, 0), extra=("--drain", "3"))
    th, box = in_background(lambda: str(raw_get(srv.port, f"/sleep/{5000 * SLOW}")[0]))
    time.sleep(0.3 * SLOW)
    code, out, err, took = stop(srv)
    th.join(10)
    r = stopped(err)
    log = lines_of(os.path.join(srv_dir(srv), "out", "log.txt"))
    lines("limits/--drain 3: the request running at 2 s is cut off", (r.get("cut_off"), "503" in (box[0] if box else "")), (1, True))
    lines("limits/the other workers run their teardowns", log.count("bye"), 2)
    case("limits/within 3 s", 1.5 < took < 3 + 1.5 * SLOW, f"{took:.2f} s")
    # --drain 0: no time for anything
    srv = start(subdir(d, "zero"), workers_program(2, 0), extra=("--drain", "0"))
    get(srv.port, "/x")
    code, out, err, took = stop(srv)
    r = stopped(err)
    lines("limits/--drain 0: every teardown is cut off", (code, r.get("teardowns_cut_off")), (0, 2))
    # a second signal ends the stop at once
    srv = start(subdir(d, "twice"), workers_program(2, 3))
    get(srv.port, "/x")
    t = time.time()
    srv.p.send_signal(signal.SIGTERM)
    time.sleep(0.5 * SLOW)
    srv.p.send_signal(signal.SIGTERM)
    try:  # (stop() would send a third signal, which kills a process whose stop already gave the mask back)
        srv.p.wait(timeout=10 * SLOW)
    except subprocess.TimeoutExpired:
        pass
    code, out, err, _ = stop(srv)
    case("limits/a second signal ends the stop at once", time.time() - t < 3 * SLOW and code == 0, f"{time.time() - t:.2f} s, {code}")

ROOMS = r"""import std.fs;
import std.http;
import std.sse;
import std.time;
import std.websocket;

fn setup() -> result[int] {
    return ok(0);
}

fn note(line: str) uses file.write("out/") {
    match fs.append_file("out/log.txt", line + "\n") {
        case ok() {
        }
        case err(_) {
        }
    }
}

fn teardown(n: int) -> result[void] uses file.write("out/") {
    note("bye");
    return ok();
}

fn ending_text(e: websocket.Ending) -> str {
    match e {
        case closed(c) {
            return "closed";
        }
        case client_gone {
            return "client_gone";
        }
        case not_reading {
            return "not_reading";
        }
        case too_large {
            return "too_large";
        }
        case closed_by_server {
            return "closed_by_server";
        }
        case stopping {
            return "stopping";
        }
    }
}

fn handle(r: http.Request) -> http.Response uses serve {
    if r.path == "/room" {
        let options = new websocket.HoldOptions { origins: new list[str], protocols: new list[str], max_message: 0, max_held: {MH} };
        return websocket.ws_hold(r, options, ["room"], "", [websocket.Message.text("welcome")]);
    }
    if r.path == "/live" {
        let options = new sse.HeldOptions { headers: new list[http.Header], max_held: 0 };
        return sse.subscribe(r, options, ["news"], [new sse.StreamEvent { name: "hello", data: "", id: "" }]);
    }
    return new http.Response { status: 200, headers: new list[http.Header], body: "ok" };
}

fn on_message(n: int, c: websocket.HeldConversation, m: websocket.Incoming) -> result[void] uses file.write("out/"), clock {
    match m {
        case text(t) {
            if t == "wait" {
                time.sleep({WAIT});
            }
            note("msg " + str(c.id.value) + " " + t);
            return ok();
        }
        case binary(_) {
            return ok();
        }
        case ended(e) {
            if {SLOW} == 1 {
                time.sleep(50);
            }
            note("off " + str(c.id.value) + " " + ending_text(e));
            return ok();
        }
    }
}

fn main() -> result[void] uses console, clock, file.write("out/"), serve("{P}") {
    try websocket.serve_held("{P}", {W}, {SETUP}, fn(n, r) => handle(r), on_message);
    print("stopped");
    return ok();
}
"""


def rooms_program(w=2, slow=0, teardown=True, max_held=0):
    return printing(ROOMS).replace("{MH}", str(max_held)).replace("{WAIT}", str(min(600 * SLOW, 9000))).replace("{W}", str(w)).replace("{SLOW}", str(slow)).replace(
        "{SETUP}", "http.with_teardown(setup, teardown)" if teardown else "setup")


def Client(port, path):
    return held_ws.Client(port, path)


def open_clients(port, n):
    cs = []
    for _ in range(n):
        c = Client(port, "/room")
        c.texts(1)  # welcome
        cs.append(c)
    return cs


def wait_lines(path, pred, timeout):
    end = time.time() + timeout * SLOW
    while time.time() < end:
        if pred(lines_of(path)):
            return True
        time.sleep(0.05)
    return False


def group_held(d):
    n = 50 if QUICK else 200
    srv = start(subdir(d, "ends"), rooms_program(2))
    log_path = os.path.join(srv_dir(srv), "out", "log.txt")
    cs = open_clients(srv.port, n)
    for c in cs:
        c.send_text("hi")
    wait_lines(log_path, lambda l: sum(x.startswith("msg ") for x in l) >= n, 10)
    live = socket.create_connection(("127.0.0.1", srv.port), timeout=10)
    live.sendall(b"GET /live HTTP/1.1\r\nHost: x\r\n\r\n")
    time.sleep(0.2 * SLOW)
    code, out, err, took = stop(srv)
    log = lines_of(log_path)
    ids = {x.split()[1] for x in log if x.startswith("msg ")}
    offs = [x.split()[1] for x in log if x.startswith("off ") and x.endswith(" stopping")]
    lines(f"held/{n} conversations: one stopping end each", (len(ids), sorted(offs) == sorted(ids), len(offs) == len(set(offs))), (n, True, True))
    case("held/every end before the teardowns", log.count("bye") == 2 and max(i for i, x in enumerate(log) if x.startswith("off ")) < min(i for i, x in enumerate(log) if x == "bye"), str(log[-4:]))
    codes = []
    for c in cs[:5]:
        c.read(5)
        codes.append(c.close_code)
        c.close()
    lines("held/the clients got 1001", codes, [1001] * 5)
    r = stopped(err)
    lines("held/the record counts the ends", (code, r.get("ends"), r.get("ends_cut_off"), r.get("teardowns")), (0, n, 0, 2))
    live.settimeout(5)
    got = b""
    try:
        while True:
            b = live.recv(65536)
            if not b:
                break
            got += b
    except OSError:
        pass
    case("held/a held stream beside them ends as before", b"event: hello" in got, got[-200:])
    for c in cs:
        c.close()
    # messages waiting at the stop are dropped; a conversation already ended keeps its one end
    srv = start(subdir(d, "waiting"), rooms_program(2))
    log_path = os.path.join(srv_dir(srv), "out", "log.txt")
    a, b = open_clients(srv.port, 2)
    a.send_text("wait")
    a.send_text("m1")
    a.send_text("m2")
    b.send_text("hi")
    wait_lines(log_path, lambda l: any(x.startswith("msg ") and x.endswith(" hi") for x in l), 5)
    b.close()
    wait_lines(log_path, lambda l: any(x.endswith(" closed") for x in l), 5)
    time.sleep(0.1 * SLOW)
    code, out, err, took = stop(srv)
    log = lines_of(log_path)
    case("held/messages waiting at the stop are not handled", not any(x.endswith(" m1") or x.endswith(" m2") for x in log) and any(x.endswith(" wait") for x in log), str(log))
    b_id = next(x.split()[1] for x in log if x.endswith(" hi"))
    lines("held/a conversation the client closed before the stop gets its one end", [x.split()[2] for x in log if x.startswith(f"off {b_id} ")], ["closed"])
    a.close()
    # end calls that take too long are cut off at the end-call window (at most m: under the stress build
    # some clients, which answer no ping, are dropped as silent while the others connect)
    m = 200
    srv = start(subdir(d, "slow"), rooms_program(2, slow=1), extra=("--drain", "3"))
    cs = open_clients(srv.port, m)
    code, out, err, took = stop(srv)
    r = stopped(err)
    case("held/end calls not made in time are counted as cut off", r.get("ends_cut_off", 0) > 0 and r.get("ends", 0) + r.get("ends_cut_off", 0) <= m and r.get("level") == "warn", str(r))
    case("held/and the stop still ends within --drain", took < 3 + 1.5 * SLOW and code == 0, f"{took:.2f} s, {code}")
    for c in cs:
        c.close()
    # without a teardown: no end calls at the stop
    srv = start(subdir(d, "none"), rooms_program(2, teardown=False))
    log_path = os.path.join(srv_dir(srv), "out", "log.txt")
    cs = open_clients(srv.port, 5)
    code, out, err, took = stop(srv)
    log = lines_of(log_path)
    lines("held/without a teardown there is no end call at the stop", [x for x in log if x.startswith("off ")], [])
    case("held/and the record is as before", "ends" not in stopped(err), str(stopped(err)))
    for c in cs:
        c.close()


GROUPS["held"] = group_held

RELAY = r"""import std.bytes;
import std.fs;
import std.http;
import std.time;

fn setup() -> result[int] {
    return ok({V});
}

fn note(line: str) uses file.write("out/") {
    match fs.append_file("out/log.txt", line + "\n") {
        case ok() {
        }
        case err(_) {
        }
    }
}

fn teardown(v: int) -> result[void] uses file.write("out/") {
    note("bye");
    return ok();
}

fn relay(v: int) -> result[void] uses file.write("out/"), clock, serve {
    note("run");
    if v == 1 {
        while true {
            time.sleep(60000);
        }
    }
    if v == 2 {
        time.sleep(1000);
        return ok();
    }
    var k = 0;
    while not http.stopping() {
        set k = k + 1;
        note("step " + str(k));
        time.sleep(10000);
    }
    if v == 3 {
        return err("lost the batch");
    }
    note("bye background");
    return ok();
}

fn handle(v: int, r: http.BytesRequest) -> http.BytesResponse uses clock, serve {
    if r.path == "/slowstop" {
        time.sleep({SLOWSTOP});
    }
    return new http.BytesResponse { status: 200, headers: new list[http.Header], body: bytes.from_text(str(http.stopping())) };
}

fn main() -> result[void] uses console, clock, file.write("out/"), serve("{P}") {
    try http.serve_workers_background("{P}", 1, {SETUP}, handle, relay);
    print("stopped");
    return ok();
}
"""


def relay_program(v=0, teardown=True):
    return printing(RELAY).replace("{SLOWSTOP}", str(min(500 * SLOW, 9000))).replace("{V}", str(v)).replace(
        "{SETUP}", "http.with_teardown(setup, teardown)" if teardown else "setup")


def group_background(d):
    # it is told: its sleep ends, it sees stopping() and returns; its own teardown runs
    srv = start(subdir(d, "told"), relay_program(0))
    log_path = os.path.join(srv_dir(srv), "out", "log.txt")
    wait_lines(log_path, lambda l: "step 1" in l, 5)
    before = get(srv.port, "/stopping")
    th, box = in_background(lambda: get(srv.port, "/slowstop"))
    time.sleep(0.1 * SLOW)
    code, out, err, took = stop(srv)
    th.join(10)
    log = lines_of(log_path)
    r = stopped(err)
    lines("background/stopping() is false before the stop, true during it", (before, box), ("false", ["true"]))
    lines("background/the sleeping function returns when told", (code, r.get("background"), "bye background" in log, r.get("level")), (0, "returned", True, "info"))
    case("background/at once, not after its 10 s sleep", took < 3 * SLOW, f"{took:.2f} s")
    lines("background/its own teardown runs too (and the worker's)", (log.count("bye"), r.get("teardowns")), (2, 2))
    case("background/no background_ended record for a return at the stop", records(err, "background_ended") == [], err[-300:])
    # it ignores the notice: ended at --drain
    srv = start(subdir(d, "ignores"), relay_program(1), extra=("--drain", "3"))
    log_path = os.path.join(srv_dir(srv), "out", "log.txt")
    wait_lines(log_path, lambda l: "run" in l, 5)
    code, out, err, took = stop(srv)
    log = lines_of(log_path)
    r = stopped(err)
    lines("background/one that ignores the notice is ended at --drain", (code, r.get("background"), r.get("level"), log.count("bye")), (0, "ended", "warn", 1))
    case("background/after its later sleeps wait as asked (no spin), by --drain", 2 < took < 3 + 1.5 * SLOW, f"{took:.2f} s")
    # it returns on its own and is started again: a teardown per run
    srv = start(subdir(d, "restarts"), relay_program(2))
    log_path = os.path.join(srv_dir(srv), "out", "log.txt")
    wait_lines(log_path, lambda l: l.count("run") >= 2, 10)
    before = lines_of(log_path)
    code, out, err, took = stop(srv)
    case("background/a run that ends before the stop runs its teardown before the next run", before[:3] == ["run", "bye", "run"], str(before))
    # it fails at the stop
    srv = start(subdir(d, "fails"), relay_program(3))
    log_path = os.path.join(srv_dir(srv), "out", "log.txt")
    wait_lines(log_path, lambda l: "step 1" in l, 5)
    code, out, err, took = stop(srv)
    r = stopped(err)
    ended = records(err, "background_ended")
    lines("background/one that fails at the stop is logged and counted", (r.get("background"), [e.get("error") for e in ended]), ("failed", ["lost the batch"]))
    # without a teardown it is ended at once, as before
    srv = start(subdir(d, "none"), relay_program(0, teardown=False))
    log_path = os.path.join(srv_dir(srv), "out", "log.txt")
    wait_lines(log_path, lambda l: "step 1" in l, 5)
    code, out, err, took = stop(srv)
    log = lines_of(log_path)
    lines("background/without a teardown it is ended at once", ("bye background" in log, "background" in stopped(err), code), (False, False, 0))


GROUPS["background"] = group_background

TEARDOWN_OK = '''fn teardown(n: int) -> result[void] uses file.write("out/") {
    note("bye");
    return ok();
}'''

TEARDOWN_FAILS = '''fn teardown(n: int) -> result[void] uses file.write("out/") {
    return err("flush failed");
}

fn relay(n: int) -> result[void] uses clock {
    while true {
        time.sleep(60000);
    }
}'''


def record_program():
    """ROOMS with a teardown that fails and a background function that ignores the stop."""
    src = rooms_program(2).replace(printing(TEARDOWN_OK), printing(TEARDOWN_FAILS))
    return src.replace("websocket.serve_held(", "websocket.serve_held_background(").replace("on_message);", "on_message, relay);")


def group_record(d):
    srv = start(subdir(d, "mixed"), record_program(), extra=("--drain", "3"))
    cs = open_clients(srv.port, 10)
    code, out, err, took = stop(srv)
    r = stopped(err)
    fails = records(err, "teardown_failed")
    lines("record/teardown_failed names each worker and the error", sorted((f["worker"], f["error"], f["level"]) for f in fails), [(1, "flush failed", "warn"), (2, "flush failed", "warn")])
    keys = [k for k in r if k not in ("time", "level", "message")]
    lines("record/the stopped record's fields, in order", keys, ["drain_s", "drained", "cut_off", "teardowns", "teardowns_failed", "teardowns_cut_off", "ends", "ends_cut_off", "background", "cleanup_ms"])
    lines("record/and their values", (r.get("level"), r.get("teardowns"), r.get("teardowns_failed"), r.get("teardowns_cut_off"), r.get("ends"), r.get("ends_cut_off"), r.get("background")), ("warn", 0, 2, 1, 10, 0, "ended"))  # (the background process, ended at the limit, never ran its teardown)
    # (no request was running: the request window ended at the signal, and the background function held the stop to --drain)
    case("record/cleanup_ms is the time from the request window's end to the stop's", 2500 <= r.get("cleanup_ms", -1) <= 3000 + 1500 * SLOW, str(r.get("cleanup_ms")))
    for c in cs:
        c.close()


GROUPS["record"] = group_record

def replayed(d, srv, rec):
    """The run's (code, sorted stdout lines) and the replay's."""
    code, out, err, took = stop(srv)
    rcode, rout, rerr = ev.vo(d, ["replay", rec])
    return (code, sorted(out.splitlines())), (rcode, sorted(rout)), rerr


def group_replay(d):
    runs = 3 if QUICK else 50
    same = 0
    for k in range(runs):
        sub = subdir(d, f"w{k}")
        srv = start(sub, workers_program(1, 0), extra=("--record", "rec.jsonl"))
        for j in range(3):
            get(srv.port, f"/x{j}")
        th, box = in_background(lambda: get(srv.port, f"/sleep/{300 * SLOW}"))
        time.sleep(0.1 * SLOW)
        run, rep, rerr = replayed(sub, srv, "rec.jsonl")
        th.join(10)
        if run == rep and any(l == "bye" for l in rep[1]) and any(l.endswith(" true") for l in rep[1]):
            same += 1
        else:
            print(f"  differs: {run} vs {rep} {rerr[-300:]}")
    lines(f"replay/{runs} recordings of a stop with a teardown and stopping() replay to their run", same, runs)
    same = 0
    for k in range(runs):
        sub = subdir(d, f"r{k}")
        srv = start(sub, rooms_program(1), extra=("--record", "rec.jsonl"))
        cs = open_clients(srv.port, 4)
        for c in cs:
            c.send_text("hi")
        wait_lines(os.path.join(sub, "out", "log.txt"), lambda l: sum(x.startswith("msg ") for x in l) >= 4, 5)
        run, rep, rerr = replayed(sub, srv, "rec.jsonl")
        for c in cs:
            c.close()
        if run == rep and sum(l.endswith(" stopping") for l in rep[1]) == 4:
            same += 1
        else:
            print(f"  differs: {run} vs {rep} {rerr[-300:]}")
    lines(f"replay/{runs} recordings with the stop's end calls replay to their run", same, runs)


def group_one(d):
    srv = start(subdir(d, "workers"), workers_program(1, 0), extra=("--workers", "1"))
    get(srv.port, "/x")
    code, out, err, took = stop(srv)
    lines("one/one worker: one teardown", (code, out.splitlines().count("bye"), stopped(err).get("teardowns")), (0, 1, 1))
    srv = start(subdir(d, "rooms"), rooms_program(2), extra=("--workers", "1"))
    log_path = os.path.join(srv_dir(srv), "out", "log.txt")
    cs = open_clients(srv.port, 5)
    code, out, err, took = stop(srv)
    log = lines_of(log_path)
    offs = [i for i, x in enumerate(log) if x.endswith(" stopping")]
    lines("one/one worker: every end call, then the teardown", (len(offs), log[-1:], stopped(err).get("ends")), (5, ["bye"], 5))
    for c in cs:
        c.close()


GROUPS["replay"] = group_replay
GROUPS["one"] = group_one

def as_014(src):
    """The program without what 0.14.0 lacks (stopping(), Ending.stopping), to run on both binaries."""
    import re
    src = src.replace("str(http.stopping())", '"-"')
    src = re.sub(r"fn ending_text\(e: websocket.Ending\) -> str \{.*?\n\}\n", "", src, flags=re.S)
    return src.replace("ending_text(e)", '"end"')


def median(xs):
    xs = sorted(xs)
    return xs[len(xs) // 2]


def group_timing(d):
    # SC-001: 8 workers, 100 stops under load, 8 teardowns each, after the last answered request
    good = 0
    stops = 100
    for k in range(stops):
        sub = subdir(d, f"sc1-{k}")
        srv = start(sub, workers_program(8, 0))
        ths = [in_background(lambda j=j: get(srv.port, f"/sleep/{50 + j * 10}"))[0] for j in range(16)]
        time.sleep(0.05)
        code, out, err, took = stop(srv)
        for th in ths:
            th.join(10)
        log = lines_of(os.path.join(sub, "out", "log.txt"))
        good += code == 0 and log.count("bye") == 8 and byes_after_requests(log)
    lines(f"timing/SC-001: {stops} stops under load, 8 teardowns each after the last answer", good, stops)
    # SC-002: 2,000 conversations, an end call that writes a line each, the stop within 5 s, none cut off
    import resource
    soft, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
    resource.setrlimit(resource.RLIMIT_NOFILE, (min(hard, 65536), hard))
    srv = start(subdir(d, "sc2"), rooms_program(2, max_held=4096))
    cs = []
    for _ in range(2000):
        c = Client(srv.port, "/room")
        cs.append(c)
    for c in cs:
        c.texts(1)
    code, out, err, took = stop(srv)
    r = stopped(err)
    log = lines_of(os.path.join(srv_dir(srv), "out", "log.txt"))
    case("timing/SC-002: 2,000 end calls, the stop within 5 s, none cut off", took < 5 and r.get("ends") == 2000 and r.get("ends_cut_off") == 0 and sum(x.endswith(" stopping") for x in log) == 2000, f"{took:.2f} s, {r}")
    print(f"  SC-002: 2,000 conversations, stop in {took:.2f} s (cleanup {r.get('cleanup_ms')} ms)")
    for c in cs:
        c.close()
    # SC-003: a background function sleeping 10 s returns at once when told
    times = []
    for k in range(5):
        srv = start(subdir(d, f"sc3-{k}"), relay_program(0))
        wait_lines(os.path.join(srv_dir(srv), "out", "log.txt"), lambda l: "step 1" in l, 5)
        code, out, err, took = stop(srv)
        times.append(stopped(err).get("cleanup_ms", 99999))
    case("timing/SC-003: the sleeping background function returns within 100 ms", median(times) < 100, str(times))
    print(f"  SC-003: cleanup with the background function told: {times} ms")
    # SC-004: a teardown that never returns: the stop within --drain + 1 s
    srv = start(subdir(d, "sc4"), workers_program(2, 3), extra=("--drain", "5"))
    get(srv.port, "/x")
    code, out, err, took = stop(srv)
    case("timing/SC-004: a stuck teardown: the stop within --drain + 1 s", took < 6 and stopped(err).get("teardowns_cut_off") == 2, f"{took:.2f} s")
    # SC-005: without a teardown, the stop as before (this binary against 0.14.0's, when given)
    old = os.environ.get("VO_OLD")
    if old:
        for name, src in (("workers", as_014(workers_program(3, 0, teardown=False))), ("rooms", as_014(rooms_program(2, teardown=False)))):
            got = {}
            for label, binary in (("new", ev.VO), ("old", old)):
                ts, recs = [], set()
                for k in range(9):
                    sub = subdir(d, f"sc5-{name}-{label}-{k}")
                    saved = ev.VO
                    ev.VO = binary
                    try:
                        srv = start(sub, src)
                    finally:
                        ev.VO = saved
                    if name == "rooms":
                        cs = open_clients(srv.port, 20)
                    else:
                        get(srv.port, "/x")
                    code, out, err, took = stop(srv)
                    ts.append(took)
                    recs.add(tuple(k for k in stopped(err) if k != "time"))
                    if name == "rooms":
                        for c in cs:
                            c.close()
                got[label] = (median(ts), recs)
            diff = abs(got["new"][0] - got["old"][0]) * 1000
            case(f"timing/SC-005 ({name}): no teardown: the same record and stop time within 50 ms of 0.14.0", got["new"][1] == got["old"][1] and diff < 50, f"{got}")
            print(f"  SC-005 ({name}): stop {got['new'][0] * 1000:.0f} ms against 0.14.0's {got['old'][0] * 1000:.0f} ms")
    else:
        print("  SC-005: skipped (VO_OLD=path of vo 0.14.0 compares with it)")


OUTSIDE["timing"] = group_timing

TAKEN = r"""import std.fs;
import std.http;
import std.websocket;

fn setup() -> result[int] {
    return ok(0);
}

fn note(line: str) uses file.write("out/") {
    match fs.append_file("out/log.txt", line + "\n") {
        case ok() {
        }
        case err(_) {
        }
    }
}

fn teardown(n: int) -> result[void] uses file.write("out/") {
    note("bye");
    return ok();
}

fn talk(s: websocket.Socket[uses serve]) -> result[void] uses serve, file.write("out/") {
    note("talking");
    while true {
        match websocket.receive_message(s, 0) {
            case ok(_) {
            }
            case err(_) {
                note("stopping " + str(http.stopping()));
                return ok();
            }
        }
    }
}

fn handle(n: int, r: http.Request) -> http.Response uses serve, file.write("out/") {
    let options = new websocket.AcceptOptions { origins: new list[str], protocols: new list[str], max_message: 0, max_open: 1 };
    return websocket.ws_accept(r, options, talk);
}

fn main() -> result[void] uses console, file.write("out/"), serve("{P}") {
    try http.serve_workers("{P}", 2, http.with_teardown(setup, teardown), handle);
    print("stopped");
    return ok();
}
"""


def group_taken(d):
    # a handler holding a taken WebSocket is woken by the stop; stopping() says so (net.c read the byte)
    srv = start(subdir(d, "taken"), TAKEN)
    log_path = os.path.join(srv_dir(srv), "out", "log.txt")
    c = Client(srv.port, "/ws")
    wait_lines(log_path, lambda l: "talking" in l, 5)
    code, out, err, took = stop(srv)
    log = lines_of(log_path)
    lines("taken/a handler woken by the stop sees stopping() true, then the teardowns run", (code, log), (0, ["talking", "stopping true", "bye", "bye"]))
    c.close()


GROUPS["taken"] = group_taken


def subdir(d, name):
    p = os.path.join(d, name)
    os.makedirs(p)
    return p


def srv_dir(srv):
    return os.path.dirname(srv.out_path)


GROUPS["workers"] = group_workers
GROUPS["limits"] = group_limits


def demo():
    d = tempfile.mkdtemp()
    srv = start(d, WORKERS.replace("{W}", "3").replace("{V}", "0"))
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
    print(f"teardown: {len(names)} groups, {ev.cases} cases, {len(ev.failures)} failures")
    return 1 if ev.failures else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(line_buffering=True)
    sys.exit(main())
