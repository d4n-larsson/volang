#!/usr/bin/env python3
"""Spec 097: serving HTTP on a port the system picks (tcp.listen("0"), tcp.serve_address).

  serve_listener.py                every group
  serve_listener.py --quick        what `make test` runs (3 pairs instead of 20)
  serve_listener.py --group NAME   one group: pairs, prints, forms, taken, replay
"""
import os
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import events as ev  # noqa: E402  case, lines, VO, SLOW
from events import case, lines  # noqa: E402

QUICK = "--quick" in sys.argv
SLOW = ev.SLOW * (10 if os.environ.get("VO_GC_STRESS") else 1)

# The guide's test (site/docs/guide/apis.md, "Serving on a free port"): no port number anywhere.
GUIDE = r"""import std.http;
import std.tcp;
import std.web;
import std.workers;

fn app() -> web.App[int] {
    return web.web_app([web.health_route(new list[web.HealthCheck[int]])]);
}

fn start() -> result[int] {
    return ok(0);
}

# The app's real server in a worker, on a port the system picks: the status of GET /health.
fn health_over_http() -> result[int] uses net("localhost"), serve("0") {
    let l = try map_err(tcp.listen("0"), tcp.tcp_error_text);
    let serving: fn(workers.Link[int, int]) uses serve = fn(link) {
        match web.serve_app(tcp.serve_address(l), 2, start, app()) {
            case ok() {
            }
            case err(_) {
            }
        }
    };
    let w = try map_err(workers.start_worker(serving), fn(e) => "no worker");
    let answer = http.get("http://localhost:" + str(l.port) + "/health");
    workers.stop_worker(w);
    tcp.close_listener(l);
    let r = try answer;
    return ok(r.status);
}

test "the app answers over HTTP on a free port" uses net("localhost"), serve("0") {
    expect_eq(health_over_http(), ok(200));
}
"""

# A program that serves on a free port and says which. {SERVE} is the serving statement, on `address`.
PRINTS = r"""import std.http;
import std.tcp;
import std.web;
import std.websocket;

fn reply(r: http.Request) -> http.Response uses console {
    print("got " + r.path);
    return new http.Response { status: 200, headers: new list[http.Header], body: "hi " + r.path };
}

fn route(n: int, r: http.Request, vars: map[str, str]) -> result[http.Response] uses console {
    return ok(reply(r));
}

fn start() -> result[int] {
    return ok(0);
}

fn main() -> result[void] uses console, serve("{A}") {
    let l = try map_err(tcp.listen("{A}"), tcp.tcp_error_text);
    print("listening on " + str(l.port));
    let address = tcp.serve_address(l);
    {SERVE}
    print("stopped");
    {AFTER}
    return ok();
}
"""

FORMS = {
    "serve": "try http.serve(address, reply);",
    "serve_workers": "try http.serve_workers(address, 2, start, fn(n, r) => reply(r));",
    "serve_app": "try web.serve_app(address, 2, start, web.web_app([web.on_request(\"GET\", \"/{p}\", route)]));",
    "serve_app_background": "try web.serve_app_background(address, 2, start, web.web_app([web.on_request(\"GET\", \"/{p}\", route)]), fn(n) => ok());",
    "serve_held": "try websocket.serve_held(address, 2, start, fn(n, r) => reply(r), fn(n, c, m) => ok());",
}

TAKEN_AFTER = r"""match http.serve(address, reply) {
        case ok() {
            print("served again");
        }
        case err(e) {
            print(e);
        }
    }
    match tcp.accept(l, 100) {
        case ok(_) {
            print("accepted");
        }
        case err(e) {
            print(tcp.tcp_error_text(e));
        }
    }"""


def program(d, serve="try http.serve(address, reply);", address="0", after=""):
    with open(os.path.join(d, "p.vo"), "w") as f:
        f.write(PRINTS.replace("{SERVE}", serve).replace("{AFTER}", after).replace("{A}", address))


class Run:
    """vo run (or replay) of p.vo with stdout and stderr in files; .port once it printed its port."""

    def __init__(self, d, words):
        self.out_path, self.err_path = os.path.join(d, "out"), os.path.join(d, "err")
        self.out_f, self.err_f = open(self.out_path, "w"), open(self.err_path, "w")
        self.p = subprocess.Popen([ev.VO] + words, cwd=d, stdout=self.out_f, stderr=self.err_f)
        self.port = None
        end = time.time() + 30 * SLOW
        while time.time() < end and self.p.poll() is None:
            for line in self.out():
                if line.startswith("listening on "):
                    self.port = int(line.split()[2])
                    return
            time.sleep(0.05)

    def out(self):
        return open(self.out_path).read().splitlines()

    def stop(self):
        if self.p.poll() is None:
            self.p.send_signal(signal.SIGTERM)
        try:
            self.p.wait(timeout=60 * SLOW)
        except subprocess.TimeoutExpired:
            self.p.kill()
            self.p.wait()
        self.out_f.close()
        self.err_f.close()
        return self.p.returncode, self.out(), open(self.err_path).read()


def get(port, path, host="127.0.0.1"):
    try:
        with urllib.request.urlopen(f"http://{host}:{port}{path}", timeout=10 * SLOW) as r:
            return r.status, r.read().decode()
    except OSError as e:
        return None, str(e)


def group_pairs(d):
    """SC-001: two runs of the guide's test at once, each on its own port, every run passing."""
    pairs = 3 if QUICK else 20
    for k in range(2):
        os.makedirs(os.path.join(d, str(k)))
        with open(os.path.join(d, str(k), "main.vo"), "w") as f:
            f.write(GUIDE)
    passed, bad = 0, []
    for _ in range(pairs):
        results = [None, None]

        def one(k):
            results[k] = ev.vo(os.path.join(d, str(k)), ["test", "main.vo"])

        ts = [threading.Thread(target=one, args=(k,)) for k in range(2)]
        for t in ts:
            t.start()
        for t in ts:
            t.join()
        for code, out, err in results:
            if code == 0:
                passed += 1
            else:
                bad.append((code, out, err[-400:]))
    if bad:
        print(f"  failed: {bad[0]}")
    lines(f"pairs/{2 * pairs} runs of the guide's test, two at a time, pass", passed, 2 * pairs)


def group_prints(d):
    """User Story 2: the program prints its port, answers on it, and stops on SIGTERM with 0."""
    for address, host in (("0", "127.0.0.1"), ("0.0.0.0:0", "127.0.0.1")):
        sub = os.path.join(d, address.replace(":", "_"))
        os.makedirs(sub)
        program(sub, address=address)
        r = Run(sub, ["run", "p.vo"])
        ok_port = r.port is not None and 0 < r.port < 65536
        status, body = get(r.port, "/a", host) if ok_port else (None, "")
        code, out, err = r.stop()
        case(f"prints/{address}: a port, an answer on it, exit 0 at SIGTERM",
             ok_port and (status, body) == (200, "hi /a") and code == 0 and out[-1:] == ["stopped"],
             f"port {r.port}, answer {status} {body!r}, exit {code}, out {out}, err {err[-400:]}")


def group_forms(d):
    """User Story 3: every kind of serve function serves on a listener."""
    for name, serve in FORMS.items():
        sub = os.path.join(d, name)
        os.makedirs(sub)
        program(sub, serve=serve)
        r = Run(sub, ["run", "p.vo"])
        status, body = get(r.port, "/x") if r.port else (None, "")
        code, out, err = r.stop()
        case(f"forms/{name} answers on a listener", (status, body, code) == (200, "hi /x", 0),
             f"port {r.port}, answer {status} {body!r}, exit {code}, out {out}, err {err[-400:]}")


def group_taken(d):
    """User Story 4, scenario 3: a server owns its listener; after it stops, the listener is closed."""
    program(d, after=TAKEN_AFTER)
    r = Run(d, ["run", "p.vo"])
    status, _ = get(r.port, "/") if r.port else (None, "")
    code, out, err = r.stop()
    want = ["stopped", "the listener is closed, or a server took it", "the connection is closed"]
    case("taken/serving again and accepting after the server stopped are refused",
         status == 200 and code == 0 and out[-3:] == want, f"answer {status}, exit {code}, out {out}, err {err[-400:]}")


def group_replay(d):
    """FR-005: a recorded run replays with its port and requests, opening no port."""
    program(d)
    r = Run(d, ["run", "--record", "rec.jsonl", "p.vo"])
    answers = [get(r.port, p)[0] for p in ("/one", "/two")] if r.port else []
    code, out, err = r.stop()
    held = socket.socket()  # the recorded port taken: a replay that tried to listen would fail
    held.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        held.bind(("127.0.0.1", r.port or 0))
        held.listen(1)
        rcode, rout, rerr = ev.vo(d, ["replay", "rec.jsonl"])
    finally:
        held.close()
    case("replay/the same output and status, the recorded port, no port opened",
         answers == [200, 200] and (rcode, rout) == (code, out) and f"listening on {r.port}" in rout,
         f"answers {answers}; run {code} {out}; replay {rcode} {rout} {rerr[-400:]}")


GROUPS = {"pairs": group_pairs, "prints": group_prints, "forms": group_forms, "taken": group_taken,
          "replay": group_replay}


def main():
    args = sys.argv[1:]
    names = list(GROUPS)
    if "--group" in args:
        names = [a for i, a in enumerate(args) if i and args[i - 1] == "--group"]
    with tempfile.TemporaryDirectory() as d:
        for n in names:
            sub = os.path.join(d, n)
            os.mkdir(sub)
            GROUPS[n](sub)
    print(f"serve_listener: {len(names)} groups, {ev.cases} cases, {len(ev.failures)} failures")
    return 1 if ev.failures else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(line_buffering=True)
    sys.exit(main())
