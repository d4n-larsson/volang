#!/usr/bin/env python3
"""Spec 070: event streams the server holds (sse.subscribe, sse.publish, the background function).

  held.py                 every group but speed
  held.py --quick         what `make test` runs (small numbers, no waits over a few seconds)
  held.py --group NAME    one group: hold, publish, single, care, hostile, background, replay, speed

Each group runs a vo server on a free port (VoServer of tests/events.py) and talks to it with sockets.
"""
import json
import os
import random
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import events as ev  # noqa: E402  VoServer, raw_get, case, lines, vo, SLOW
from events import VoServer, raw_get, case, lines  # noqa: E402

QUICK = "--quick" in sys.argv
SLOW = ev.SLOW * (10 if os.environ.get("VO_GC_STRESS") else 1)  # qemu, or the collector at every allocation

APP = r"""import std.http;
import std.metrics;
import std.sse;
import std.time;

fn text(status: int, body: str) -> http.Response {
    return new http.Response { status: status, headers: new list[http.Header], body: body };
}

fn note(data: str) -> sse.StreamEvent {
    return new sse.StreamEvent { name: "note", data: data, id: "" };
}

fn live(r: http.Request, topics: str) -> http.Response uses serve {
    let options = new sse.HeldOptions { headers: [new http.Header { name: "X-Kind", value: "held" }], max_held: {M} };
    let first = [new sse.StreamEvent { name: "hello", data: topics, id: "1" }, note("first")];
    return sse.subscribe(r, options, split(topics, ","), first);
}

fn count(r: result[int, sse.StreamError]) -> int {
    match r {
        case ok(n) {
            return n;
        }
        case err(_) {
            return -1;
        }
    }
}

fn own[E: effects](s: sse.EventStream[uses E]) -> result[void] uses E, clock {
    while true {
        try map_err(sse.keep_alive(s), sse.stream_error_text);
        sleep(100);
    }
}

fn handle(r: http.Request) -> http.Response uses serve, clock, log, console {
    let parts = split(r.path, "/");
    if len(parts) == 3 and parts[1] == "live" {
        let resp = live(r, parts[2]);
        print("live " + str(resp.status));
        return resp;
    }
    if len(parts) == 3 and parts[1] == "tell" {
        return text(200, str(count(sse.publish(parts[2], note(r.body)))));
    }
    if len(parts) == 4 and parts[1] == "burst" {
        var sum = 0;
        var n = 0;
        match parse_int(parts[3]) {
            case ok(k) {
                set n = k;
            }
            case err(_) {
            }
        }
        for i in 0..n {
            set sum = sum + count(sse.publish(parts[2], note(r.body + str(i + 1))));
        }
        return text(200, str(sum));
    }
    if r.path == "/twice" {
        let a = live(r, "a");
        let b = live(r, "a");
        print("twice " + str(a.status) + " " + str(b.status));
        return text(200, "");
    }
    if r.path == "/own" {
        return sse.serve_events(r, new sse.StreamOptions { headers: new list[http.Header], max_open: 0 }, own);
    }
    if r.path == "/metrics" {
        return text(200, metrics.metrics_text(new list[metrics.Metric]));
    }
    return text(200, "ok");
}

fn setup() -> result[int] {
    return ok(0);
}

fn main() -> result[void] uses console, clock, log, serve("{P}") {
    try {SERVE};
    return ok();
}
"""
WORKERS = 'http.serve_workers("{P}", {W}, setup, fn(n, r) => handle(r))'
SINGLE = 'http.serve("{P}", handle)'


def app(d, workers=2, max_held=0, single=False, extra=()):
    src = APP.replace("{SERVE}", SINGLE if single else WORKERS.replace("{W}", str(workers))).replace("{M}", str(max_held))
    return VoServer(d, src, extra=extra)


class Stream:
    """One client of a stream: .status, .head, then events as (name, data, id); comments are counted."""

    def __init__(self, port, path, rid=None, read=True, rcvbuf=0):
        self.s = socket.socket()
        if rcvbuf:  # a small window: the server's kernel takes little for a client that does not read
            self.s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, rcvbuf)
        self.s.settimeout(30)
        self.s.connect(("127.0.0.1", port))
        more = f"X-Request-Id: {rid}\r\n" if rid else ""
        self.s.sendall(f"GET {path} HTTP/1.1\r\nHost: x\r\n{more}\r\n".encode())
        self.buf = b""
        self.events, self.comments, self.closed = [], 0, False
        self.count, self.tail = 0, b""  # for pump(raw=True)
        self.status, self.head = 0, ""
        if read:
            self.read_head()

    def read_head(self):
        while b"\r\n\r\n" not in self.buf:
            if not self.fill(10):
                break
        head, _, self.buf = self.buf.partition(b"\r\n\r\n")
        self.head = head.decode(errors="replace")
        try:
            self.status = int(self.head.split()[1])
        except (IndexError, ValueError):
            self.status = 0
        self.parse()

    def fill(self, timeout):
        self.s.settimeout(timeout)
        try:
            got = self.s.recv(1 << 16)
        except (socket.timeout, BlockingIOError):
            return False
        except OSError:
            got = b""
        if not got:
            self.closed = True
            return False
        self.buf += got
        return True

    def parse(self):
        while b"\n\n" in self.buf or self.buf.startswith(b":\n"):
            if self.buf.startswith(b":\n"):
                self.comments += 1
                self.buf = self.buf[2:]
                continue
            block, _, self.buf = self.buf.partition(b"\n\n")
            name, data, eid = "message", [], ""
            for line in block.decode().split("\n"):
                if line == ":":
                    self.comments += 1
                elif line.startswith("event: "):
                    name = line[7:]
                elif line.startswith("id: "):
                    eid = line[4:]
                elif line.startswith("data: "):
                    data.append(line[6:])
                elif line == "data:":
                    data.append("")
            self.events.append((name, "\n".join(data), eid))

    def take(self, n, timeout=10):
        """Reads until n events are here (or the time passes, or the stream ends); the events so far."""
        end = time.time() + timeout * SLOW
        while len(self.events) < n and not self.closed and time.time() < end:
            if self.fill(max(0.05, min(1.0, end - time.time()))):
                self.parse()
        return self.events

    def quiet(self, seconds=0.3):
        """Whatever arrives within seconds."""
        end = time.time() + seconds
        while time.time() < end and not self.closed:
            if self.fill(max(0.02, end - time.time())):
                self.parse()
        return self.events

    def ended(self, timeout=5):
        end = time.time() + timeout * SLOW
        while not self.closed and time.time() < end:
            if self.fill(0.2):
                self.parse()
        return self.closed

    def close(self):
        try:
            self.s.close()
        except OSError:
            pass


def post(port, path, body=b""):
    head, rest, _ = raw_get(port, path, method="POST", body=body)
    return rest.decode()


def get(port, path):
    head, rest, _ = raw_get(port, path)
    return rest.decode()


def status_of(port, path):
    head, rest, _ = raw_get(port, path)
    return int(head.split()[1])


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


def gauge(port):
    for line in get(port, "/metrics").splitlines():
        if line.startswith("http_conversations_open "):
            return int(float(line.split()[1]))
    return None


def firsts(topics):
    return [("hello", topics, "1"), ("note", "first", "")]


def story_one(d, tag, single):
    """Stories 1 and 4.4: the same checks against serve_workers and serve."""
    srv = app(d, workers=2, single=single)
    streams = []
    try:
        s = Stream(srv.port, "/live/a")
        streams.append(s)
        lines(f"{tag}/the head is an event stream's", (s.status, "text/event-stream" in s.head, "X-Kind: held" in s.head), (200, True, True))
        lines(f"{tag}/the first events arrive in order", s.take(2), firsts("a"))
        more = [Stream(srv.port, "/live/a") for _ in range(3)] + [Stream(srv.port, "/live/b") for _ in range(4)]
        streams += more
        for m in more:
            m.take(2)
        lines(f"{tag}/an ordinary route answers while 8 streams are open", [get(srv.port, "/plain") for _ in range(6)], ["ok"] * 6)
        lines(f"{tag}/a publish is told how many streams hold the topic", post(srv.port, "/tell/a", b"one"), "4")
        got_a = [x.take(3)[2:] for x in streams[:4]]
        lines(f"{tag}/every stream on the topic gets the event once", got_a, [[("note", "one", "")]] * 4)
        lines(f"{tag}/no stream on another topic does", [len(x.quiet(0.2)) for x in streams[4:]], [2] * 4)
        both = Stream(srv.port, "/live/a,b")
        streams.append(both)
        both.take(2)
        lines(f"{tag}/a publish to a topic nobody holds is 0", post(srv.port, "/tell/nobody", b"x"), "0")
        post(srv.port, "/tell/b", b"two")
        post(srv.port, "/tell/a", b"three")
        lines(f"{tag}/a stream on two topics gets both, in the order taken", both.take(4)[2:], [("note", "two", ""), ("note", "three", "")])
        n = 200 if QUICK else 1000
        one = Stream(srv.port, "/live/order")
        streams.append(one)
        one.take(2)
        lines(f"{tag}/a burst of {n} is counted", post(srv.port, f"/burst/order/{n}", b"e"), str(n))
        lines(f"{tag}/and arrives in order, none twice, none missing", [e[1] for e in one.take(2 + n, 30)[2:]], [f"e{i + 1}" for i in range(n)])
        twice = Stream(srv.port, "/twice")
        streams.append(twice)
        lines(f"{tag}/a request that subscribes twice is held once", (twice.status, len(twice.take(2))), (200, 2))
        s2 = socket.create_connection(("127.0.0.1", srv.port), timeout=10)
        s2.sendall(b"GET /live/a HTTP/1.1\r\nHost: x\r\n\r\nGET /plain HTTP/1.1\r\nHost: x\r\n\r\n")
        data = b""
        try:
            while b"\r\n" not in data:
                got = s2.recv(4096)
                if not got:
                    break
                data += got
        except OSError:
            pass
        s2.close()
        lines(f"{tag}/bytes after the request: 400", data.split(b"\r\n")[0], b"HTTP/1.1 400 Bad Request")
        lines(f"{tag}/and the server still answers", get(srv.port, "/plain"), "ok")
    finally:
        for x in streams:
            x.close()
        code, out, err = srv.stop()
    case(f"{tag}/the server stops cleanly", code == 0, f"{code} {err[-400:]}")
    case(f"{tag}/the second subscribe of that request had no connection", "twice 200 500" in out, out[-200:])
    return out, err


def group_hold(d):
    out, err = story_one(d, "hold", False)
    case("hold/the handler got 200 for each subscribe it was granted", out.count("live 200") >= 10, out[-200:])


def group_single(d):
    story_one(d, "single", True)


def group_publish(d):
    total, on_topic = (40, 10) if QUICK else (200, 50)
    srv = app(d, workers=2)
    streams = []
    try:
        for i in range(total):
            streams.append(Stream(srv.port, "/live/" + ("fifty" if i < on_topic else f"other{i % 7}")))
        for s in streams:
            s.take(2)
        t = time.time()
        plain = [get(srv.port, "/plain") for _ in range(20)]
        took = (time.time() - t) / 20
        lines(f"publish/{total} streams held by 2 workers: ordinary requests answered", plain, ["ok"] * 20)
        case("publish/and quickly", took < 0.05 * SLOW, f"{took * 1000:.1f} ms each")
        lines(f"publish/one publish reaches the {on_topic} streams of its topic", post(srv.port, "/tell/fifty", b"go"), str(on_topic))
        got = [s.take(3, 5)[2:] for s in streams[:on_topic]]
        lines("publish/each of them once", got, [[("note", "go", "")]] * on_topic)
        lines("publish/and no other", sum(len(s.quiet(0.01)) - 2 for s in streams[on_topic:]), 0)
        # four publishers at once (SC-004 in small): each stream gets its topics' events, per publisher in order
        n = 50 if QUICK else 500
        results = []

        def burst(k):
            results.append(post(srv.port, f"/burst/other{k}/{n}", f"p{k}-".encode()))

        threads = [threading.Thread(target=burst, args=(k,)) for k in range(4)]
        for th in threads:
            th.start()
        for th in threads:
            th.join()
        ok = True
        for i, s in enumerate(streams[on_topic:], start=on_topic):
            k = i % 7
            want = [f"p{k}-{j + 1}" for j in range(n)] if k < 4 else []
            if [e[1] for e in s.take(2 + len(want), 30)[2:]] != want:
                ok = False
        case("publish/four publishers at once: each stream exactly its topic's events, in order", ok)
    finally:
        for s in streams:
            s.close()
        code, out, err = srv.stop()
    case("publish/the server stops cleanly", code == 0, f"{code} {err[-400:]}")


def group_care(d):
    # dropped clients, the log record, the gauge
    srv = app(d, workers=2)
    try:
        gone = Stream(srv.port, "/live/a", rid="req-gone")
        stay = Stream(srv.port, "/live/a", rid="req-stay")
        ownsock, own_status = ev.open_stream(srv.port, "/own")
        gone.take(2)
        stay.take(2)
        time.sleep(0.3)
        lines("care/the gauge counts held streams and a handler's own stream", (own_status, gauge(srv.port)), (200, 3))
        gone.close()
        time.sleep(0.5)
        lines("care/a client that left is no longer counted", (post(srv.port, "/tell/a", b"x"), gauge(srv.port)), ("1", 2))
        ownsock.close()
        # a client that never reads: over 1 MiB waits, it is dropped; the others got everything meanwhile
        slow = Stream(srv.port, "/live/flood", rid="req-slow")
        slow.take(2)
        readers = [Stream(srv.port, "/live/flood") for _ in range(3)]
        for r in readers:
            r.take(2)
        n = 400
        big = b"x" * 20000
        done = []
        th = threading.Thread(target=lambda: done.append(post(srv.port, f"/burst/flood/{n}", big)))
        th.start()
        takers = [threading.Thread(target=r.take, args=(2 + n, 60)) for r in readers]  # (each reads as the events come)
        for t in takers:
            t.start()
        for t in takers:
            t.join()
        th.join()
        for r in readers:
            r.take(2 + n, 5)
        got = [len(r.events) - 2 for r in readers]
        lines("care/readers beside a client that takes nothing got every event", got, [n] * 3)
        time.sleep(0.5)
        lines("care/and that client is dropped", post(srv.port, "/tell/flood", b"x"), "3")
        for r in readers:
            r.close()
        # a worker killed: the streams are the server's, not its
        pids = subprocess.run(["pgrep", "-P", str(srv.p.pid)], capture_output=True, text=True).stdout.split()
        kids = []
        for p in pids:  # (bin/vo may be a wrapper: the workers are the children of the process that listens)
            kids += subprocess.run(["pgrep", "-P", p], capture_output=True, text=True).stdout.split()
        victims = kids or pids
        if victims:
            os.kill(int(victims[-1]), signal.SIGKILL)
        time.sleep(1.0)
        lines("care/a worker killed and replaced: the held stream still receives", (post(srv.port, "/tell/a", b"after"), stay.take(4, 5)[2:]), ("1", [("note", "x", ""), ("note", "after", "")]))
        if not QUICK:
            idle = Stream(srv.port, "/live/idle")
            idle.take(2)
            idle.quiet(27)
            lines("care/a quiet stream gets a comment within 26 s and no event", (idle.comments >= 1, len(idle.events)), (True, 2))
            idle.close()
    finally:
        code, out, err = srv.stop()
    case("care/the server stops cleanly", code == 0, f"{code} {err[-400:]}")
    ended = {r.get("request_id"): r for r in records(err, "stream_ended")}
    lines("care/one record for the client that left", (ended.get("req-gone", {}).get("end"), ended.get("req-gone", {}).get("events")), ("client_gone", 2))
    lines("care/one for the client that took nothing", ended.get("req-slow", {}).get("end"), "not_reading")
    lines("care/one for the stream open at the stop, with its events", (ended.get("req-stay", {}).get("end"), ended.get("req-stay", {}).get("events")), ("stopping", 4))
    case("care/each with its duration", all(isinstance(r.get("ms"), int) for r in ended.values()), str(ended))

    # the bound
    srv = app(d, workers=2, max_held=5)
    streams = []
    try:
        streams = [Stream(srv.port, "/live/a") for _ in range(7)]
        lines("care/max_held 5: the sixth and seventh get 503", [s.status for s in streams], [200] * 5 + [503] * 2)
        case("care/with Retry-After", "Retry-After: 5" in streams[5].head, streams[5].head)
        streams[0].close()
        time.sleep(0.5)
        again = Stream(srv.port, "/live/a")
        streams.append(again)
        lines("care/one left: the next is held", again.status, 200)
    finally:
        for s in streams:
            s.close()
        code, out, err = srv.stop()
    lines("care/the handler saw the refusals as its responses", (out.count("live 503"), out.count("live 200")), (2, 6))

    # the stop
    n = 30 if QUICK else 100
    for single in (False, True):
        label = "serve" if single else "serve_workers"
        srv = app(d, workers=2, single=single)
        streams = [Stream(srv.port, "/live/a") for _ in range(n)]
        for s in streams:
            s.take(2)
        t = time.time()
        code, out, err = srv.stop()
        took = time.time() - t
        lines(f"care/stop under {label}: every stream ended", sum(s.ended(3) for s in streams), n)
        case(f"care/stop under {label}: at once and cleanly", code == 0 and took < 2 * SLOW, f"{code} {took:.2f} s {err[-300:]}")
        lines(f"care/stop under {label}: a record each", len([r for r in records(err, "stream_ended") if r["end"] == "stopping"]), n)
        for s in streams:
            s.close()

    if not QUICK:
        srv = app(d, workers=2)
        try:
            # how much the kernel takes for a client that does not read differs per machine: a first
            # stream is filled until it is dropped (1 MiB waiting), the second gets half a MiB less
            probe = Stream(srv.port, "/live/probe", rcvbuf=4096)
            probe.take(2)
            sent = 0
            while sent < 2000 and post(srv.port, "/tell/probe", b"y" * 20000) == "1":
                sent += 1
            stuck = Stream(srv.port, "/live/stuck", rid="req-stuck", rcvbuf=4096)
            stuck.take(2)
            for _ in range(sent - 26):
                post(srv.port, "/tell/stuck", b"y" * 20000)
            lines("care/a client with something waiting is still held", post(srv.port, "/tell/stuck", b"y"), "1")
            time.sleep(32)
            lines("care/a client that took nothing for 30 s is dropped", post(srv.port, "/tell/stuck", b"x"), "0")
        finally:
            code, out, err = srv.stop()
        lines("care/and logged as not_reading", [r["end"] for r in records(err, "stream_ended") if r.get("request_id") == "req-stuck"], ["not_reading"])


def group_hostile(d):
    rng = random.Random(70)
    srv = app(d, workers=2)
    try:
        rounds = 30 if QUICK else 300
        for i in range(rounds):
            kind = rng.randrange(6)
            s = socket.create_connection(("127.0.0.1", srv.port), timeout=10)
            if kind == 0:  # leaves before the head
                s.sendall(b"GET /live/a HTTP/1.1\r\nHost: x\r\n\r\n")
            elif kind == 1:  # leaves with a reset mid-stream
                s.sendall(b"GET /live/a HTTP/1.1\r\nHost: x\r\n\r\n")
                s.recv(10)
                s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, b"\x01\x00\x00\x00\x00\x00\x00\x00")
            elif kind == 2:  # bytes after the request
                s.sendall(b"GET /live/a HTTP/1.1\r\nHost: x\r\n\r\n" + bytes(rng.randrange(256) for _ in range(rng.randrange(1, 50))))
            elif kind == 3:  # sends bytes once held
                s.sendall(b"GET /live/a HTTP/1.1\r\nHost: x\r\n\r\n")
                s.recv(10)
                try:
                    s.sendall(b"junk" * rng.randrange(1, 1000))
                except OSError:
                    pass
            elif kind == 4:  # topics at and over the limits
                t = rng.choice(["", ",", "a" * 200, "a" * 201, ",".join(f"t{k}" for k in range(16)), ",".join(f"t{k}" for k in range(17)), "%0a", "a,a,a"])
                s.sendall(f"GET /live/{t} HTTP/1.1\r\nHost: x\r\n\r\n".encode())
                s.settimeout(2)
                try:
                    s.recv(100)
                except OSError:
                    pass
            else:  # half-closes
                s.sendall(b"GET /live/a HTTP/1.1\r\nHost: x\r\n\r\n")
                s.shutdown(socket.SHUT_WR)
            s.close()
            if i % 10 == 0:
                post(srv.port, "/tell/a", b"x" * rng.randrange(0, 5000))
        alive = get(srv.port, "/plain")
        time.sleep(1.0)
        lines("hostile/after every kind of client the server answers and holds none of them", (alive, post(srv.port, "/tell/a", b"x")), ("ok", "0"))
        lines("hostile/and the gauge is back at 0", gauge(srv.port), 0)
    finally:
        code, out, err = srv.stop()
    case("hostile/the server stops cleanly", code == 0, f"{code} {err[-400:]}")


TICKER = r"""import std.http;
import std.sse;
import std.time;
import std.web;

fn live(n: int, r: http.Request, vars: map[str, str]) -> result[http.Response] uses serve {
    let options = new sse.HeldOptions { headers: new list[http.Header], max_held: 0 };
    return ok(sse.subscribe(r, options, [vars["topic"]], new list[sse.StreamEvent]));
}

fn plain(n: int, r: http.Request, vars: map[str, str]) -> result[http.Response] {
    return ok(new http.Response { status: 200, headers: new list[http.Header], body: "ok" });
}

fn setup() -> result[int] {
    return ok(7);
}

fn tick(i: int) -> result[void] uses serve {
    let _ = try map_err(sse.publish("ticks", new sse.StreamEvent { name: "", data: str(i), id: "" }), sse.stream_error_text);
    return ok();
}

fn ticker(n: int) -> result[void] uses serve, clock, console {
    print("background with " + str(n));
    let mode = "{MODE}";
    let few = [1, 2, 3];
    for i in 1..1000000 {
        try tick(i);
        time.sleep({GAP});
        if i == 3 and mode == "fail" {
            return err("boom");
        }
        if i == 3 and mode == "return" {
            return ok();
        }
        if i == 3 and mode == "crash" {
            print(str(few[i]));
        }
    }
    return ok();
}

fn main() -> result[void] uses console, clock, log, random, serve("{P}") {
    let steps: list[web.Step[int, uses serve, log, clock, random]] = [web.request_ids(web.random_id), web.request_logs()];
    let app = new web.App[int, uses serve, log, clock, random] {
        routes: [web.on_request("GET", "/live/{topic}", live), web.on_request("GET", "/plain", plain)],
        steps: steps,
        errors: new list[web.ErrorStatus]
    };
    try {SERVE};
    return ok();
}
"""
WITH_BG = 'web.serve_app_background("{P}", 2, setup, app, ticker)'
WITHOUT_BG = 'web.serve_app("{P}", 2, setup, app)'


def ticker(d, mode="run", gap=50, background=True, extra=()):
    src = TICKER.replace("{SERVE}", WITH_BG if background else WITHOUT_BG).replace("{MODE}", mode).replace("{GAP}", str(gap))
    return VoServer(d, src, extra=extra)


def children(srv):
    """The server's child processes, oldest first (the workers, then the background process)."""
    out = subprocess.run(["ps", "--ppid", str(srv.p.pid), "-o", "pid=", "--sort=start_time"], capture_output=True, text=True).stdout.split()
    return [int(p) for p in out]


def numbers(stream):
    return [int(e[1]) for e in stream.events]


def group_background(d):
    srv = ticker(d)
    try:
        s = Stream(srv.port, "/live/ticks", rid="req-live")
        s.take(8, 10)
        got = numbers(s)
        case("background/a stream on its topic gets the numbers in order", len(got) >= 8 and got == list(range(got[0], got[0] + len(got))), str(got))
        lines("background/ordinary requests are answered meanwhile", [get(srv.port, "/plain") for _ in range(5)], ["ok"] * 5)
        kids = children(srv)
        lines("background/two workers and one background process", len(kids), 3)
        os.kill(kids[-1], signal.SIGKILL)
        t = time.time()
        seen = len(s.events)
        while 1 not in numbers(s)[seen:] and time.time() - t < 5 * SLOW:  # (what it sent before the kill comes first)
            s.take(len(s.events) + 1, 1)
        again = numbers(s)[seen:]
        case("background/killed: it is started again within 2 s, counting from 1", 1 in again and time.time() - t < 2.5 * SLOW, f"{again} after {time.time() - t:.1f} s")
        lines("background/and the workers were not touched", children(srv)[:2], kids[:2])
        s.close()
    finally:
        t = time.time()
        code, out, err = srv.stop()
        took = time.time() - t
    case("background/the stop does not wait for the function", code == 0 and took < 2 * SLOW, f"{code} {took:.1f} s {err[-300:]}")
    lines("background/it ran in one process at a time, with its own setup's result", out.count("background with 7"), 2)
    lines("background/the kill is logged", [r["error"] for r in records(err, "background_ended")], ["the background process ended"])
    lines("background/the subscribing request is logged with end held", [r.get("end") for r in records(err, "request") if r.get("route") == "/live/{topic}"], ["held"])
    lines("background/and the stream's own record carries that request's id", [r["request_id"] for r in records(err, "stream_ended")], ["req-live"])

    for mode, want in (("fail", "boom"), ("return", ""), ("crash", "R0003")):
        srv = ticker(d, mode=mode, gap=20)
        try:
            answers = []
            end = time.time() + (2.5 if QUICK else 8)
            while time.time() < end:
                answers.append(get(srv.port, "/plain"))
                time.sleep(0.05)
        finally:
            code, out, err = srv.stop()
        ended = records(err, "background_ended")
        pauses = [r["again_s"] for r in ended]
        case(f"background/{mode}: a record per run with the error", len(ended) >= 2 and all(r["error"].startswith(want) and (want or r["error"] == "") for r in ended), str(ended)[:300])
        case(f"background/{mode}: the pause doubles from 1 s", pauses == [1, 2, 4, 8][:len(pauses)], str(pauses))
        lines(f"background/{mode}: level warn for an error, info for a return", {r["level"] for r in ended}, {"info" if mode == "return" else "warn"})
        case(f"background/{mode}: every ordinary request was answered", answers and set(answers) == {"ok"} and code == 0, f"{len(answers)} {set(answers)} {code}")

    srv = ticker(d, background=False)
    try:
        lines("background/a server without one has only its workers", (len(children(srv)), get(srv.port, "/plain")), (2, "ok"))
    finally:
        srv.stop()


def same_replay(d, srv, client, name):
    try:
        client(srv.port)
    finally:
        code, out, err = srv.stop()
    rcode, rout, rerr = ev.vo(d, ["replay", "server.vo.rec"])
    same = code == rcode and sorted(out.splitlines()) == sorted(rout)
    if not same:
        print(f"  differs: {name}: {(code, out[-300:])} vs {(rcode, rout[-10:])} {rerr[-300:]}")
    return same


def replay_client(rng):
    def run(port):
        streams = []
        for _ in range(rng.randrange(2, 8)):
            streams.append(Stream(port, "/live/" + rng.choice(["a", "b", "a,b"])))
            time.sleep(rng.random() * 0.02)
            if rng.random() < 0.5:
                post(port, "/tell/" + rng.choice(["a", "b", "c"]), b"x" * rng.randrange(0, 50))
        post(port, "/burst/a/5", b"e")
        get(port, "/plain")
        for s in streams:
            s.take(2, 2)
            s.close()
    return run


def group_replay(d):
    rng = random.Random(7)
    n = 3 if QUICK else 100
    ok = 0
    for i in range(n):
        single = i % 3 == 2
        sub = os.path.join(d, f"r{i}")
        os.mkdir(sub)
        if i % 3 == 1:
            srv = ticker(sub, gap=30, extra=["--record", "server.vo.rec"])
            client = lambda port: (Stream(port, "/live/ticks").take(3, 5), get(port, "/plain"))  # noqa: E731
        else:
            srv = app(sub, workers=2, max_held=3, single=single, extra=["--record", "server.vo.rec"])
            client = replay_client(rng)
        ok += same_replay(sub, srv, client, f"recording {i}")
    lines(f"replay/{n} recordings of servers that hold streams replay to their run's output", ok, n)


def pump(streams, done, timeout, raw=False):
    """Reads every stream as bytes arrive until done() or the time passes. raw: events are only counted
    (st.count, by their empty lines), for measurements the parsing would slow down."""
    import selectors
    sel = selectors.DefaultSelector()
    for st in streams:
        st.s.setblocking(False)
        sel.register(st.s, selectors.EVENT_READ, st)
    end = time.time() + timeout
    while not done() and time.time() < end:
        for key, _ in sel.select(0.05):
            st = key.data
            try:
                got = st.s.recv(1 << 18)
            except BlockingIOError:
                continue
            except OSError:
                got = b""
            if not got:
                st.closed = True
                sel.unregister(st.s)
                continue
            if raw:
                st.count += (st.tail + got).count(b"\n\n")
                st.tail = got[-1:]
                continue
            st.buf += got
            st.parse()
    sel.close()


def many(port, n, path):
    out = []
    for i in range(n):
        out.append(Stream(port, path(i) if callable(path) else path, read=False))
    for st in out:
        st.read_head()
    return out


def rss_kib(pid):
    for line in open(f"/proc/{pid}/status"):
        if line.startswith("VmRSS:"):
            return int(line.split()[1])
    return 0


def plain_rate(port, seconds=1.0):
    """Requests a second on one kept connection."""
    s = socket.create_connection(("127.0.0.1", port), timeout=10)
    n, end = 0, time.time() + seconds
    while time.time() < end:
        s.sendall(b"GET /plain HTTP/1.1\r\nHost: x\r\n\r\n")
        data = b""
        while not data.endswith(b"ok"):
            data += s.recv(4096)
        n += 1
    s.close()
    return n / seconds


def group_speed(d):
    import resource
    soft, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
    resource.setrlimit(resource.RLIMIT_NOFILE, (min(hard, 65536), hard))
    N = 1000
    # SC-001, SC-002, SC-003, SC-006
    srv = app(d, workers=2)
    server_pid = srv.p.pid
    try:
        plain_rate(srv.port, 0.3)
        before = rss_kib(server_pid)
        streams = many(srv.port, N, "/live/all")
        pump(streams, lambda: all(len(x.events) >= 2 for x in streams), 10)
        lines(f"speed/{N} streams held by a server with 2 workers", sum(x.status == 200 for x in streams), N)
        grew = rss_kib(server_pid) - before
        case(f"speed/SC-003: at most 16 KiB of memory per idle stream", grew <= 16 * N, f"{grew} KiB for {N}")
        print(f"  SC-003: {grew} KiB more for {N} streams ({grew * 1024 // N} bytes each)")
        t = time.time()
        told = post(srv.port, "/tell/all", b"now")
        pump(streams, lambda: all(len(x.events) >= 3 for x in streams), 5)
        took = time.time() - t
        case("speed/SC-001: one publish reaches all of them within 1 s", told == str(N) and all(len(x.events) == 3 for x in streams) and took < 1.0, f"{told} {took:.3f} s")
        print(f"  SC-001: {took * 1000:.0f} ms")
        with_streams = []
        for _ in range(9):
            with_streams.append(plain_rate(srv.port, 0.5))
    finally:
        t = time.time()
        code, out, err = srv.stop()
        stop_with = time.time() - t
    for x in streams:
        x.close()
    srv = app(d, workers=2)
    try:
        plain_rate(srv.port, 0.3)
        without = [plain_rate(srv.port, 0.5) for _ in range(9)]
    finally:
        t = time.time()
        srv.stop()
        stop_without = time.time() - t
    ratio = sorted(with_streams)[4] / sorted(without)[4]
    case("speed/SC-002: ordinary throughput with 1,000 idle streams is at least 95% of with none", ratio >= 0.95, f"{ratio:.3f}")
    print(f"  SC-002: {sorted(with_streams)[4]:.0f} requests/s with {N} held, {sorted(without)[4]:.0f} with none ({ratio * 100:.0f}%)")
    case("speed/SC-006: the stop takes less than 1 s more with 1,000 held", code == 0 and stop_with - stop_without < 1.0, f"{stop_with:.2f} s against {stop_without:.2f} s")
    print(f"  SC-006: {stop_with:.2f} s with {N} held, {stop_without:.2f} s with none")

    # SC-004: 4 publishers, 100 streams over 10 topics, 100,000 events
    srv = app(d, workers=4)
    try:
        streams = many(srv.port, 100, lambda i: f"/live/t{i % 10}")
        per = 2500

        def publisher(k):
            for j in range(10):
                post(srv.port, f"/burst/t{j}/{per}", f"p{k}-".encode())

        threads = [threading.Thread(target=publisher, args=(k,)) for k in range(4)]
        t = time.time()
        for th in threads:
            th.start()
        pump(streams, lambda: all(len(x.events) >= 2 + 4 * per for x in streams), 300)
        for th in threads:
            th.join()
        took = time.time() - t
        ok = True
        for x in streams:
            data = [e[1] for e in x.events[2:]]
            for k in range(4):
                if [v for v in data if v.startswith(f"p{k}-")] != [f"p{k}-{i + 1}" for i in range(per)]:
                    ok = False
            ok = ok and len(data) == 4 * per
        case("speed/SC-004: 100,000 events from 4 handlers: every stream exactly its topic's, per publisher in order", ok)
        print(f"  SC-004: {took:.1f} s for 100,000 publishes, 1,000,000 deliveries")
    finally:
        for x in streams:
            x.close()
        srv.stop()

    # SC-005: 10 of 100 never read
    srv = app(d, workers=2)
    try:
        readers = many(srv.port, 90, "/live/five")
        idle = many(srv.port, 10, "/live/five")
        n = 10000
        finished = []
        for x in readers:
            x.count = len(x.events)
        th = threading.Thread(target=lambda: (post(srv.port, f"/burst/five/{n}", b"x" * 600), finished.append(time.time())))
        th.start()
        pump(readers, lambda: all(x.count >= 2 + n for x in readers), 120, raw=True)
        last = time.time()
        th.join()
        lines("speed/SC-005: 90 readers beside 10 that never read got all 10,000 events", sum(x.count == 2 + n for x in readers), 90)
        case("speed/SC-005: the last within 1 s of the last publish", last - finished[0] < 1.0, f"{last - finished[0]:.2f} s")
        time.sleep(0.5)
        lines("speed/SC-005: the 10 were dropped", post(srv.port, "/tell/five", b"x"), "90")
    finally:
        for x in readers + idle:
            x.close()
        code, out, err = srv.stop()
    lines("speed/SC-005: and logged", len([r for r in records(err, "stream_ended") if r["end"] == "not_reading"]), 10)


GROUPS = {
    "hold": group_hold,
    "publish": group_publish,
    "single": group_single,
    "care": group_care,
    "hostile": group_hostile,
    "background": group_background,
    "replay": group_replay,
}
OUTSIDE = {"speed": group_speed}  # not in the default run: measurements for the results document


def main():
    args = sys.argv[1:]
    names = list(GROUPS)
    if "--group" in args:
        names = [a for i, a in enumerate(args) if i and args[i - 1] == "--group"]
    with tempfile.TemporaryDirectory() as d:
        for n in names:
            sub = os.path.join(d, n)
            os.mkdir(sub)
            (GROUPS.get(n) or OUTSIDE[n])(sub)
    print(f"held: {len(names)} groups, {ev.cases} cases, {len(ev.failures)} failures")
    return 1 if ev.failures else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(line_buffering=True)
    sys.exit(main())
