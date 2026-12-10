#!/usr/bin/env python3
"""Spec 071: WebSocket conversations the server holds (websocket.ws_hold, serve_held, the operations).

  held_ws.py                    every group but speed
  held_ws.py --quick            what `make test` runs (small numbers, no waits over a few seconds)
  held_ws.py --group NAME       one group: hold, rooms, care, hostile, background, replay, one, speed
  held_ws.py --demo             starts the chat program on a free port, prints the port, serves until Ctrl-C
  held_ws.py --say PORT PATH    a line client: lines from stdin are sent as text, messages are printed

Each group runs a vo server on a free port (VoServer of tests/events.py) whose program is kept in this
file, and talks to it with sockets (tests/ws_peer.py for the protocol).
"""
import json
import os
import signal
import subprocess
import random
import selectors
import socket
import struct
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import events as ev  # noqa: E402  VoServer, raw_get, case, lines, vo, SLOW
import ws_peer  # noqa: E402
from events import VoServer, raw_get, case, lines  # noqa: E402

QUICK = "--quick" in sys.argv
SLOW = ev.SLOW * (10 if os.environ.get("VO_GC_STRESS") else 1)  # qemu, or the collector at every allocation
ev.SLOW = SLOW  # (VoServer waits for the server to start by it)

CHAT = r"""import std.http;
import std.metrics;
import std.sse;
import std.time;
import std.websocket;

fn text(status: int, body: str) -> http.Response {
    return new http.Response { status: status, headers: new list[http.Header], body: body };
}

fn user_of(query: str) -> str {
    for part in split(query, "&") {
        if len(part) > 5 and slice(part, 0, 5) == "user=" {
            return slice(part, 5, len(part));
        }
    }
    return "";
}

fn hold(r: http.Request, topic: str) -> http.Response uses serve {
    let options = new websocket.HoldOptions { origins: new list[str], protocols: new list[str], max_message: {MM}, max_held: {MH} };
    return websocket.ws_hold(r, options, [topic], user_of(r.query), [websocket.Message.text("welcome")]);
}

fn echo(s: websocket.Socket[uses serve]) -> result[void] uses serve {
    while true {
        match websocket.receive_message(s, 0) {
            case ok(m) {
                match m {
                    case text(t) {
                        try map_err(websocket.send_text(s, t), websocket.ws_error_text);
                    }
                    case binary(b) {
                        try map_err(websocket.send_binary(s, b), websocket.ws_error_text);
                    }
                }
            }
            case err(_) {
                return ok();
            }
        }
    }
}

fn own(s: sse.EventStream[uses serve]) -> result[void] uses serve, clock {
    while true {
        try map_err(sse.keep_alive(s), sse.stream_error_text);
        time.sleep(100);
    }
}

fn handle(r: http.Request) -> http.Response uses serve, console, clock, log {
    let parts = split(r.path, "/");
    if len(parts) == 3 and parts[1] == "room" {
        let resp = hold(r, "room:" + parts[2]);
        print("hold " + str(resp.status));
        return resp;
    }
    if r.path == "/twice" {
        let _ = hold(r, "room:twice");
        let again = hold(r, "room:twice");
        print("twice " + str(again.status));
        return again;
    }
    if r.path == "/own" {
        let options = new websocket.AcceptOptions { origins: new list[str], protocols: new list[str], max_message: 0, max_open: 1 };
        return websocket.ws_accept(r, options, echo);
    }
    if r.path == "/live" {
        return sse.subscribe(r, new sse.HeldOptions { headers: new list[http.Header], max_held: 0 }, ["live"], new list[sse.StreamEvent]);
    }
    if r.path == "/stream" {
        return sse.serve_events(r, new sse.StreamOptions { headers: new list[http.Header], max_open: 1 }, own);
    }
    if r.path == "/metrics" {
        return text(200, metrics.metrics_text(new list[metrics.Metric]));
    }
    return text(200, "ok");
}

fn said(t: str) -> websocket.Message {
    return websocket.Message.text(t);
}

fn shown(r: result[void, websocket.HeldError]) -> str {
    match r {
        case ok() {
            return "ok";
        }
        case err(e) {
            return websocket.held_error_text(e);
        }
    }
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

fn ending_text(e: websocket.Ending) -> str {
    match e {
        case closed(c) {
            return "closed " + str(c.code);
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

fn command(c: websocket.HeldConversation, t: str) -> result[void] uses serve, console, clock {
    let sp = find(t, " ");
    var word = t;
    var rest = "";
    if sp >= 0 {
        set word = slice(t, 0, sp);
        set rest = slice(t, sp + 1, len(t));
    }
    if word == "echo" {
        return map_err(websocket.send_to(c.id, said(rest)), websocket.held_error_text);
    }
    if word == "all" or word == "others" {
        for topic in c.topics {
            var n = 0;
            if word == "all" {
                set n = try map_err(websocket.publish_held(topic, said(rest)), websocket.held_error_text);
            } else {
                set n = try map_err(websocket.publish_held_except(topic, said(c.text + ": " + rest), c.id), websocket.held_error_text);
            }
            print("count " + str(n));
        }
        return ok();
    }
    if word == "burst" {
        for i in 1..number(rest) + 1 {
            for topic in c.topics {
                let _ = try map_err(websocket.publish_held(topic, said("e" + str(i))), websocket.held_error_text);
            }
        }
        return ok();
    }
    if word == "join" {
        print("join " + shown(websocket.join_topic(c.id, rest)));
        return ok();
    }
    if word == "leave" {
        print("leave " + shown(websocket.leave_topic(c.id, rest)));
        return ok();
    }
    if word == "to" {
        let at = find(rest, " ");
        let id = new websocket.HeldId { value: number(slice(rest, 0, at)) };
        print("to " + shown(websocket.send_to(id, said(slice(rest, at + 1, len(rest))))));
        return ok();
    }
    if word == "close" {
        let at = find(rest, " ");
        return map_err(websocket.close_held(c.id, number(slice(rest, 0, at)), slice(rest, at + 1, len(rest))), websocket.held_error_text);
    }
    if word == "fat" {
        var big = "";
        for _ in 0..1000 {
            set big = big + "0123456789";
        }
        for i in 1..number(rest) + 1 {
            for topic in c.topics {
                let _ = try map_err(websocket.publish_held(topic, said(str(i) + " " + big)), websocket.held_error_text);
            }
        }
        return ok();
    }
    if word == "tryclose" {
        let at = find(rest, " ");
        print("tryclose " + shown(websocket.close_held(new websocket.HeldId { value: 999999 }, number(slice(rest, 0, at)), slice(rest, at + 1, len(rest)))));
        return ok();
    }
    if word == "trysend" {
        var body = "x";
        while len(body) * 2 <= number(rest) {
            set body = body + body;
        }
        while len(body) < number(rest) {
            set body = body + "x";
        }
        print("trysend " + str(len(body)) + " " + shown(websocket.send_to(new websocket.HeldId { value: 999999 }, said(body))));
        return ok();
    }
    if word == "whoami" {
        return map_err(websocket.send_to(c.id, said("id " + str(c.id.value))), websocket.held_error_text);
    }
    if word == "pull" {
        let w = split(rest, " ");
        let id = new websocket.HeldId { value: number(w[0]) };
        let joined = shown(websocket.join_topic(id, w[2]));
        print("pull " + shown(websocket.leave_topic(id, w[1])) + " " + joined);
        return ok();
    }
    if word == "fail" {
        return err("asked to fail");
    }
    if word == "crash" {
        let zero = len(c.text) - len(c.text);
        print(str(1 / zero));
    }
    if word == "sleep" {
        time.sleep(number(rest));
    }
    return ok();
}

fn on_message(n: int, c: websocket.HeldConversation, m: websocket.Incoming) -> result[void] uses serve, console, clock {
    match m {
        case text(t) {
            print("got " + str(c.id.value) + " " + join(c.topics, ",") + " " + c.text + " " + t);
            return command(c, t);
        }
        case binary(b) {
            print("got " + str(c.id.value) + " binary " + str(len(b)));
            return map_err(websocket.send_to(c.id, websocket.Message.binary(b)), websocket.held_error_text);
        }
        case ended(e) {
            print("ended " + str(c.id.value) + " " + ending_text(e));
            for topic in c.topics {
                let _ = try map_err(websocket.publish_held(topic, said("left " + c.text)), websocket.held_error_text);
            }
            return ok();
        }
    }
}

fn setup() -> result[int] {
    return ok(0);
}

fn main() -> result[void] uses console, clock, log, serve("{P}") {
    try websocket.serve_held("{P}", {W}, setup, fn(n, r) => handle(r), on_message);
    return ok();
}
"""


TICKER = r"""import std.http;
import std.time;
import std.websocket;

fn handle(r: http.Request) -> http.Response uses serve {
    if r.path == "/tick" {
        let options = new websocket.HoldOptions { origins: new list[str], protocols: new list[str], max_message: 0, max_held: 0 };
        return websocket.ws_hold(r, options, ["tick"], "", new list[websocket.Message]);
    }
    return new http.Response { status: 200, headers: new list[http.Header], body: "ok" };
}

fn on_message(n: int, c: websocket.HeldConversation, m: websocket.Incoming) -> result[void] uses serve {
    match m {
        case text(t) {
            let _ = try map_err(websocket.publish_held("tick", websocket.Message.text("m" + t)), websocket.held_error_text);
        }
        case binary(_) {
        }
        case ended(_) {
        }
    }
    return ok();
}

fn tick(n: int) -> result[void] uses serve, clock, console {
    match websocket.send_to(new websocket.HeldId { value: 999999 }, websocket.Message.text("x")) {
        case ok() {
            print("bg to ok");
        }
        case err(e) {
            print("bg to " + websocket.held_error_text(e));
        }
    }
    var k = 1;
    while true {
        let _ = try map_err(websocket.publish_held("tick", websocket.Message.text(str(k))), websocket.held_error_text);
        set k = k + 1;
        time.sleep(100);
    }
}

fn setup() -> result[int] {
    return ok(0);
}

fn main() -> result[void] uses console, clock, serve("{P}") {
    try websocket.serve_held_background("{P}", 2, setup, fn(n, r) => handle(r), on_message, tick);
    return ok();
}
"""


def chat(d, workers=2, max_held=0, max_message=0, extra=()):
    src = CHAT.replace("{W}", str(workers)).replace("{MH}", str(max_held)).replace("{MM}", str(max_message))
    srv = VoServer(d, src, extra=extra)
    if srv.p.poll() is not None:  # it ended at once: say why
        print(f"  the server ended at start ({srv.p.returncode}): {open(srv.err_path).read()[-1500:]}")
    return srv


class Client:
    """One WebSocket client: .status after the handshake; messages as (opcode, payload)."""

    def __init__(self, port, path, timeout=10):
        self.status, self.head, self.conn = ws_peer.client_connect(port, path)
        self.closed, self.close_code = False, None
        if self.conn:
            self.conn.sock.settimeout(timeout)

    def send_text(self, s):
        self.conn.send(1, s.encode())

    def send_binary(self, b):
        self.conn.send(2, b)

    def read(self, timeout=10):
        """The next text or binary message as (opcode, payload); pings are answered; None at a close or
        when the time passes (then .closed / .close_code tell which)."""
        end = time.time() + timeout * SLOW  # (one deadline: the server's 25 s pings must not restart it)
        parts, op = [], 0
        while True:
            if end <= time.time():
                return None
            self.conn.sock.settimeout(end - time.time())
            try:
                fin, opcode, payload, _ = self.conn.read()
            except (socket.timeout, TimeoutError):
                return None
            except (OSError, EOFError):
                self.closed = True
                return None
            if opcode == 9:
                self.conn.send(10, payload)
                continue
            if opcode == 10:
                continue
            if opcode == 8:
                self.closed = True
                self.close_code = struct.unpack(">H", payload[:2])[0] if len(payload) >= 2 else 1005
                return None
            if opcode:
                op = opcode
            parts.append(payload)
            if fin:
                return op, b"".join(parts)

    def to_close(self, timeout=10):
        """Reads past any messages until the conversation ends (a notice, such as another client's
        "left", may come before the close); .close_code then says how."""
        while self.read(timeout) is not None:
            pass
        return self.close_code

    def texts(self, n, timeout=10):
        """Up to n text messages (fewer if the time passes or the conversation ends)."""
        out, end = [], time.time() + timeout * SLOW
        while len(out) < n and time.time() < end:
            m = self.read(max(0.05, end - time.time()) / SLOW)  # (read scales its wait by SLOW itself)
            if m is None:
                break
            out.append(m[1].decode() if m[0] == 1 else m[1])
        return out

    def quiet(self, seconds=0.3):
        """Messages arriving within seconds."""
        out, end = [], time.time() + seconds
        while time.time() < end:
            m = self.read(max(0.02, end - time.time()) / SLOW)
            if m is None:
                break
            out.append(m[1].decode() if m[0] == 1 else m[1])
        return out

    def close(self, code=1000):
        try:
            if self.conn and not self.closed:
                self.conn.send(8, struct.pack(">H", code))
            self.conn.sock.close()
        except (OSError, AttributeError):
            pass


def get(port, path):
    head, rest, _ = raw_get(port, path)
    return rest.decode()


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


def raise_files():
    import resource
    soft, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
    resource.setrlimit(resource.RLIMIT_NOFILE, (min(hard, 65536), hard))


def until(c, want, timeout):
    """Reads c's messages until one is `want` (True), or the time passes or it ends (False)."""
    end = time.time() + timeout * SLOW
    while time.time() < end:
        got = c.texts(1, max(0.05, end - time.time()) / SLOW)
        if not got:
            return False
        if got[0] == want:
            return True
    return False


def clients(port, n, path):
    out = [Client(port, path) for _ in range(n)]
    for c in out:
        c.texts(1)  # the first message
    return out


def close_all(cs):
    for c in cs:
        c.close()


def parallel(f, n):
    results = [None] * n

    def run(k):
        results[k] = f(k)

    ths = [threading.Thread(target=run, args=(k,)) for k in range(n)]
    for t in ths:
        t.start()
    for t in ths:
        t.join()
    return results


def bytes_after(port, path):
    """The status line answered to a handshake request followed by more bytes."""
    s = socket.create_connection(("127.0.0.1", port), timeout=10)
    key = "dGhlIHNhbXBsZSBub25jZQ=="
    req = f"GET {path} HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n"
    s.sendall(req.encode() + b"GET /health HTTP/1.1\r\nHost: x\r\n\r\n")
    data = b""
    try:
        while b"\r\n" not in data:
            got = s.recv(4096)
            if not got:
                break
            data += got
    except OSError:
        pass
    s.close()
    return data.split(b"\r\n")[0]


def group_hold(d):
    """Story 1, scenarios 1, 2, 7 in small; the refusals of a hold."""
    srv = chat(d, workers=2)
    cs = []
    try:
        a = Client(srv.port, "/room/a?user=ann")
        cs.append(a)
        lines("hold/the handshake is answered and the first message arrives", (a.status, a.texts(1)), (101, ["welcome"]))
        cs += clients(srv.port, 19, "/room/a?user=x")
        health = parallel(lambda k: get(srv.port, "/health"), 10)
        lines("hold/2 workers and 20 held conversations: 10 requests at once are answered", health, ["ok"] * 10)
        a.send_text("echo hi")
        lines("hold/a message runs the message function", a.texts(1), ["hi"])
        a.send_binary(b"\x00\x01\xff")
        m = a.read()
        lines("hold/a binary message too", m, (2, b"\x00\x01\xff"))
        t = Client(srv.port, "/twice")
        cs.append(t)
        lines("hold/a request held twice is held once", (t.status, t.texts(1)), (101, ["welcome"]))
        lines("hold/bytes after the handshake request: 400", bytes_after(srv.port, "/room/a"), b"HTTP/1.1 400 Bad Request")
        lines("hold/and the server still answers", get(srv.port, "/health"), "ok")
    finally:
        close_all(cs)
        code, out, err = srv.stop()
    case("hold/the server stops cleanly", code == 0, f"{code} {err[-400:]}")
    case("hold/the handler got 101 for each hold", out.count("hold 101") >= 20, out[-300:])
    case("hold/the second hold of a request had no connection", "twice 500" in out, out[-300:])
    case("hold/the message function saw the conversation's id, topics and text", "got 1 room:a ann echo hi" in out, out[-600:])
    case("hold/and the binary message", "got 1 binary 3" in out, out[-600:])


def group_rooms(d):
    """Story 1, scenarios 3 to 6 and the independent test; story 2 (added with US2)."""
    raise_files()
    srv = chat(d, workers=2)
    cs = []
    try:
        a = Client(srv.port, "/room/a?user=ann")
        b = Client(srv.port, "/room/a?user=bo")
        c = Client(srv.port, "/room/b?user=cy")
        cs += [a, b, c]
        for x in cs:
            x.texts(1)
        n = 100 if QUICK else 1000
        other = []

        def interleave():
            for k in range(50):
                c.send_text(f"echo c{k}")
            other.extend(c.texts(50, 20))

        th = threading.Thread(target=interleave)
        th.start()
        for k in range(n):
            a.send_text(f"echo {k}")
        got = a.texts(n, 30)
        th.join()
        lines(f"rooms/{n} messages of one client are handled in order, none twice, none missing", got, [str(k) for k in range(n)])
        lines("rooms/another client's messages are handled meanwhile", other, [f"c{k}" for k in range(50)])
        a.send_text("all one")
        lines("rooms/a publish reaches every conversation on the topic once", (a.texts(1), b.texts(1)), (["one"], ["one"]))
        lines("rooms/and none on another topic", c.quiet(0.3), [])
        a.send_text("others two")
        lines("rooms/leaving the sender out", (b.texts(1), a.quiet(0.3)), (["ann: two"], []))
        b.send_text("all three")
        b.send_text("echo four")
        lines("rooms/an answer to the sender comes after what was published to it before", b.texts(2), ["three", "four"])
        a.texts(1)
        k = 50 if QUICK else 500
        many = clients(srv.port, k, "/room/big?user=m")
        cs += many
        many[0].send_text("all go")
        lines(f"rooms/{k} conversations on one topic: one message reaches each once", [m.texts(1, 10) for m in many], [["go"]] * k)
        lines("rooms/and the server answers requests meanwhile", get(srv.port, "/health"), "ok")
    finally:
        close_all(cs)
        code, out, err = srv.stop()
    case("rooms/the server stops cleanly", code == 0, f"{code} {err[-400:]}")
    case("rooms/the publisher was told the counts", "count 2" in out and "count 1" in out and f"count {k}" in out, out[-400:])
    rooms_story_two(os.path.join(d, "two"))
    rooms_ids(os.path.join(d, "ids"))


def id_of(c):
    c.send_text("whoami")
    for _ in range(10):  # (a notice published before the answer, such as "left dave", is passed over)
        got = c.texts(1)
        if not got:
            return None
        if got[0].startswith("id "):
            return int(got[0].split()[1])
    return None


def ended_lines(out, cid):
    return [l for l in out.splitlines() if l.startswith(f"ended {cid} ")]


def rooms_story_two(d):
    os.makedirs(d)
    srv = chat(d, workers=2)
    cs = []
    try:
        ann, bo, cy = Client(srv.port, "/room/lobby?user=ann"), Client(srv.port, "/room/lobby?user=bo"), Client(srv.port, "/room/lobby?user=cy")
        cs += [ann, bo, cy]
        for x in cs:
            x.texts(1)
        ia, ib, ic = id_of(ann), id_of(bo), id_of(cy)
        case("rooms/ids are distinct", len({ia, ib, ic}) == 3 and None not in (ia, ib, ic), str((ia, ib, ic)))
        ann.send_text(f"pull {ia} room:lobby match:1")
        ann.send_text(f"pull {ib} room:lobby match:1")
        ann.send_text("echo moved")
        lines("rooms/a message function moves two conversations", ann.texts(1), ["moved"])
        cy.send_text("all in the lobby")
        lines("rooms/publishes to the old topic no longer reach them", (cy.texts(1), ann.quiet(0.3), bo.quiet(0.2)), (["in the lobby"], [], []))
        ann.send_text("all in the match")
        lines("rooms/publishes to the new topic do", (ann.texts(1), bo.texts(1), cy.quiet(0.2)), (["in the match"], ["in the match"], []))
        bo.conn.sock.close()  # no close frame: the connection drops
        lines("rooms/the other side is told by the program when one drops", ann.texts(1, 10), ["left bo"])
        ann.send_text(f"to {ic} psst")
        lines("rooms/send_to reaches only its conversation", (cy.texts(1), ann.quiet(0.2)), (["psst"], []))
        ann.send_text(f"to {ib} too late")
        ann.send_text("echo sync")
        ann.texts(1)
        cy.send_text("echo a")
        cy.send_text("echo b")
        cy.texts(2)
        cy.close(1000)
        dave = Client(srv.port, "/room/x?user=dave")
        cs.append(dave)
        dave.texts(1)
        idd = id_of(dave)
        dave.send_text("close 4000 bye")
        dave.to_close(5)
        lines("rooms/close_held: the client gets the code", dave.close_code, 4000)
        eve = Client(srv.port, "/room/x?user=eve")
        cs.append(eve)
        eve.texts(1)
        ie = id_of(eve)
        eve.send_text("fail")
        eve.to_close(5)
        lines("rooms/a failing message function closes with 1011", eve.close_code, 1011)
        fay = Client(srv.port, "/room/x?user=fay")
        cs.append(fay)
        fay.texts(1)
        ifay = id_of(fay)
        fay.send_text("crash")
        fay.to_close(5)
        lines("rooms/so does a runtime error", fay.close_code, 1011)
        ann.send_text(f"to {idd} x")
        ann.send_text("echo still here")
        lines("rooms/other conversations go on", ann.texts(1), ["still here"])
        time.sleep(0.5)
    finally:
        close_all(cs)
        code, out, err = srv.stop()
    case("rooms/two: the server stops cleanly", code == 0, f"{code} {err[-400:]}")
    lines("rooms/the dropped conversation ended once, client_gone", ended_lines(out, ib), [f"ended {ib} client_gone"])
    case("rooms/send_to an ended id is gone", "to not held (the conversation ended)" in out, out[-600:])
    mine = [l for l in out.splitlines() if l.startswith(f"got {ic} ") or l.startswith(f"ended {ic} ")]
    lines("rooms/an end comes after the conversation's last message, and once", mine[-3:], [f"got {ic} room:lobby cy echo a", f"got {ic} room:lobby cy echo b", f"ended {ic} closed 1000"])
    lines("rooms/close_held ends it as closed_by_server", ended_lines(out, idd), [f"ended {idd} closed_by_server"])
    lines("rooms/a failure ends it as closed_by_server", (ended_lines(out, ie), ended_lines(out, ifay)), ([f"ended {ie} closed_by_server"], [f"ended {ifay} closed_by_server"]))
    case("rooms/the failures are logged", len(records(err, "held_failed")) >= 2, err[-600:])
    ends = {r["id"]: r for r in records(err, "held_ended")}
    case("rooms/every conversation has one held_ended record with its fields", all(i in ends for i in (ia, ib, ic, idd, ie, ifay)) and all(k in ends[ib] for k in ("request_id", "id", "ms", "received", "sent", "end", "code")), str(list(ends))[:300])


def rooms_ids(d):
    os.makedirs(d)
    srv = chat(d, workers=2, max_held=1)
    ids = []
    try:
        for _ in range(10 if QUICK else 200):
            c = Client(srv.port, "/room/one?user=u")
            c.texts(1)
            ids.append(id_of(c))
            c.close(1000)
            for _ in range(50):  # the row is free once its end was delivered
                if get(srv.port, "/health") == "ok":
                    break
            time.sleep(0.05)
    finally:
        code, out, err = srv.stop()
    case("rooms/with max_held 1 the row is reused and every id is new", None not in ids and len(set(ids)) == len(ids), str(ids[:20]))


def hostile_frames(d):
    srv = chat(d, workers=2)
    table = ws_peer.hostile(True)
    try:
        for name, raw, word, code in table:
            c = Client(srv.port, "/room/h?user=h")
            if not c.conn:
                case(f"hostile/{name}: handshake", False, str(c.status))
                continue
            c.texts(1)
            try:
                c.conn.raw(raw)
            except OSError:
                pass
            seen = c.conn.messages()
            closes = [p for op, p, _ in seen if op == 8]
            got = struct.unpack(">H", closes[0][:2])[0] if closes and len(closes[0]) >= 2 else None
            case(f"hostile/{name}: closed with {code}", got == code, f"got {got}")
            c.close()
        for name, raw, want in ws_peer.good(True):
            c = Client(srv.port, "/room/g?user=g")
            c.texts(1)
            c.conn.raw(raw)
            if name.startswith("close"):  # the conversation ends: the close is answered
                seen = c.conn.messages()
                case(f"hostile/good: {name}: the close is answered", any(op == 8 for op, _, _ in seen), str(seen)[:200])
            else:
                c.send_text("echo done")
                got, end = [], time.time() + 5 * SLOW
                while not got and time.time() < end:  # (binary messages are echoed first)
                    got = [m for m in c.texts(1, max(0.05, end - time.time()) / SLOW) if m == "done"]
                case(f"hostile/good: {name}: the conversation goes on", got == ["done"], str(got))
            c.close()
        lines("hostile/the server still answers", get(srv.port, "/health"), "ok")
    finally:
        code, out, err = srv.stop()
    case("hostile/the server stops cleanly", code == 0, f"{code} {err[-400:]}")


def hostile_programs(d):
    os.makedirs(d)
    srv = chat(d, workers=2)
    cs = []
    try:
        p = Client(srv.port, "/room/p?user=p")
        cs.append(p)
        p.texts(1)
        ip = id_of(p)
        q = Client(srv.port, "/room/q?user=q")
        q.texts(1)
        iq = id_of(q)
        q.close(1000)
        time.sleep(0.3)
        cmds = [f"to 999999 x", f"to {iq} x", f"to {ip + 4096} x", "to 0 x", "to -5 x",
                "join " + "t" * 200, "join " + "t" * 201, "join ", "join a\rb", "join a\nb", "join a\u0000b"]
        cmds += [f"join j{k}" for k in range(16)]
        cmds += ["tryclose 999 r", "tryclose 1005 r", "tryclose 1015 r", "tryclose 4999 r", "tryclose 5000 r", "tryclose 1000 " + "r" * 124,
                 "trysend 1048576", "trysend 1048577"]
        for cmd in cmds:
            p.send_text(cmd.replace("\\r", "\r").replace("\\n", "\n").replace("\\u0000", "\0"))
        p.send_text("echo end")
        lines("hostile/programs: the conversation survives every bad call", p.texts(1, 30), ["end"])
        for k in range(3):
            f = Client(srv.port, "/room/f?user=f")
            cs.append(f)
            f.texts(1)
            f.send_text("fail")
            f.to_close(5)
            case(f"hostile/programs: a message function failing every time closes with 1011 ({k})", f.close_code == 1011, str(f.close_code))
        long_user = Client(srv.port, "/room/u?user=" + "u" * 1001)
        lines("hostile/programs: an identifying text over 1,000 bytes is refused", long_user.status, 500)
        ok_user = Client(srv.port, "/room/u?user=" + "u" * 1000)
        cs.append(ok_user)
        lines("hostile/programs: one of 1,000 bytes is held", ok_user.status, 101)
        lines("hostile/programs: the server still answers", get(srv.port, "/health"), "ok")
    finally:
        close_all(cs)
        code, out, err = srv.stop()
    case("hostile/programs: the server stops cleanly", code == 0, f"{code} {err[-400:]}")
    said_lines = [l for l in out.splitlines() if l.split(" ")[0] in ("to", "join", "tryclose", "trysend")]
    want = ["to not held (the conversation ended)"] * 5
    want += ["join ok", "join invalid: a topic is 1 to 200 bytes", "join invalid: a topic is 1 to 200 bytes"]
    want += ["join invalid: a line break or NUL in a topic"] * 3
    want += ["join ok"] * 14 + ["join invalid: a conversation has 1 to 16 topics"] * 2
    want += ["tryclose invalid: the code must be 1000 to 1003, 1007 to 1011 or 3000 to 4999"] * 3
    want += ["tryclose not held (the conversation ended)", "tryclose invalid: the code must be 1000 to 1003, 1007 to 1011 or 3000 to 4999",
             "tryclose invalid: the reason is longer than 123 bytes",
             "trysend 1048576 not held (the conversation ended)", "trysend 1048577 invalid: a message is at most 1 MiB"]
    lines("hostile/programs: every bad call gives the contract's error value", said_lines, want)


def group_hostile(d):
    hostile_frames(d)
    hostile_programs(os.path.join(d, "programs"))


def raw_client(port, path, rcvbuf):
    """A WebSocket client whose receive window is small and that never reads."""
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, rcvbuf)
    s.settimeout(10)
    s.connect(("127.0.0.1", port))
    key = "dGhlIHNhbXBsZSBub25jZQ=="
    s.sendall(f"GET {path} HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
    return s


def workers_of(srv):
    pids = subprocess.run(["pgrep", "-P", str(srv.p.pid)], capture_output=True, text=True).stdout.split()
    kids = []
    for p in pids:  # (bin/vo may be a wrapper: the workers are the children of the process that listens)
        kids += subprocess.run(["pgrep", "-P", p], capture_output=True, text=True).stdout.split()
    return [int(p) for p in (kids or pids)]


def rss_kib(pid):
    for line in open(f"/proc/{pid}/status"):
        if line.startswith("VmRSS:"):
            return int(line.split()[1])
    return 0


def server_pid(srv):
    kids = subprocess.run(["pgrep", "-P", str(srv.p.pid)], capture_output=True, text=True).stdout.split()
    for k in kids:  # the process that listens has the workers as children
        if subprocess.run(["pgrep", "-P", k], capture_output=True, text=True).stdout.split():
            return int(k)
    return srv.p.pid


def gauge(port):
    for line in get(port, "/metrics").splitlines():
        if line.startswith("http_conversations_open "):
            return int(float(line.split()[1]))
    return None


def group_care(d):
    raise_files()
    srv = chat(d, workers=2)
    cs = []
    try:
        readers = clients(srv.port, 4, "/room/flood?user=r")  # (more readers share this process's CPU and fall behind under load)
        cs += readers
        slow = raw_client(srv.port, "/room/flood?user=slow", 4096)
        time.sleep(0.3)
        n = 400  # (4 MiB per reader: more, and the test's own threads fall behind and are rightly dropped)
        readers[0].send_text(f"fat {n}")
        # (each reads all the time, as a client would; the slow client's "left" notice may come in between)
        got = parallel(lambda j: [t.split()[0] for t in readers[j].texts(n + 1, 60) if not t.startswith("left ")][:n], 4)
        lines("care/readers beside a client that takes nothing get every message, in order", got, [[str(i + 1) for i in range(n)]] * 4)
        time.sleep(0.5)
        readers[0].send_text("all after")
        lines("care/and that client is dropped (not_reading)", [until(r, "after", 5) for r in readers], [True] * 4)
        slow.close()
        # flooding: the server stops reading a client whose messages wait, and memory stays bounded
        flood = Client(srv.port, "/room/fl?user=flood")
        other = Client(srv.port, "/room/fl2?user=other")
        cs += [flood, other]
        flood.texts(1)
        other.texts(1)
        pid = server_pid(srv)
        before = rss_kib(pid)
        k = 2000 if QUICK else 10000
        flood.send_text("sleep 300")
        stop_flood = []

        def send_many():
            for j in range(k):
                flood.send_text(f"n{j}")
            stop_flood.append(1)

        th = threading.Thread(target=send_many)
        th.start()
        time.sleep(0.2)
        t = time.time()
        other.send_text("echo quick")
        lines("care/another client is answered while one floods", other.texts(1, 5), ["quick"])
        case("care/and quickly", time.time() - t < 0.5 * SLOW, f"{(time.time() - t) * 1000:.0f} ms")
        th.join(120)
        flood.send_text("echo flood done")
        lines("care/the flood is handled to its end", flood.texts(1, 120), ["flood done"])
        grew = rss_kib(pid) - before
        case("care/the server's memory stays bounded while a client floods", grew < 8192, f"{grew} KiB")
        # the gauge: one held stream and one conversation kept by a handler more
        g0 = gauge(srv.port)
        own = Client(srv.port, "/own")
        cs.append(own)
        live = socket.create_connection(("127.0.0.1", srv.port), timeout=10)
        live.sendall(b"GET /live HTTP/1.1\r\nHost: x\r\n\r\n")
        time.sleep(0.5 * SLOW)
        lines("care/the gauge counts held conversations, held streams and kept conversations", gauge(srv.port) - (g0 or 0), 2)
        live.close()
        # a worker killed while it handles a message
        victim = Client(srv.port, "/room/v?user=victim")
        keeper = Client(srv.port, "/room/k?user=keeper")  # (opened now: the readers above may have gone quiet too long under the stress build)
        cs += [victim, keeper]
        victim.texts(1)
        keeper.texts(1)
        victim.send_text("sleep 5000")
        time.sleep(0.5)
        for w in workers_of(srv):
            os.kill(w, signal.SIGKILL)
        victim.to_close(10)
        lines("care/a worker killed while handling a message: its conversation closes with 1011", victim.close_code, 1011)
        time.sleep(1.5)
        keeper.send_text("echo alive")
        lines("care/the other conversations go on with the new workers", keeper.texts(1, 10), ["alive"])
        if not QUICK:
            idle = Client(srv.port, "/room/idle?user=idle")
            cs.append(idle)
            idle.texts(1)
            idle.conn.sock.settimeout(30)
            fin, op, payload, _ = idle.conn.read()
            lines("care/an idle conversation is pinged within 26 s", op, 9)
            mute = raw_client(srv.port, "/room/mute?user=mute", 1 << 16)  # it answers no ping and sends nothing
            busy = Client(srv.port, "/room/busy?user=busy")  # it only reads (and answers pings) while messages keep coming
            cs.append(busy)
            busy.texts(1)
            talker = Client(srv.port, "/room/busy?user=talker")
            cs.append(talker)
            talker.texts(1)
            for second in range(65):
                talker.send_text(f"all b{second}")
                busy.texts(1, 2)
                talker.texts(1, 2)
                time.sleep(1)
            mute.close()
            talker.send_text("all still")
            lines("care/a client that only reads a busy conversation is not dropped as silent", busy.texts(1, 5), ["still"])
    finally:
        close_all(cs)
        code, out, err = srv.stop()
    case("care/the server stops cleanly", code == 0, f"{code} {err[-400:]}")
    ends = records(err, "held_ended")
    case("care/the slow client ended not_reading", any(r["end"] == "not_reading" for r in ends), str([r["end"] for r in ends])[:400])
    order = [l.split()[-1] for l in out.splitlines() if l.startswith("got ") and " flood n" in l]
    lines(f"care/all {k} flooded messages were delivered in order", order, [f"n{j}" for j in range(k)])
    case("care/the killed worker's conversation ended closed_by_server", any(r["end"] == "closed_by_server" for r in ends), str([r["end"] for r in ends])[:400])
    if not QUICK:
        case("care/the silent client ended client_gone", any(r["end"] == "client_gone" for r in ends), str([r["end"] for r in ends])[:400])
    care_limits(os.path.join(d, "limits"))
    care_paused(os.path.join(d, "paused"))
    care_memory(os.path.join(d, "memory"))


def cpu_ticks(pid):
    f = open(f"/proc/{pid}/stat").read().rsplit(")", 1)[1].split()
    return int(f[11]) + int(f[12])  # utime, stime


def paused(srv, path, first, then=(), n=80):
    """A client whose first message keeps a worker busy, and n more behind it: reading it pauses."""
    c = Client(srv.port, path)
    c.texts(1)
    for t in (first,) + tuple(then):
        c.send_text(t)
    for j in range(n):
        c.send_text(f"n{j}")
    return c


def care_paused(d):
    """A client not read while its messages wait (back-pressure)."""
    os.makedirs(d)
    srv = chat(d, workers=3)
    cs = []
    try:
        long_wait = None
        if not QUICK:  # paused longer than the 60 s of silence: the server is slow, not the client
            long_wait = paused(srv, "/room/pw?user=long", "sleep 9000", ["sleep 9000"] * 7)  # (a message has 10 s)
            cs.append(long_wait)
        # it half-closes while paused: no busy loop, and its messages are still handled, then its end
        half = paused(srv, "/room/ph?user=half", "sleep 2000")
        cs.append(half)
        time.sleep(0.3)
        half.conn.sock.shutdown(socket.SHUT_WR)
        pid = server_pid(srv)
        t0 = cpu_ticks(pid)
        time.sleep(1)
        used = cpu_ticks(pid) - t0  # (clock ticks, 100 a second)
        case("care/a client half-closing while paused does not make the server spin", used < 30 * SLOW, f"{used} ticks in 1 s")
        # close_held while paused: the client's close is read, and the socket closed at once
        shut = paused(srv, "/room/pc?user=shut", "sleep 1000", ["close 4000 bye"])
        cs.append(shut)
        shut.read(10 + 2)
        code = shut.close_code
        shut.conn.sock.settimeout(1)
        shut.conn.send(8, struct.pack(">H", 4000))
        t = time.time()
        try:
            while shut.conn.sock.recv(65536):
                pass
            gone = time.time() - t
        except (OSError, socket.timeout):
            gone = 99
        shut.closed = True
        case("care/close_held on a paused conversation: the closing exchange completes at once", code == 4000 and gone < 1 * SLOW, f"code {code}, closed after {gone:.2f} s")
        end = time.time() + 30 * SLOW  # the half-closed client's messages handled, and its end
        while time.time() < end and " client_gone" not in open(srv.out_path).read():
            time.sleep(0.1)
        if long_wait:
            long_wait.send_text("echo still here")
            case("care/a client paused for 65 s is not dropped as silent", until(long_wait, "still here", 90))
    finally:
        close_all(cs)
        code, out, err = srv.stop()
    case("care/paused: the server stops cleanly", code == 0, f"{code} {err[-400:]}")
    half_id = next((l.split()[1] for l in out.splitlines() if l.startswith("got ") and " half sleep" in l), None)
    got = [l.split()[-1] for l in out.splitlines() if l.startswith(f"got {half_id} ") and " half n" in l]
    lines("care/the half-closed client's messages are all handled, in order", got, [f"n{j}" for j in range(80)])
    lines("care/then it ends client_gone", ended_lines(out, half_id), [f"ended {half_id} client_gone"])


def care_memory(d):
    """What all clients' waiting messages hold is bounded by the memory limit, not only each client's."""
    os.makedirs(d)
    srv = chat(d, workers=2, extra=("--max-memory", "16"))
    cs = []
    big = "big " + "x" * (900 << 10)
    try:
        for k in range(8):
            c = Client(srv.port, f"/room/m{k}?user=m{k}")
            c.texts(1)
            cs.append(c)

        def send(c):
            c.send_text("sleep 1000")
            for _ in range(4):
                c.send_text(big)
            c.send_text("echo done")

        ths = [threading.Thread(target=send, args=(c,)) for c in cs]
        for th in ths:
            th.start()
        done = parallel(lambda j: until(cs[j], "done", 60), 8)
        for th in ths:
            th.join(60)
        lines("care/8 clients each send 3.6 MiB while the workers are busy (--max-memory 16): all are handled", done, [True] * 8)
    finally:
        close_all(cs)
        code, out, err = srv.stop()
    case("care/memory: the server stops cleanly (no R0006)", code == 0 and "R0006" not in err, f"{code} {err[-400:]}")
    lines("care/memory: every large message reached the message function", sum(1 for l in out.splitlines() if l.startswith("got ") and " big " in l), 32)


def care_limits(d):
    os.makedirs(d)
    srv = chat(d, workers=2, max_held=5, max_message=100)
    cs = []
    try:
        cs += clients(srv.port, 5, "/room/a?user=x")
        sixth = Client(srv.port, "/room/a?user=six")
        lines("care/the sixth beyond max_held 5 gets 503 with Retry-After", (sixth.status, sixth.head.get("retry-after") if isinstance(sixth.head, dict) else None), (503, "5"))
        cs[0].send_text("x" * 101)
        cs[0].to_close(5)
        lines("care/a message over max_message closes with 1009", cs[0].close_code, 1009)
        t = time.time()
    finally:
        held = len(cs) - 1
        code, out, err = srv.stop()
        took = time.time() - t
    codes = []
    for c in cs[1:]:  # (the 1009 client's "left" notice may come before the stop's close)
        codes.append(c.to_close(5))
        c.close()
    lines("care/the stop closes each held conversation with 1001", codes, [1001] * held)
    case("care/the stop is quick", took < 2 * SLOW, f"{took:.2f} s")
    ends = records(err, "held_ended")
    lines("care/each has a held_ended record with end stopping", sum(r["end"] == "stopping" for r in ends), held)
    case("care/no end call is made at the stop", not any(l.startswith("ended ") and "stopping" in l for l in out.splitlines()), out[-300:])
    case("care/the too-large one ended too_large", any(r["end"] == "too_large" for r in ends) and "too_large" in out, out[-300:])



def group_background(d):
    srv = VoServer(d, TICKER, name="ticker.vo")
    try:
        a, b = Client(srv.port, "/tick"), Client(srv.port, "/tick")
        first = a.texts(5, 5)
        nums = [int(x) for x in first if x.isdigit()]
        case("background/a conversation on the topic gets the counter in order", len(nums) >= 4 and nums == sorted(nums) and len(set(nums)) == len(nums), str(first))
        for k in range(20):
            a.send_text(str(k))
        time.sleep(1.5)
        got_a, got_b = a.quiet(1.0), b.quiet(1.0)
        both = set(got_a) & set(got_b)
        lines("background/clients and the background publish to one topic: the same order for each",
              [x for x in got_a if x in both], [x for x in got_b if x in both])
        case("background/both saw every client message", all(f"m{k}" in got_a and f"m{k}" in got_b for k in range(20)), str(got_a)[:300])
        t = time.time()
    finally:
        code, out, err = srv.stop()
        took = time.time() - t
    case("background/the server stops without waiting for the background function", code == 0 and took < 3 * SLOW, f"{code} {took:.2f} s")
    case("background/its operation on an id never held is gone", "bg to not held (the conversation ended)" in out, out[-300:])


def same_replay(d, srv, client, name, rec):
    try:
        client(srv.port)
    finally:
        code, out, err = srv.stop()
    rcode, rout, rerr = ev.vo(d, ["replay", rec])
    same = code == rcode and sorted(out.splitlines()) == sorted(rout)
    if not same:
        print(f"  differs: {name}: {(code, out[-300:])} vs {(rcode, rout[-10:])} {rerr[-300:]}")
    return same


def replay_client(rng):
    def run(port):
        cs = []
        for _ in range(rng.randrange(2, 6)):
            c = Client(port, "/room/" + rng.choice(["a", "b"]) + "?user=u" + str(rng.randrange(100)))
            if c.conn:
                cs.append(c)
                c.texts(1, 3)
            time.sleep(rng.random() * 0.02)
        for c in cs:
            for _ in range(rng.randrange(1, 4)):
                c.send_text(rng.choice(["all hi", "others yo", "echo e", "whoami", "join x", "leave room:a", "to 3 z", "burst 3", "fail"]))
            time.sleep(rng.random() * 0.02)
        time.sleep(0.3)
        get(port, "/health")
        for c in cs:
            c.quiet(0.05)
            if rng.random() < 0.5:
                c.close(1000)
            else:
                c.conn.sock.close()
        time.sleep(0.3)
    return run


def group_replay(d):
    rng = random.Random(7)
    n = 3 if QUICK else 100
    ok = 0
    for i in range(n):
        sub = os.path.join(d, f"r{i}")
        os.mkdir(sub)
        if i % 3 == 1:
            srv = VoServer(sub, TICKER, name="ticker.vo", extra=["--record", "ticker.vo.rec"])
            client = lambda port: (Client(port, "/tick").texts(3, 5), get(port, "/health"))  # noqa: E731
            ok += same_replay(sub, srv, client, f"recording {i}", "ticker.vo.rec")
        else:
            srv = chat(sub, workers=2, max_held=3, extra=["--record", "server.vo.rec"])
            ok += same_replay(sub, srv, replay_client(rng), f"recording {i}", "server.vo.rec")
    lines(f"replay/{n} recordings of servers that hold conversations replay to their run's output", ok, n)


def group_one(d):
    """FR-021: one worker gives the results of two."""
    results = []
    for workers in (1, 2):
        sub = os.path.join(d, f"w{workers}")
        os.mkdir(sub)
        srv = chat(sub, workers=workers)
        try:
            a, b = Client(srv.port, "/room/a?user=ann"), Client(srv.port, "/room/a?user=bo")
            a.texts(1)
            b.texts(1)
            for k in range(20):
                a.send_text(f"echo {k}")
            a.send_text("others hi")
            b.send_text("all back")
            got = (a.texts(22, 10), b.texts(2, 10), get(srv.port, "/health"))
            results.append((sorted(got[0]), sorted(got[1]), got[2]))
            lines(f"one/{workers} worker(s): messages are answered in order and requests too", [m for m in got[0] if m.isdigit()], [str(k) for k in range(20)])
        finally:
            code, out, err = srv.stop()
        case(f"one/{workers} worker(s): the server stops cleanly", code == 0, err[-300:])
    lines("one/one worker gives the results of two", results[0], results[1])


class Crowd:
    """Many WebSocket clients in one thread: handshakes one after the other, then every socket read as
    bytes arrive (selectors); each client's text messages are kept with their arrival times."""

    def __init__(self, port, n, path):
        self.sel = selectors.DefaultSelector()
        self.socks, self.got, self.bufs = [], [], []
        for k in range(n):
            st, rh, conn = ws_peer.client_connect(port, path)
            if not conn:
                raise RuntimeError(f"client {k}: {st}")
            conn.sock.setblocking(False)
            self.socks.append(conn)
            self.got.append([])
            self.bufs.append(conn.buf)
            self.sel.register(conn.sock, selectors.EVENT_READ, k)

    def pump(self, done, timeout):
        end = time.time() + timeout
        while not done() and time.time() < end:
            for key, _ in self.sel.select(timeout=max(0.0, min(0.2, end - time.time()))):
                k = key.data
                try:
                    data = key.fileobj.recv(1 << 16)
                except BlockingIOError:
                    continue
                if not data:
                    self.sel.unregister(key.fileobj)
                    continue
                buf = self.bufs[k] + data
                now = time.time()
                while len(buf) >= 2:
                    n, at = buf[1] & 127, 2
                    if n == 126:
                        if len(buf) < 4:
                            break
                        n, at = struct.unpack(">H", buf[2:4])[0], 4
                    if len(buf) < at + n:
                        break
                    if buf[0] & 15 == 1:
                        self.got[k].append((buf[at:at + n].decode(), now))
                    buf = buf[at + n:]
                self.bufs[k] = buf

    def send(self, k, text):
        c = self.socks[k]
        c.sock.setblocking(True)
        c.send(1, text.encode())
        c.sock.setblocking(False)

    def close(self):
        for c in self.socks:
            try:
                c.sock.close()
            except OSError:
                pass


def subdir(d, name):
    path = os.path.join(d, name)
    os.makedirs(path, exist_ok=True)
    return path


def health_rate(port, seconds=0.5):
    s = socket.create_connection(("127.0.0.1", port), timeout=10)
    n, end = 0, time.time() + seconds
    while time.time() < end:
        s.sendall(b"GET /health HTTP/1.1\r\nHost: x\r\n\r\n")
        data = b""
        while not data.endswith(b"ok"):
            data += s.recv(4096)
        n += 1
    s.close()
    return n / seconds


def group_speed(d):
    """The success criteria, measured (not in make test): SC-001 to SC-005 and SC-007."""
    raise_files()
    n = 2000
    srv = chat(subdir(d, "a"), workers=2, max_held=4096)
    pid = None
    try:
        pid = server_pid(srv)
        health_rate(srv.port, 0.3)
        none = sorted(health_rate(srv.port) for _ in range(9))[4]
        before = rss_kib(pid)
        crowd = Crowd(srv.port, n, "/room/all?user=c")
        crowd.pump(lambda: all(len(g) >= 1 for g in crowd.got), 60)
        grew = rss_kib(pid) - before
        case(f"speed/SC-003: at most 16 KiB of server memory per idle conversation", grew <= 16 * n, f"{grew} KiB for {n}")
        print(f"  SC-003: {grew} KiB more for {n} held conversations ({grew * 1024 // n} bytes each; ws_accept: about 615 KiB each)")
        held = sorted(health_rate(srv.port) for _ in range(9))[4]
        case("speed/SC-002: throughput with 2,000 idle held is at least 95% of with none", held >= 0.95 * none, f"{held:.0f} against {none:.0f}")
        print(f"  SC-002: {held:.0f} requests/s with {n} held, {none:.0f} with none ({held * 100 / none:.0f}%)")
        t = time.time()
        crowd.send(0, "all go")
        crowd.pump(lambda: all(len(g) >= 2 for g in crowd.got), 10)
        last = max(g[1][1] for g in crowd.got if len(g) >= 2)
        reached = sum(len(g) >= 2 for g in crowd.got)
        case("speed/SC-001: one publish reaches 2,000 conversations within 1 s", reached == n and last - t < 1.0, f"{reached} in {last - t:.3f} s")
        print(f"  SC-001: {reached} reached in {(last - t) * 1000:.0f} ms")
        # SC-004: 1,000 held (the 2,000 above), 100 senders at 10 messages a second, echo
        lat, sent = [], {}
        start = time.time()
        k = 0
        while time.time() - start < 5:
            for j in range(100):
                tag = f"echo t{k}"
                sent[f"t{k}"] = time.time()
                crowd.send(1 + j, tag)
                k += 1
            crowd.pump(lambda: False, 0.1)
        crowd.pump(lambda: sum(len(crowd.got[1 + j]) for j in range(100)) >= 2 * 100 + k, 10)
        for j in range(100):
            for text, at in crowd.got[1 + j][2:]:
                if text in sent:
                    lat.append((at - sent[text]) * 1000)
        lat.sort()
        p50, p99 = (lat[len(lat) // 2], lat[int(len(lat) * 0.99)]) if lat else (None, None)
        case("speed/SC-004: answers under 5 ms median and 50 ms at the 99th percentile", lat and p50 < 5 and p99 < 50, f"{len(lat)} answers, p50 {p50} p99 {p99}")
        print(f"  SC-004: {len(lat)} answers of {k} sent at about 1,000 a second: p50 {p50:.1f} ms, p99 {p99:.1f} ms (ws_accept at 63: 2.9 and 12.5)")
        t = time.time()
    finally:
        code, out, err = srv.stop()
        stop_with = time.time() - t
        try:
            crowd.close()
        except NameError:
            pass
    srv = chat(subdir(d, "b"), workers=2)
    health_rate(srv.port, 0.3)
    t = time.time()
    srv.stop()
    stop_without = time.time() - t
    case("speed/SC-007: the stop with 2,000 held takes less than 1 s more", stop_with - stop_without < 1.0, f"{stop_with:.2f} against {stop_without:.2f} s")
    print(f"  SC-007: {stop_with:.2f} s with {n} held, {stop_without:.2f} s with none")
    # SC-005: 200 clients in 20 rooms, every client publishes to its room
    srv = chat(subdir(d, "c"), workers=4, max_held=4096)
    try:
        rooms = [Crowd(srv.port, 10, f"/room/r{r}?user=u") for r in range(20)]
        for c in rooms:
            c.pump(lambda c=c: all(len(g) >= 1 for g in c.got), 30)
        per = 50
        t = time.time()
        for i in range(per):
            for c in rooms:
                for j in range(10):
                    c.send(j, f"all {j}.{i}")
            for c in rooms:
                c.pump(lambda: False, 0.01)
        for c in rooms:
            c.pump(lambda c=c: all(len(g) >= 1 + 10 * per for g in c.got), 120)
        took = time.time() - t
        exact = all(sorted(m for m, _ in g[1:]) == sorted(f"{j}.{i}" for j in range(10) for i in range(per)) for c in rooms for g in c.got)
        ordered = all([m for m, _ in g[1:] if m.startswith(f"{j}.")] == [f"{j}.{i}" for i in range(per)] for c in rooms for g in c.got for j in range(10))
        case("speed/SC-005: every client gets exactly its room's messages, each sender's in order", exact and ordered, f"exact {exact} ordered {ordered}")
        print(f"  SC-005: {200 * per} messages, {200 * per * 10} deliveries in {took:.1f} s")
        for c in rooms:
            c.close()
    finally:
        srv.stop()


GROUPS = {
    "hold": group_hold,
    "rooms": group_rooms,
    "care": group_care,
    "hostile": group_hostile,
    "background": group_background,
    "replay": group_replay,
    "one": group_one,
}
OUTSIDE = {"speed": group_speed}  # not in the default run: measurements for the results document


def demo():
    d = tempfile.mkdtemp(prefix="vo-held-ws-")
    srv = chat(d)
    print(f"chat program on port {srv.port} (Ctrl-C stops it)")
    try:
        srv.p.wait()
    except KeyboardInterrupt:
        pass
    srv.stop()


def say(port, path):
    c = Client(int(port), path, timeout=3600)
    if not c.conn:
        print(f"refused: {c.status}")
        return 1

    def reader():
        while not c.closed:
            m = c.read(3600)
            if m:
                print(m[1].decode(errors="replace") if m[0] == 1 else f"<{len(m[1])} bytes>")
        print(f"closed {c.close_code}")
        os._exit(0)

    threading.Thread(target=reader, daemon=True).start()
    for line in sys.stdin:
        c.send_text(line.rstrip("\n"))
    c.close()
    return 0


def main():
    args = sys.argv[1:]
    if "--demo" in args:
        return demo()
    if "--say" in args:
        i = args.index("--say")
        return say(args[i + 1], args[i + 2])
    names = list(GROUPS)
    if "--group" in args:
        names = [a for i, a in enumerate(args) if i and args[i - 1] == "--group"]
    with tempfile.TemporaryDirectory() as d:
        for n in names:
            sub = os.path.join(d, n)
            os.mkdir(sub)
            (GROUPS.get(n) or OUTSIDE[n])(sub)
    print(f"held_ws: {len(names)} groups, {ev.cases} cases, {len(ev.failures)} failures")
    return 1 if ev.failures else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(line_buffering=True)
    sys.exit(main())
