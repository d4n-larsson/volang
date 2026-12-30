#!/usr/bin/env python3
"""Spec 149: std.shared's limits between real processes.

  exact    a server with 4 workers: 100 requests at once for one key of a limit of 10: 10 get through, 90 get 429
           with Retry-After, and another key is not affected (SC-001; 1,000 rounds, --quick 25)
  window   real time: the caller is let through once Retry-After has passed
  killed   workers killed while requests come in: never more than the limit gets through, and the server goes on
  points   (the stress build, build-stress/vo or $VO_STRESS_BIN; skipped without one) a worker that dies at each
           point where it holds the table (src/rt_shared.c, die_at): the next request takes the lock over
  room     1,000,000 keys: the table's memory stays within 17 MiB, and keys counted before stay counted (SC-003)
  replay   a recorded run gives the same answers, and the recording has no key
  cost     one use in the program, and a request with and without a limit (SC-002: at most 20 microseconds more)

  shared.py [--quick] [GROUP...]
"""
import collections
import os
import signal
import statistics
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import operations  # noqa: E402
from operations import ROOT, Server, free_port, wait_port  # noqa: E402

import http.client

QUICK = "--quick" in sys.argv
STRESS = os.environ.get("VO_STRESS_BIN", os.path.join(ROOT, "build-stress", "vo"))
problems = []
checks = 0

SERVER = """import std.http;
import std.shared;

fn setup() -> result[int] {
    return ok(0);
}

fn number(s: str) -> int {
    return value_or(parse_int(s), 1);
}

fn answer(status: int, headers: list[http.Header]) -> http.Response {
    return new http.Response { status: status, headers: headers, body: "" };
}

# /COUNT/WINDOW/KEY takes one use; /plain takes none
fn handle(state: int, r: http.Request) -> http.Response uses shared {
    let p = split(r.path, "/");
    if len(p) < 4 {
        return answer(200, new list[http.Header]);
    }
    match shared.take(shared.limit("test", number(p[1]), number(p[2])), p[3]) {
        case ok() {
            return answer(200, new list[http.Header]);
        }
        case err(ms) {
            return answer(429, [new http.Header { name: "Retry-After", value: str((ms + 999) / 1000) }]);
        }
    }
}

fn main() -> result[void] uses serve("PORT"), shared {
    return http.serve_workers("PORT", 4, setup, handle);
}
"""


def check(what, good, detail=""):
    global checks
    checks += 1
    if not good:
        problems.append(what)
        print(f"FAIL {what}: {detail}")


class Running:
    def __init__(self, vo=None):
        self.dir = tempfile.TemporaryDirectory(prefix="vo-shared-")
        self.port = free_port()
        with open(os.path.join(self.dir.name, "main.vo"), "w") as f:
            f.write(SERVER.replace("PORT", str(self.port)))
        before = operations.VO
        operations.VO = vo or before
        self.p = Server(self.dir.name, ["--workers", "4", "main.vo"])
        operations.VO = before
        if not wait_port(self.port, self.p):
            raise SystemExit("the server did not start: " + self.p.stderr_text())

    def get(self, path, timeout=30):
        """(status, Retry-After) of one request on its own connection; status 0 when none came."""
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=timeout)
        try:
            c.request("GET", path, headers={"Connection": "close"})
            r = c.getresponse()
            r.read()
            return r.status, r.getheader("Retry-After")
        except (OSError, http.client.HTTPException):
            return 0, None
        finally:
            c.close()

    def at_once(self, paths, threads=20):
        out = []
        todo = collections.deque(paths)

        def work():
            while True:
                try:
                    p = todo.popleft()
                except IndexError:
                    return
                out.append(self.get(p))

        ts = [threading.Thread(target=work) for _ in range(threads)]
        for t in ts:
            t.start()
        for t in ts:
            t.join()
        return out

    def workers(self):
        r = subprocess.run(["pgrep", "-P", str(self.p.pid)], capture_output=True, text=True)
        return [int(x) for x in r.stdout.split()]

    def stop(self):
        self.p.send_signal(signal.SIGTERM)
        try:
            self.p.communicate(timeout=40)
        except subprocess.TimeoutExpired:
            self.p.kill()
            check("the server stops", False, "still running 40 s after SIGTERM")
        self.dir.cleanup()


def exact():
    s = Running()
    bad = 0
    for i in range(25 if QUICK else 1000):
        got = s.at_once([f"/10/60000/caller{i}"] * 100)
        passed = sum(g[0] == 200 for g in got)
        slowed = sum(g[0] == 429 and g[1] is not None and 1 <= int(g[1]) <= 60 for g in got)
        if (passed, slowed) != (10, 90):
            bad += 1
            check(f"round {i}", False, f"{passed} passed, {slowed} slowed down")
        if s.get(f"/10/60000/other{i}")[0] != 200:
            check(f"round {i}: another caller", False, "refused")
    check("10 of 100 in every round", not bad, f"{bad} rounds")
    s.stop()


def window():
    s = Running()
    first = [s.get("/2/1500/a")[0] for _ in range(3)]
    status, wait = s.get("/2/1500/a")
    check("a window: refused", first == [200, 200, 429] and status == 429 and wait in ("1", "2"), f"{first} {status} {wait}")
    time.sleep(int(wait or 2))
    check("a window: let through after Retry-After", s.get("/2/1500/a")[0] == 200)
    s.stop()


def killed():
    s = Running()
    stop = threading.Event()
    kills = [0]

    def killer():
        while not stop.is_set():
            for pid in s.workers()[:1]:
                try:
                    os.kill(pid, signal.SIGKILL)
                    kills[0] += 1
                except OSError:
                    pass
            time.sleep(0.05)

    t = threading.Thread(target=killer)
    t.start()
    i = 0
    while kills[0] < (10 if QUICK else 200):
        i += 1
        got = s.at_once([f"/10/60000/k{i}"] * 100)
        passed = sum(g[0] == 200 for g in got)
        check(f"killed: round {i}", passed <= 10, f"{passed} passed")
    stop.set()
    t.join()
    time.sleep(0.5)
    check("killed: the server goes on", s.get("/10/60000/after")[0] == 200)
    s.stop()


def points():
    if not os.path.exists(STRESS):
        print("points: skipped, no stress build")
        return
    s = Running(STRESS)
    # the uses left of 3 afterwards: a new entry counts from the write of its window's end, the last one
    for point, left in ((1, 3), (2, 3), (3, 2), (4, 1)):
        key = f"/3/60000/p!die{point}"
        if point == 4:  # in an entry that is there
            check("point 4: a use before", s.get(key)[0] == 200)
        t0 = time.monotonic()
        died = s.get(key)[0]
        check(f"point {point}: the worker died", died in (0, 500, 502, 503), died)
        got = [s.get(key)[0] for _ in range(4)]
        check(f"point {point}: {left} uses are left", got == [200] * left + [429] * (4 - left), got)
        check(f"point {point}: the lock is taken over at once", time.monotonic() - t0 < 5)
    s.stop()


def run_program(body, args=(), effects="console, shared", name="main.vo", d=None, status=False):
    src = f"""import std.shared;

fn main() uses {effects} {{
{body}
}}
"""
    with open(os.path.join(d, name), "w") as f:
        f.write(src)
    if status:  # what it printed, and its shared memory in KiB while it waits for a line
        p = subprocess.Popen([operations.VO, "run", "--timeout", "300", name], cwd=d, stdin=subprocess.PIPE,
                             stdout=subprocess.PIPE, text=True)
        line = p.stdout.readline()
        with open(f"/proc/{p.pid}/status") as f:
            kib = int(next(x for x in f if x.startswith("RssShmem:")).split()[1])
        p.communicate("\n")
        return line, kib
    return subprocess.run([operations.VO, "run", "--timeout", "300", *args, name], cwd=d, capture_output=True, text=True)


def room():
    with tempfile.TemporaryDirectory(prefix="vo-shared-") as d:
        out, kib = run_program("""    let l = shared.limit("many", 1, 3600000);
    let early = 100000;
    var refused = 0;
    for i in 0..1000000 {
        if shared.take(l, str(i)) != ok() {
            set refused = refused + 1;
        }
    }
    var kept = 0;
    for i in 0..early {
        if shared.take(l, str(i)) != ok() {
            set kept = kept + 1;
        }
    }
    print(str(refused) + " " + str(kept));
    print(value_or(read_line(), ""));""", effects="console, input, shared", d=d, status=True)
        refused, kept = (int(x) for x in out.split()) if out else (0, 0)
        check("room: the rest is refused", 1000000 - 524288 <= refused <= 500000, out)
        check("room: who was counted stays counted", kept == 100000, kept)
        check("room: at most 17 MiB", kib <= 17 * 1024, f"{kib} KiB")
        print(f"room: {1000000 - refused} of 1,000,000 keys counted, {kib / 1024:.1f} MiB shared")


def replay():
    with tempfile.TemporaryDirectory(prefix="vo-shared-") as d:
        body = """    let l = shared.limit("sign_in", 2, 60000);
    for _ in 0..3 {
        print(str(shared.take(l, "secret-token") == ok()));
    }"""
        r = run_program(body, ["--record", "r.jsonl"], d=d)
        rec = open(os.path.join(d, "r.jsonl")).read()
        p = subprocess.run([operations.VO, "replay", "r.jsonl"], cwd=d, capture_output=True, text=True)
        check("replay: the same", r.stdout == p.stdout == "true\ntrue\nfalse\n", r.stdout + p.stdout + p.stderr)
        check("replay: the limit's name, not the key", rec.count('"sign_in"') == 3 and "secret-token" not in rec, rec[:400])
        with open(os.path.join(d, "r.jsonl"), "w") as f:
            f.write(rec.replace('"sign_in","value":"0"', '"sign_in","value":"-1"'))
        p = subprocess.run([operations.VO, "replay", "r.jsonl"], cwd=d, capture_output=True, text=True)
        check("replay: a damaged recording", "T0008" in p.stderr, p.stderr[:300])


def cost():
    with tempfile.TemporaryDirectory(prefix="vo-shared-") as d:
        t = []
        for on in (0, 1):
            r = run_program(f"""    let l = shared.limit("c", 1000000000, 3600000);
    let start = now_ms();
    var n = 0;
    for i in 0..300000 {{
        let key = str(i % 1000);
        {'if shared.take(l, key) == ok() {' if on else 'if key != "" {'}
            set n = n + 1;
        }}
    }}
    print(str(now_ms() - start));""", effects="console, clock, shared" if on else "console, clock", d=d)
            t.append(int(r.stdout or 0) / 300)
        print(f"cost: a use takes {t[1] - t[0]:.2f} microseconds")
        check("cost: a use", t[1] - t[0] < 20, t)
    s = Running()
    took = {"/plain": [], "/1000000000/3600000/a": []}
    c = http.client.HTTPConnection("127.0.0.1", s.port)
    for i in range(1000 if QUICK else 10000):
        for path, xs in took.items():
            t0 = time.perf_counter_ns()
            c.request("GET", path)
            c.getresponse().read()
            xs.append(time.perf_counter_ns() - t0)
    c.close()
    a, b = (statistics.median(x) / 1000 for x in took.values())
    print(f"cost: a request {a:.1f} microseconds at the median, {b:.1f} with a limit")
    s.stop()


GROUPS = {f.__name__: f for f in (exact, window, killed, points, room, replay, cost)}


def main():
    names = [a for a in sys.argv[1:] if not a.startswith("--")] or list(GROUPS)
    for n in names:
        GROUPS[n]()
    print(f"shared: {len(names)} groups, {checks} checks, {len(problems)} failures")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
