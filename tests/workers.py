#!/usr/bin/env python3
"""Spec 047: workers under volume, ended in every way, under time limits, timed, and replayed.

  workers.py                 every group (part of `make test`)
  workers.py --group NAME    one group: exchange, leaks, deadline, speed, replay, input

exchange  64 workers exchange 10,000 messages each way with the program, none lost, repeated or out
          of order (SC-001); three workers with fixed delays arrive in that order; a worker forwards
          lines from a connection before it closes; the bounds: 100,000 messages told without
          receiving, `full`, `too_large`
leaks     a program with workers computing, sleeping and waiting on the network, ended by return,
          `exit`, a runtime error, --timeout, SIGTERM and SIGKILL, 200 times each: no process of any
          run is left one second later (SC-002)
deadline  100 calls that never return, given 100 ms: each a timeout within 300 ms; a stopped worker
          is gone within 200 ms whatever it does (SC-003, FR-007)
speed     a round trip of a small message, a start from a program holding 100 MiB, four workers
          against one process (SC-004); reported everywhere, checked on x86-64 outside CI
replay    100 recordings of a program whose workers race replay to their own output and status; a
          program that names its workers prints the same 1,000 times (SC-005)
input     spec 081, receive_line_or_first: lines written to the program's input at set times and a
          worker's ticks are handled in arrival order, each within 20 ms; a partial line waits for its
          end; 2 s of waiting costs under 10 ms of CPU; 100,000 lines at most twice read_line's time;
          100 racing runs replay to their own output; a server's background function waits on input

Every run has --timeout and a subprocess timeout: a hang is a failure, not a stuck suite.
"""
import os
import random
import resource
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from migrate_058 import module_form  # noqa: E402  spec 058: programs assembled from fragments

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
EMULATED = any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64"))
SLOW = 20 if EMULATED else 1
MARK = "VO_WORKERS_TEST"

failures = []
cases = 0


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(name)
        print(f"FAIL {name}: {detail}")


PRELUDE = """
import std.workers;
import std.time;

fn why(e: workers.WorkerError) -> str {
    match e {
        case timed_out {
            return "timeout";
        }
        case ended {
            return "ended";
        }
        case failed(text) {
            return "failed: " + text;
        }
        case full {
            return "full";
        }
        case too_large {
            return "too_large";
        }
        case too_many {
            return "too_many";
        }
    }
}

fn sent(r: result[void, workers.WorkerError]) -> str {
    match r {
        case ok() {
            return "sent";
        }
        case err(e) {
            return why(e);
        }
    }
}

fn num(text: str) -> int {
    match parse_int(text) {
        case ok(n) {
            return n;
        }
        case err(_) {
            return 0;
        }
    }
}

fn text_of(r: result[str]) -> str {
    match r {
        case ok(text) {
            return text;
        }
        case err(_) {
            return "?";
        }
    }
}

fn int_of(r: result[int, workers.WorkerError]) -> int {
    match r {
        case ok(n) {
            return n;
        }
        case err(_) {
            return -1;
        }
    }
}

fn give[In, Out](link: workers.Link[In, Out], message: Out) {
    match workers.emit(link, message) {
        case ok() {
        }
        case err(_) {
        }
    }
}

fn started[In, Out](r: result[workers.Worker[In, Out], workers.WorkerError]) -> workers.Worker[In, Out] {
    match r {
        case ok(w) {
            return w;
        }
        case err(e) {
            todo("no worker: " + why(e));
        }
    }
}
"""


def run(d, source, args=(), flags=(), timeout=60, env=None, stdin=None):
    """Runs a program in directory d; (stdout, stderr, status)."""
    with open(os.path.join(d, "main.vo"), "w") as f:
        f.write(module_form(PRELUDE + source))
    cmd = [VO, "run", "--timeout", str(timeout * SLOW), *flags, "main.vo", *(["--", *args] if args else [])]
    r = subprocess.run(cmd, cwd=d, capture_output=True, text=True, timeout=(timeout + 30) * SLOW,
                       env={**os.environ, **(env or {})}, input=stdin)
    return r.stdout, r.stderr, r.returncode


def marked(mark):
    """The pids of processes whose environment holds MARK=mark."""
    want = f"{MARK}={mark}".encode()
    found = []
    for pid in os.listdir("/proc"):
        if not pid.isdigit():
            continue
        try:
            with open(f"/proc/{pid}/environ", "rb") as f:
                if want in f.read().split(b"\0"):
                    found.append(int(pid))
        except OSError:
            pass
    return found


# ---- exchange ----

EXCHANGE = """
fn echo(link: Link[int, int]) {
    while true {
        match next_message(link, Wait.forever) {
            case ok(n) {
                give(link, n + 1);
            }
            case err(_) {
                return;
            }
        }
    }
}

fn main() uses console {
    let count = num(args()[0]);
    let each = num(args()[1]);
    let ws = new list[Worker[int, int]];
    for i in 0..count {
        push(ws, started(start_worker(echo)));
    }
    var good = 0;
    var bad = 0;
    # in rounds: every worker is told a block, then every worker's answers are received
    var at = 0;
    while at < each {
        for i, w in ws {
            for k in at..at + 100 {
                if tell(w, i * 1000000 + k) != ok() {
                    set bad = bad + 1;
                }
            }
        }
        for i, w in ws {
            for k in at..at + 100 {
                if receive(w, Wait.forever) == ok(i * 1000000 + k + 1) {
                    set good = good + 1;
                } else {
                    set bad = bad + 1;
                }
            }
        }
        set at = at + 100;
    }
    for w in ws {
        if receive(w, Wait.at_most(0)) != err(WorkerError.timed_out) {
            set bad = bad + 1;
        }
    }
    print(str(good) + " " + str(bad));
}
"""

DELAYS = """
fn after(ms: int) -> fn(Link[int, int]) uses clock {
    return fn(link) {
        sleep(ms);
        give(link, ms);
    };
}

fn main() uses console, clock {
    let ws = [started(start_worker(after(250 * SCALE))), started(start_worker(after(50 * SCALE))), started(start_worker(after(150 * SCALE)))];
    for i in 0..6 {
        match receive_first(ws, Wait.forever) {
            case ok(a) {
                match a.message {
                    case ok(ms) {
                        print(str(a.index) + " " + str(ms / SCALE));
                    }
                    case err(e) {
                        print(str(a.index) + " " + why(e));
                    }
                }
            }
            case err(e) {
                print(why(e) + " " + str(i));
            }
        }
    }
    print(sent(tell(ws[0], 1)));
    match receive_first(ws, Wait.forever) {
        case ok(_) {
            print("something");
        }
        case err(e) {
            print(why(e));
        }
    }
}
"""

LINES = """
import std.tcp;
import std.bytes;

fn forward(port: int) -> fn(Link[int, str]) uses net {
    return fn(link) {
        match tcp.connect("127.0.0.1", port, 5000) {
            case ok(c) {
                while true {
                    match tcp.read_until(c, bytes.from_text("\\n"), 60000) {
                        case ok(line) {
                            give(link, trim(text_of(bytes.to_text(line))));
                        }
                        case err(_) {
                            return;
                        }
                    }
                }
            }
            case err(_) {
                give(link, "no connection");
            }
        }
    };
}

fn main() uses console, net {
    let w = started(start_worker(forward(num(args()[0]))));
    for i in 0..3 {
        match receive(w, Wait.at_most(20000)) {
            case ok(line) {
                print(line);
            }
            case err(e) {
                print(why(e));
            }
        }
    }
}
"""

FLOOD = """
fn echo(link: Link[int, int]) {
    while true {
        match next_message(link, Wait.forever) {
            case ok(n) {
                give(link, n);
            }
            case err(_) {
                return;
            }
        }
    }
}

fn main() uses console {
    let n = num(args()[0]);
    let w = started(start_worker(echo));
    var bad = 0;
    for i in 0..n {
        if tell(w, i) != ok() {
            set bad = bad + 1;
        }
    }
    for i in 0..n {
        if receive(w, Wait.forever) != ok(i) {
            set bad = bad + 1;
        }
    }
    print(str(bad));
}
"""

FULL = """
fn pours(link: Link[str, str]) {
    var piece = "0123456789abcdef";
    while len(piece) < 1000000 {
        set piece = piece + piece;
    }
    while true {
        give(link, piece);
    }
}

fn main() uses console {
    var piece = "0123456789abcdef";
    while len(piece) < 100000 {
        set piece = piece + piece;
    }
    let w = started(start_worker(pours));
    var told = 0;
    var answer = "sent";
    while answer == "sent" and told < 100000 {
        set answer = sent(tell(w, piece));
        set told = told + 1;
    }
    print(answer);
    print(sent(tell(w, piece)));
}
"""

LARGE = """
fn big(n: int) -> str {
    var piece = "0123456789abcdef";
    while len(piece) < n {
        set piece = piece + piece;
    }
    return piece;
}

fn answers(link: Link[str, str]) {
    match next_message(link, Wait.forever) {
        case ok(text) {
            match emit(link, big(17000000)) {
                case ok() {
                    give(link, "sent");
                }
                case err(e) {
                    give(link, why(e) + " in the worker, after " + str(len(text)));
                }
            }
        }
        case err(_) {
        }
    }
}

fn main() uses console {
    let w = started(start_worker(answers));
    print(sent(tell(w, big(17000000))));
    print(sent(tell(w, big(8000000))));
    match receive(w, Wait.forever) {
        case ok(text) {
            print(text);
        }
        case err(e) {
            print(why(e));
        }
    }
}
"""


def line_server():
    """Accepts one connection, sends three lines 100 ms apart, then holds it open; (port, closed)."""
    srv = socket.socket()
    srv.bind(("127.0.0.1", 0))
    srv.listen(1)
    state = {"held": None}

    def serve():
        conn, _ = srv.accept()
        for i in range(3):
            conn.sendall(f"event {i}\n".encode())
            time.sleep(0.1)
        state["held"] = conn  # never closed by the server: the program must not wait for that

    threading.Thread(target=serve, daemon=True).start()
    return srv.getsockname()[1], state


def group_exchange():
    with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "build")) as d:
        count, each = (64, 10000) if not EMULATED else (64, 200)
        out, err, code = run(d, EXCHANGE, [str(count), str(each)], timeout=300)
        case("exchange/volume", (out.strip(), code) == (f"{count * each} 0", 0), f"{out!r} {err[:300]!r} {code}")

        scale = 4 if EMULATED else 1
        out, err, code = run(d, DELAYS.replace("SCALE", str(scale)))
        want = "1 50\n1 ended\n2 150\n2 ended\n0 250\n0 ended\nended\nended\n"
        case("exchange/first-by-delay", (out, code) == (want, 0), f"{out!r} {err[:300]!r}")

        port, state = line_server()
        t = time.time()
        out, err, code = run(d, LINES, [str(port)])
        took = time.time() - t
        case("exchange/lines-before-close", (out, code) == ("event 0\nevent 1\nevent 2\n", 0), f"{out!r} {err[:300]!r}")
        case("exchange/lines-not-waiting-for-close", took < 15 * SLOW, f"{took:.1f} s")

        n = 100000 if not EMULATED else 5000
        out, err, code = run(d, FLOOD, [str(n)], timeout=300)
        case("exchange/told-without-receiving", (out.strip(), code) == ("0", 0), f"{out!r} {err[:300]!r} {code}")

        out, err, code = run(d, FULL, timeout=300)
        case("exchange/full", (out, code) == ("full\nended\n", 0), f"{out!r} {err[:300]!r} {code}")

        out, err, code = run(d, LARGE, timeout=300)
        case("exchange/too-large", (out, code) == ("too_large\nsent\ntoo_large in the worker, after 8388608\n", 0),
             f"{out!r} {err[:300]!r} {code}")


# ---- leaks ----

LEAKS = """
import std.tcp;

fn computes(link: Link[int, int]) {
    var n = 0;
    while true {
        set n = n + 1;
    }
}

fn sleeps(link: Link[int, int]) uses clock {
    sleep(600000);
}

fn hangs(port: int) -> fn(Link[int, int]) uses net {
    return fn(link) {
        match tcp.connect("127.0.0.1", port, 5000) {
            case ok(c) {
                match tcp.read(c, 100, 600000) {
                    case ok(_) {
                    }
                    case err(_) {
                    }
                }
            }
            case err(_) {
            }
        }
    };
}

fn inner(n: int) -> int uses clock {
    sleep(600000);
    return n;
}

fn maps(link: Link[int, int]) uses clock {
    let r = concurrent_map([1, 2], 2, inner);
    give(link, r[0]);
}

fn main() uses console, clock, net {
    let how = args()[0];
    let a = started(start_worker(computes));
    let b = started(start_worker(sleeps));
    let c = started(start_worker(hangs(num(args()[1]))));
    let d = started(start_worker(maps));
    sleep(30);
    print("ready");
    if how == "return" {
        return;
    }
    if how == "exit" {
        exit(3);
    }
    if how == "error" {
        let zero = len(chars(""));
        print(str(1 / zero));
    }
    sleep(600000);
}
"""


def group_leaks():
    runs = 200 if not EMULATED else 20
    batch = 20 if not EMULATED else 4
    hold = socket.socket()  # accepts (in the backlog) and never answers
    hold.bind(("127.0.0.1", 0))
    hold.listen(4096)
    port = hold.getsockname()[1]
    ways = {"return": 0, "exit": 3, "error": 70, "timeout": 124, "SIGTERM": -signal.SIGTERM, "SIGKILL": -signal.SIGKILL}
    with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "build")) as d:
        with open(os.path.join(d, "main.vo"), "w") as f:
            f.write(module_form(PRELUDE + LEAKS))
        for way, status in ways.items():
            mark = f"{os.getpid()}-{way}"
            how = way if way in ("return", "exit", "error") else "wait"
            limit = "1" if way == "timeout" else str(120 * SLOW)
            wrong = []
            for start in range(0, runs, batch):
                procs = [subprocess.Popen([VO, "run", "--timeout", limit, "main.vo", "--", how, str(port)], cwd=d,
                                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
                                          env={**os.environ, MARK: mark})
                         for _ in range(min(batch, runs - start))]
                for p in procs:
                    first = p.stdout.readline()
                    if first != "ready\n":
                        wrong.append(f"no ready: {first!r}")
                    if way.startswith("SIG"):
                        p.send_signal(getattr(signal, way))
                for p in procs:
                    try:
                        code = p.wait(timeout=60 * SLOW)
                    except subprocess.TimeoutExpired:
                        p.kill()
                        code = "hung"
                    p.stdout.close()
                    # under qemu a signal ends the emulator, whose status is 128 + the signal
                    if code != status and not (EMULATED and status < 0 and code in (status, 128 - status)):
                        wrong.append(f"status {code}")
            case(f"leaks/{way}/status", not wrong, f"{len(wrong)} of {runs}: {wrong[:3]}")
            time.sleep(1)
            left = marked(mark)
            case(f"leaks/{way}/none-left", not left, f"{len(left)} processes left after {runs} runs")
            for pid in left:
                try:
                    os.kill(pid, signal.SIGKILL)
                except OSError:
                    pass
    hold.close()


# ---- deadline ----

DEADLINE = """
import std.tcp;

fn spin() -> int {
    var n = 0;
    while true {
        set n = n + 1;
    }
    return n;
}

fn computes(link: Link[int, int]) {
    var n = 0;
    while true {
        set n = n + 1;
    }
}

fn sleeps(link: Link[int, int]) uses clock {
    sleep(600000);
}

fn hangs(port: int) -> fn(Link[int, int]) uses net {
    return fn(link) {
        match tcp.connect("127.0.0.1", port, 5000) {
            case ok(c) {
                match tcp.read(c, 100, 600000) {
                    case ok(_) {
                    }
                    case err(_) {
                    }
                }
            }
            case err(_) {
            }
        }
    };
}

fn stop_time(w: Worker[int, int]) -> int uses clock {
    sleep(50);
    let t = now_ms();
    stop_worker(w);
    return now_ms() - t;
}

fn main() uses console, clock, net {
    var timeouts = 0;
    var slowest = 0;
    for i in 0..100 {
        let t = now_ms();
        if with_deadline(100, spin) == err(WorkerError.timed_out) {
            set timeouts = timeouts + 1;
        }
        set slowest = max(slowest, now_ms() - t);
    }
    print(str(timeouts) + " " + str(slowest));
    print(str(stop_time(started(start_worker(computes)))) + " " + str(stop_time(started(start_worker(sleeps)))) + " "
        + str(stop_time(started(start_worker(hangs(num(args()[0])))))));
    sleep(1200);
    print(str(len(args())));
}
"""


def group_deadline():
    hold = socket.socket()
    hold.bind(("127.0.0.1", 0))
    hold.listen(16)
    mark = f"{os.getpid()}-deadline"
    with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "build")) as d:
        with open(os.path.join(d, "main.vo"), "w") as f:
            f.write(module_form(PRELUDE + DEADLINE))
        p = subprocess.Popen([VO, "run", "--timeout", str(300 * SLOW), "main.vo", "--", str(hold.getsockname()[1])], cwd=d,
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env={**os.environ, MARK: mark})
        first = p.stdout.readline().split()
        second = p.stdout.readline().split()
        # the program now sleeps: only its own process (and bin/vo's shell, if any) may carry the mark
        time.sleep(0.5)
        own = marked(mark)
        out, err = p.communicate(timeout=120 * SLOW)
        case("deadline/100-timeouts", first[:1] == ["100"], f"{first} {err[:300]!r}")
        if len(first) == 2:
            print(f"deadline: the slowest of 100 calls with 100 ms took {first[1]} ms")
            if not EMULATED:
                case("deadline/within-300ms", int(first[1]) <= 300, f"{first[1]} ms")
        if len(second) == 3:
            print(f"stop: computing {second[0]} ms, sleeping {second[1]} ms, on the network {second[2]} ms")
            if not EMULATED:
                case("deadline/stop-within-200ms", max(map(int, second)) <= 200, str(second))
        else:
            case("deadline/stop", False, f"{second} {err[:300]!r}")
        case("deadline/processes-gone", len(own) <= 2, f"{len(own)} processes while the program sleeps")
    hold.close()


# ---- speed ----

SPEED = """
record Pair {
    a: int;
    b: int;
}

fn swaps(link: Link[Pair, Pair]) {
    while true {
        match next_message(link, Wait.forever) {
            case ok(p) {
                give(link, new Pair { a: p.b, b: p.a });
            }
            case err(_) {
                return;
            }
        }
    }
}

fn idle(link: Link[int, int]) {
}

record Range {
    lo: int;
    hi: int;
}

fn work(r: Range) -> int {
    var total = 0;
    for i in r.lo..r.hi {
        set total = (total + i * i) % 1000003;
    }
    return total;
}

fn sums(link: Link[Range, int]) {
    while true {
        match next_message(link, Wait.forever) {
            case ok(r) {
                give(link, work(r));
            }
            case err(_) {
                return;
            }
        }
    }
}

fn main() uses console, clock {
    let trips = num(args()[0]);
    let n = num(args()[1]);
    let w = started(start_worker(swaps));
    let t0 = now_ms();
    var good = 0;
    for i in 0..trips {
        match tell(w, new Pair { a: i, b: 1 }) {
            case ok() {
            }
            case err(_) {
            }
        }
        if receive(w, Wait.forever) == ok(new Pair { a: 1, b: i }) {
            set good = good + 1;
        }
    }
    print("trip " + str((now_ms() - t0) * 1000000 / trips) + " " + str(good));
    stop_worker(w);

    let held = new list[str];
    var piece = "0123456789abcdef";
    while len(piece) < 1000000 {
        set piece = piece + piece;
    }
    for i in 0..100 {
        push(held, piece + str(i));
    }
    var slowest = 0;
    for i in 0..10 {
        let t = now_ms();
        let s = started(start_worker(idle));
        set slowest = max(slowest, now_ms() - t);
        stop_worker(s);
    }
    print("start " + str(slowest) + " " + str(len(held)));

    let t1 = now_ms();
    var alone = 0;
    for k in 0..8 {
        set alone = (alone + work(new Range { lo: k * n, hi: (k + 1) * n })) % 1000003;
    }
    let one = now_ms() - t1;
    let pool = new list[Worker[Range, int]];
    for k in 0..4 {
        push(pool, started(start_worker(sums)));
    }
    let t2 = now_ms();
    var together = 0;
    for round in 0..2 {
        for k, p in pool {
            match tell(p, new Range { lo: (round * 4 + k) * n, hi: (round * 4 + k + 1) * n }) {
                case ok() {
                }
                case err(_) {
                }
            }
        }
        for p in pool {
            set together = (together + int_of(receive(p, Wait.forever))) % 1000003;
        }
    }
    let four = now_ms() - t2;
    print("pool " + str(one) + " " + str(four) + " " + str(alone == together));
}
"""


def equal_cpus():
    """The largest set of this process's CPUs with the same top speed. A loop of native code takes twice as
    long on a hybrid processor's slow cores, and four workers are as slow as the slowest (spec 144)."""
    kinds = {}
    for c in os.sched_getaffinity(0):
        try:
            with open(f"/sys/devices/system/cpu/cpu{c}/cpufreq/cpuinfo_max_freq", encoding="ascii") as f:
                kind = f.read()
        except OSError:
            kind = ""
        kinds.setdefault(kind, set()).add(c)
    return max(kinds.values(), key=len)


def group_speed():
    trips = 20000 if not EMULATED else 500
    n = 15000000 if not EMULATED else 50000
    with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "build")) as d:
        every, equal = os.sched_getaffinity(0), equal_cpus()
        os.sched_setaffinity(0, equal)  # (which the program inherits)
        try:
            out, err, code = run(d, SPEED, [str(trips), str(n)], timeout=600)
        finally:
            os.sched_setaffinity(0, every)
        lines = dict((l.split()[0], l.split()[1:]) for l in out.splitlines() if l.strip())
        case("speed/ran", code == 0 and set(lines) == {"trip", "start", "pool"}, f"{out!r} {err[:300]!r} {code}")
        if set(lines) != {"trip", "start", "pool"}:
            return
        ns, good = int(lines["trip"][0]), int(lines["trip"][1])
        start = int(lines["start"][0])
        one, four, same = int(lines["pool"][0]), int(lines["pool"][1]), lines["pool"][2]
        cores = len(equal)
        print(f"speed: a round trip {ns / 1000:.1f} microseconds; a start holding 100 MiB {start} ms; "
              f"one process {one} ms, four workers {four} ms ({one / max(four, 1):.2f} times, {cores} equal cores)")
        case("speed/all-trips", good == trips, f"{good} of {trips}")
        case("speed/pool-same-result", same == "true", same)
        if EMULATED or os.environ.get("CI") or os.uname().machine != "x86_64":
            return
        case("speed/round-trip-under-50us", ns < 50000, f"{ns} ns")
        case("speed/start-under-10ms", start < 10, f"{start} ms")
        if cores >= 4:
            case("speed/four-workers-2.5x", one >= 2.5 * four, f"{one} ms alone, {four} ms with four")


# ---- replay ----

RACE = """
fn runner(id: int) -> fn(Link[int, int]) uses console, clock, random {
    return fn(link) {
        for i in 0..5 {
            sleep(random_int(0, 3));
            print("runner " + str(id) + " at " + str(i));
            give(link, id * 10 + i);
        }
        if id == 2 {
            let zero = len(chars(""));
            give(link, 1 / zero);
        }
    };
}

fn slow(link: Link[int, int]) uses console, clock {
    print("slow: started");
    sleep(600000);
}

fn main() uses console, clock, random {
    let ws = [started(start_worker(runner(1))), started(start_worker(runner(2))), started(start_worker(runner(3)))];
    let late = started(start_worker(slow));
    let unasked = started(start_worker(runner(2)));
    var done = false;
    while not done {
        match receive_first(ws, Wait.at_most(2)) {
            case ok(a) {
                match a.message {
                    case ok(n) {
                        print("got " + str(n) + " from " + str(a.index));
                    }
                    case err(e) {
                        print(str(a.index) + ": " + slice(why(e), 0, 6));
                    }
                }
            }
            case err(e) {
                print(why(e));
                set done = why(e) == "ended";
            }
        }
    }
    match receive(late, Wait.at_most(5)) {
        case ok(_) {
            print("late spoke");
        }
        case err(e) {
            print("late: " + why(e));
        }
    }
    stop_worker(late);
    sleep(random_int(0, 20));
}
"""

NAMED = """
fn talker(id: int) -> fn(Link[int, int]) uses console, clock, random {
    return fn(link) {
        for i in 0..4 {
            sleep(random_int(0, 2));
            print("talker " + str(id) + " says " + str(i));
            give(link, id * 10 + i);
        }
        print("talker " + str(id) + " is done");
    };
}

fn main() uses console, clock, random {
    let ws = [started(start_worker(talker(1))), started(start_worker(talker(2))), started(start_worker(talker(3)))];
    for round in 0..5 {
        for i, w in ws {
            match receive(w, Wait.forever) {
                case ok(n) {
                    print(str(i) + " " + str(n) + " " + sent(tell(w, n)));
                }
                case err(e) {
                    print(str(i) + " " + why(e) + " " + sent(tell(w, 0)));
                }
            }
        }
    }
}
"""


def group_replay():
    recordings = 100 if not EMULATED else 10
    same_runs = 1000 if not EMULATED else 20
    with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "build")) as d:
        with open(os.path.join(d, "main.vo"), "w") as f:
            f.write(module_form(PRELUDE + RACE))
        differ, outputs = [], set()
        for i in range(recordings):
            r = subprocess.run([VO, "run", "--timeout", str(60 * SLOW), "--record", "r.jsonl", "main.vo"], cwd=d,
                               capture_output=True, text=True, timeout=120 * SLOW)
            p = subprocess.run([VO, "replay", "r.jsonl"], cwd=d, capture_output=True, text=True, timeout=120 * SLOW)
            outputs.add(r.stdout)
            if (r.stdout, r.stderr, r.returncode) != (p.stdout, p.stderr, p.returncode) or r.returncode != 70:
                differ.append((i, r.returncode, p.returncode, r.stdout[-200:], p.stdout[-200:], p.stderr[-300:]))
        case("replay/own-output", not differ, f"{len(differ)} of {recordings}: {differ[:1]}")
        print(f"replay: {recordings} recordings of the racing program, {len(outputs)} different outputs")
        if not EMULATED:
            case("replay/the-race-is-real", len(outputs) > 1, "every run printed the same: the program does not race")

        with open(os.path.join(d, "main.vo"), "w") as f:
            f.write(module_form(PRELUDE + NAMED))
        seen = set()
        batch = 20 if not EMULATED else 4
        for start in range(0, same_runs, batch):
            procs = [subprocess.Popen([VO, "run", "--timeout", str(60 * SLOW), "main.vo"], cwd=d, stdout=subprocess.PIPE,
                                      stderr=subprocess.PIPE, text=True) for _ in range(min(batch, same_runs - start))]
            for p in procs:
                out, err = p.communicate(timeout=120 * SLOW)
                seen.add((out, err, p.returncode))
        one = next(iter(seen))
        case("replay/named-receives-same-output", len(seen) == 1 and one[2] == 0 and one[0].count("\n") == 30,
             f"{len(seen)} different results in {same_runs} runs; {one[0][-200:]!r} {one[1][-200:]!r} {one[2]}")


# ---- the program's stop (spec 120) ----

STOP = """
import std.http;

fn careful(link: Link[int, int]) uses clock, serve {
    var n = 0;
    while not http.stopping() {
        sleep(50);
    }
    for _ in 0..5 {
        sleep(50);
        set n = n + 1;
    }
    give(link, n);
}

fn main() uses console, clock, serve {
    let w = started(start_worker(careful));
    while not http.stopping() {
        sleep(50);
    }
    match receive(w, Wait.at_most(20000)) {
        case ok(n) {
            print("tidied up in " + str(n));
        }
        case err(e) {
            print(why(e));
        }
    }
}
"""


def group_stop():
    """A worker that asked stopping() ends its work, also when every process gets the signal (systemd, Ctrl-C) and the
    program's own signal to its workers comes on top (spec 154)."""
    with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "build")) as d:
        with open(os.path.join(d, "main.vo"), "w") as f:
            f.write(module_form(PRELUDE + STOP))
        for name, send in (("the-program", os.kill), ("every-process", os.killpg)):
            for sig in (signal.SIGTERM, signal.SIGINT):
                p = subprocess.Popen([VO, "run", "--timeout", "0", "main.vo"], cwd=d, stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT, text=True, start_new_session=True)
                time.sleep(0.5 * SLOW)
                send(p.pid, sig)
                out = p.communicate(timeout=60)[0]
                case(f"stop/{sig.name}-to-{name}", out == "tidied up in 5\n", out[-300:])


INPUT_STOP = """
import std.bytes;
import std.time;

fn main() uses console, input, clock {
    print("asked " + str(time.stop_requested()));
    if args()[0] == "all" {
        print("all " + str(len(bytes.read_stdin())));
        return;
    }
    while true {
        match read_line() {
            case ok(line) {
                print("line " + line);
            }
            case err(e) {
                print(e + " " + str(time.stop_requested()));
                return;
            }
        }
    }
}
"""


def input_stop():
    """Spec 162: the stop a program asked for (std.time's stop_requested()) ends read_line, and half a line is none; a
    program reading all of its input is ended by the signal, as part of it would pass for all."""
    with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "build")) as d:
        with open(os.path.join(d, "main.vo"), "w") as f:
            f.write(INPUT_STOP)
        for mode, stop, want, status in (("lines", True, "asked false\nline one\neof true\n", 0),
                                         ("lines", False, "asked false\nline one\nline half\neof false\n", 0),
                                         ("all", True, "asked false\n", -signal.SIGINT),
                                         ("all", False, "asked false\nall 8\n", 0)):
            p = subprocess.Popen([VO, "run", "--timeout", "0", "main.vo", "--", mode], cwd=d, stdin=subprocess.PIPE,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            p.stdin.write("one\nhalf")
            p.stdin.flush()
            if stop:
                time.sleep(0.5 * SLOW)
                p.send_signal(signal.SIGINT)
                p.wait(timeout=60) # (before its input is closed)
            out = p.communicate(timeout=60)[0]
            case(f"stop/input-{mode}-{'signal' if stop else 'end'}", (out, p.returncode) == (want, status), f"{p.returncode} {out[-300:]}")


# ---- input (spec 081) ----

INPUT_SHOW = """
fn show[Out](r: result[LineOrArrival[Out], WorkerError], text_of_message: fn(Out) -> str) -> str {
    match r {
        case ok(event) {
            match event {
                case line(l) {
                    match l {
                        case ok(text) {
                            return "you: " + text;
                        }
                        case err(e) {
                            return "input: " + e;
                        }
                    }
                }
                case arrival(a) {
                    match a.message {
                        case ok(m) {
                            return text_of_message(m);
                        }
                        case err(e) {
                            return "worker: " + why(e);
                        }
                    }
                }
            }
        }
        case err(e) {
            return "all: " + why(e);
        }
    }
}

fn ticker(n: int, every: int) -> fn(Link[int, str]) uses clock {
    return fn(link) {
        for i in 0..n {
            sleep(every);
            give(link, "tick " + str(i));
        }
    };
}

fn silent(link: Link[int, str]) {
    let m = next_message(link, Wait.forever);
}
"""

INPUT_TICKS = INPUT_SHOW + """
fn main() uses console, clock, input {
    let ws = [started(start_worker(ticker(num(args()[0]), num(args()[1]))))];
    print("ready");
    var open = true;
    while open {
        let r = receive_line_or_first(ws, Wait.forever);
        print(show(r, fn(m) => m));
        set open = r != err(WorkerError.ended);
    }
}
"""

INPUT_IDLE = INPUT_SHOW + """
fn main() uses console, input {
    let ws = [started(start_worker(silent))];
    print("ready");
    print(show(receive_line_or_first(ws, Wait.at_most(num(args()[0]))), fn(m) => m));
}
"""

INPUT_COUNT_WAIT = INPUT_SHOW + """
fn main() uses console, input {
    let ws = [started(start_worker(silent))];
    var count = 0;
    var open = true;
    while open {
        match receive_line_or_first(ws, Wait.forever) {
            case ok(event) {
                match event {
                    case line(l) {
                        if l == err("eof") {
                            set open = false;
                        } else {
                            set count = count + 1;
                        }
                    }
                    case arrival(_) {
                    }
                }
            }
            case err(_) {
                set open = false;
            }
        }
    }
    print(str(count));
}
"""

INPUT_COUNT_READ = """
fn main() uses console, input {
    var count = 0;
    while read_line() != err("eof") {
        set count = count + 1;
    }
    print(str(count));
}
"""

INPUT_BACKGROUND = """
fn answer(n: int, r: http.BytesRequest) -> http.BytesResponse {
    return new http.BytesResponse { status: 200, headers: new list[http.Header], body: r.body };
}

fn console_loop(n: int) -> result[void] uses console, input {
    let none = new list[Worker[int, int]];
    var open = true;
    while open {
        match receive_line_or_first(none, Wait.forever) {
            case ok(event) {
                match event {
                    case line(l) {
                        match l {
                            case ok(text) {
                                print("bg: " + text);
                            }
                            case err(e) {
                                set open = false;
                            }
                        }
                    }
                    case arrival(_) {
                    }
                }
            }
            case err(_) {
                set open = false;
            }
        }
    }
    return ok();
}

fn main() uses console, input, serve {
    let setup: fn() -> result[int] = fn() => ok(0);
    match http.serve_workers_background(args()[0], 1, setup, answer, console_loop) {
        case ok() {
        }
        case err(e) {
            print("serve: " + e);
        }
    }
}
"""


def live(d, source, writes, args=(), flags=(), head=""):
    """Runs a program that prints "ready" first, writing `writes` ((ms after "ready", bytes or None to
    close stdin)) to its input. ([(ms after "ready", line)], {index of write: ms written}, stderr, status)."""
    with open(os.path.join(d, "main.vo"), "w") as f:
        f.write(module_form(head + PRELUDE + source))
    p = subprocess.Popen([VO, "run", "--timeout", str(60 * SLOW), *flags, "main.vo", *(["--", *args] if args else [])],
                         cwd=d, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    first = p.stdout.readline()
    t0 = time.monotonic()
    written = {}

    def feed():
        for i, (at, data) in enumerate(writes):
            delay = t0 + at / 1000 - time.monotonic()
            if delay > 0:
                time.sleep(delay)
            try:
                if data is None:
                    p.stdin.close()
                else:
                    p.stdin.write(data)
                    p.stdin.flush()
            except (BrokenPipeError, ValueError):
                pass
            written[i] = (time.monotonic() - t0) * 1000

    feeder = threading.Thread(target=feed, daemon=True)
    feeder.start()
    lines = [(0.0, first.decode().rstrip("\n"))]
    for raw in p.stdout:
        lines.append(((time.monotonic() - t0) * 1000, raw.decode().rstrip("\n")))
    feeder.join(10 * SLOW)
    err = p.stderr.read().decode()
    p.wait(timeout=30 * SLOW)
    return lines, written, err, p.returncode


def group_input():
    with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "build")) as d:
        # order and latency: ticks every 100 ms; lines at 250 and 550 ms; the input closed at 750 ms
        lines, written, err, status = live(d, INPUT_TICKS, [(250, b"hello\n"), (550, b"bye\n"), (750, None)],
                                           args=("10", "100"))
        texts = [t for _, t in lines]
        want = ["ready", "tick 0", "tick 1", "you: hello", "tick 2", "tick 3", "tick 4", "you: bye", "tick 5",
                "tick 6", "input: eof", "tick 7", "tick 8", "tick 9", "worker: ended", "all: ended"]
        if EMULATED:  # timing under qemu is not the program's: only the lines' order and each once
            mine = [t for t in texts if not t.startswith("tick")]
            case("input/order-and-latency", status == 0 and sorted(texts) == sorted(want) and
                 mine == ["ready", "you: hello", "you: bye", "input: eof", "worker: ended", "all: ended"],
                 f"{texts} {err[-300:]}")
        else:
            late = [(t, round(at - written[i])) for i, t in ((0, "you: hello"), (1, "you: bye"), (2, "input: eof"))
                    for at, u in lines if u == t and at - written[i] > 20]
            case("input/order-and-latency", status == 0 and texts == want and not late,
                 f"status {status}, late {late}, {texts} {err[-300:]}")

        # a partial line is not a line: "hel" at 150 ms, "lo\n" at 450 ms
        lines, written, err, status = live(d, INPUT_TICKS, [(150, b"hel"), (450, b"lo\n"), (550, None)],
                                           args=("6", "100"))
        texts = [t for _, t in lines]
        at = [a for a, t in lines if t == "you: hello"]
        want = ["ready", "tick 0", "tick 1", "tick 2", "tick 3", "you: hello", "tick 4", "input: eof", "tick 5",
                "worker: ended", "all: ended"]
        ok = status == 0 and texts.count("you: hello") == 1 and not any(t.startswith("you: hel") and t != "you: hello"
                                                                        for t in texts)
        if not EMULATED:
            ok = ok and texts == want and at and at[0] >= written[1] - 1
        case("input/partial-line", ok, f"status {status}, {texts}, hello at {at}, written {written} {err[-300:]}")

        # idle: 2 s of waiting against none, on a held-open input
        def cpu(ms):
            before = resource.getrusage(resource.RUSAGE_CHILDREN)
            lines, _, err, status = live(d, INPUT_IDLE, [(ms + 1000 * SLOW, None)], args=(str(ms),))
            after = resource.getrusage(resource.RUSAGE_CHILDREN)
            used = (after.ru_utime - before.ru_utime + after.ru_stime - before.ru_stime) * 1000
            return used, [t for _, t in lines], status
        base, t0, s0 = cpu(0)
        idle, t1, s1 = cpu(2000)
        ok = s0 == s1 == 0 and t0 == t1 == ["ready", "all: timeout"]
        if not EMULATED:
            ok = ok and idle - base < 10
        case("input/idle-cpu", ok, f"{idle:.1f} ms of CPU waiting 2 s, {base:.1f} ms waiting 0: {t1} {s1}")
        print(f"input: 2 s of waiting costs {idle - base:.1f} ms of CPU")

        # volume: 100,000 lines through the wait (one idle worker) against read_line
        text = "".join(f"line {i}\n" for i in range(100000))

        def timed(source):
            with open(os.path.join(d, "main.vo"), "w") as f:
                f.write(module_form(PRELUDE + source))
            best, out = None, None
            for _ in range(3):
                t = time.monotonic()
                r = subprocess.run([VO, "run", "--timeout", str(120 * SLOW), "main.vo"], cwd=d, input=text,
                                   capture_output=True, text=True, timeout=240 * SLOW)
                took = time.monotonic() - t
                best = took if best is None else min(best, took)
                out = r.stdout + r.stderr
            return best, out
        waited, out_w = timed(INPUT_COUNT_WAIT)
        read, out_r = timed(INPUT_COUNT_READ)
        ok = out_w == out_r == "100000\n"
        if not EMULATED:
            ok = ok and waited <= 2 * read
        case("input/volume", ok, f"wait {waited:.2f} s, read_line {read:.2f} s; {out_w[-200:]!r} {out_r[-200:]!r}")
        print(f"input: 100,000 lines in {waited:.2f} s through the wait, {read:.2f} s with read_line")

        # replay: lines at jittered times race a worker's ticks; each recording replays to its run
        runs = 100 if not EMULATED else 10
        differ, outputs = [], set()
        rng = random.Random(81)
        for i in range(runs):
            writes = sorted(rng.uniform(0, 120) for _ in range(3))
            lines, _, err, status = live(d, INPUT_TICKS, [(at, f"line {k}\n".encode()) for k, at in enumerate(writes)]
                                         + [(140, None)], args=("6", "20"), flags=("--record", "r.jsonl"))
            out = "".join(t + "\n" for _, t in lines)
            p = subprocess.run([VO, "replay", "r.jsonl"], cwd=d, capture_output=True, text=True,
                               stdin=subprocess.DEVNULL, timeout=120 * SLOW)
            outputs.add(out)
            if (out, err, status) != (p.stdout, p.stderr, p.returncode):
                differ.append((i, status, p.returncode, out[-200:], p.stdout[-200:], p.stderr[-300:]))
        case("input/replay", not differ, f"{len(differ)} of {runs}: {differ[:1]}")
        print(f"input: {runs} recordings of lines racing ticks, {len(outputs)} different outputs")
        if not EMULATED:
            case("input/the-race-is-real", len(outputs) > 1, "every run printed the same: lines and ticks do not race")

        # a server's background function waits on the input
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        with open(os.path.join(d, "main.vo"), "w") as f:
            f.write(module_form("import std.http;\n" + PRELUDE + INPUT_BACKGROUND))
        p = subprocess.Popen([VO, "run", "--timeout", str(60 * SLOW), "main.vo", "--", str(port)], cwd=d,
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        got = []
        reader = threading.Thread(target=lambda: got.extend(l.decode().rstrip("\n") for l in p.stdout), daemon=True)
        reader.start()
        for k, data in enumerate((b"one\n", b"two\n")):
            time.sleep(0.2 * SLOW * k)
            try:
                p.stdin.write(data)
                p.stdin.flush()
            except BrokenPipeError:
                break
        end = time.monotonic() + 10 * SLOW
        while time.monotonic() < end and got.count("bg: two") < 1:
            time.sleep(0.05)
        p.send_signal(signal.SIGTERM)
        try:
            p.wait(timeout=10 * SLOW)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
        reader.join(5)
        mine = [t for t in got if t.startswith("bg: ")]
        case("input/background", mine == ["bg: one", "bg: two"], f"{got[-10:]} {p.stderr.read().decode()[-300:]}")


GROUPS = {"exchange": group_exchange, "leaks": group_leaks, "deadline": group_deadline, "speed": group_speed,
          "replay": group_replay, "stop": group_stop, "stop-input": input_stop, "input": group_input}


def main():
    names = list(GROUPS)
    if "--group" in sys.argv:
        names = [sys.argv[sys.argv.index("--group") + 1]]
    os.makedirs(os.path.join(ROOT, "build"), exist_ok=True)
    for name in names:
        GROUPS[name]()
    if failures:
        print(f"workers: {len(failures)} of {cases} checks failed")
        sys.exit(1)
    print(f"workers: {cases} checks passed ({', '.join(names)})")


if __name__ == "__main__":
    main()
