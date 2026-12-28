#!/usr/bin/env python3
"""Bug sweep 3: servers under clients that do not behave, and what a stop still owes the ones that do.

  server_clients.py             every check, the slow ones too (about a minute)
  server_clients.py --quick     what `make test` runs

stop      a response over HTTPS is whole when SIGTERM comes while it is made (serve, serve_workers); clients that do
          not read do not hold a stop past --drain, nor past a second signal; after serve_workers the program has its
          signals back; a worker whose setup fails ends the server while a conversation is held
tls       a 413 is not lost over HTTPS; clients that never read do not keep a terminator (slow); a pair the server
          took is refused to std.tcp, not used after it is freed; a failed start_tls leaves no plain connection; the
          stop ends a TLS read; a full table does not leak TLS sessions
held      a flood of pongs does not keep the server from others; a room's `joined` comes before the member's messages;
          empty messages and fragments count as memory; unfinished messages do not block others for good (slow)
"""
import base64
import os
import resource
import shutil
import signal
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
CERTS = os.path.join(ROOT, "tests", "tls", "certs")
QUICK = "--quick" in sys.argv
SLOW = 20 if any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64")) else 5 if os.environ.get("VO_GC_STRESS") else 1
CTX = ssl.create_default_context()
CTX.check_hostname = False
CTX.verify_mode = ssl.CERT_NONE
failed = 0


def case(name, ok, note=""):
    global failed
    failed += not ok
    print(f"{'PASS' if ok else 'FAIL'} server_clients/{name}{'' if ok else ': ' + str(note)[:600]}", flush=True)


def free_port():
    s = socket.create_server(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


class Server:
    """A vo program with PORT replaced by a free port, running in its own directory."""

    def __init__(self, src, *args, wait=True):
        self.d = tempfile.mkdtemp(prefix="vo-clients-")
        self.port = free_port()
        for name in ("pem", "key"):
            shutil.copy(os.path.join(CERTS, "a.test." + name), os.path.join(self.d, "a." + name))
            os.chmod(os.path.join(self.d, "a." + name), 0o600)
        with open(os.path.join(self.d, "main.vo"), "w") as f:
            f.write(src.replace("PORT", str(self.port)))
        self.log = open(os.path.join(self.d, "log"), "wb")
        # (vo itself, not bin/vo's shell: signals and /proc are the server's)
        self.p = subprocess.Popen([VO, "run", *args, "main.vo"], cwd=self.d, stdout=self.log, stderr=self.log)
        for _ in range(400 * SLOW if wait else 0):
            try:
                socket.create_connection(("127.0.0.1", self.port), 1).close()
                break
            except OSError:
                time.sleep(0.03)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        if self.p.poll() is None:
            self.p.kill()
        self.p.wait()
        self.log.close()
        shutil.rmtree(self.d)

    def text(self):
        with open(self.log.name, errors="replace") as f:
            return f.read()

    def conn(self, tls=False, rcv=0, t=20):
        s = socket.socket()
        if rcv:
            s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, rcv)
            s.setsockopt(socket.IPPROTO_TCP, socket.TCP_MAXSEG, 536)
        s.settimeout(t * SLOW)
        s.connect(("127.0.0.1", self.port))
        return CTX.wrap_socket(s) if tls else s

    def get(self, path="/", tls=False, t=20):
        with self.conn(tls, t=t) as s:
            s.sendall(f"GET {path} HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n".encode())
            return read_all(s)

    def ws(self, path="/ws"):
        s = self.conn()
        key = base64.b64encode(b"a" * 16).decode()
        s.sendall(f"GET {path} HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                  f"Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: {key}\r\n\r\n".encode())
        head = b""
        while b"\r\n\r\n" not in head:
            head += exact(s, 1)
        assert b" 101 " in head[:20], head
        return s

    def children(self):
        out = []
        for d in filter(str.isdigit, os.listdir("/proc")):
            try:
                with open(f"/proc/{d}/stat") as f:
                    if int(f.read().rsplit(")", 1)[1].split()[1]) == self.p.pid:
                        out.append(int(d))
            except OSError:
                pass
        return out


def read_all(s):
    out = b""
    try:
        while True:
            d = s.recv(65536)
            if not d:
                return out
            out += d
    except OSError:
        return out


def exact(s, n):
    out = b""
    while len(out) < n:
        d = s.recv(n - len(out))
        if not d:
            raise EOFError(out)
        out += d
    return out


def frame(op, p=b"", fin=1):
    n = len(p)
    size = bytes([128 | n]) if n < 126 else b"\xfe" + struct.pack(">H", n) if n < 65536 else b"\xff" + struct.pack(">Q", n)
    return bytes([fin << 7 | op]) + size + b"\0\0\0\0" + p


def message(s):
    while True:
        a, b = exact(s, 2)
        n = b & 127
        n = struct.unpack(">H", exact(s, 2))[0] if n == 126 else struct.unpack(">Q", exact(s, 8))[0] if n == 127 else n
        p = exact(s, n)
        if a & 15 < 8:
            return p


def rss(pid):
    with open(f"/proc/{pid}/status") as f:
        return next(int(line.split()[1]) // 1024 for line in f if line.startswith("VmRSS"))


REPLY = """
fn reply(body: str) -> http.Response {
    return new http.Response { status: 200, headers: new list[http.Header], body: body };
}

fn large() -> str {
    var s = "0123456789abcdef";
    for _ in 0..18 {
        set s = s + s;
    }
    return s;
}
"""
HTTPS = "import std.http;\nimport std.time;\n" + REPLY + """
fn slow(body: str) -> http.Response uses clock {
    time.sleep(700);
    return reply(body);
}

fn main() -> result[void] uses serve, file.read, clock {
    let a = try http.tls("PORT", "a.pem", "a.key");
    let body = slice(large(), 0, 524288);
    SERVE;
    return ok();
}
"""
ONE = "try http.serve(a, fn(r) => slow(body))"
WORKERS = "let setup: fn() -> result[int] = fn() => ok(0);\n    try http.serve_workers(a, 2, setup, fn(n, r) => slow(body))"
HELD = "import std.http;\nimport std.time;\nimport std.websocket;\n" + REPLY + """
fn handle(r: http.Request) -> http.Response uses serve {
    if r.path == "/ws" {
        return websocket.ws_hold(r, new websocket.HoldOptions { origins: [], protocols: [], max_message: 0, max_held: 4096 }, ["t"], "u", []);
    }
    if r.path == "/big" {
        return reply(large());
    }
    return reply("ok");
}

fn on_message(n: int, c: websocket.HeldConversation, m: websocket.Incoming) -> result[void] uses serve {
    match m {
        case text(t) {
            return map_err(websocket.send_to(c.id, websocket.Message.text(t)), websocket.held_error_text);
        }
        case binary(_), ended(_) {
        }
    }
    return ok();
}

fn setup() -> result[int] {
    return ok(0);
}

fn main() -> result[void] uses console, clock, serve("PORT") {
    try websocket.serve_held("PORT", 2, setup, fn(n, r) => handle(r), on_message);
    print("served");
    time.sleep(3000);
    print("cleaned up");
    return ok();
}
"""


def stop_checks():
    for name, serve in (("serve", ONE), ("workers", WORKERS)):
        with Server(HTTPS.replace("SERVE", serve)) as srv:
            s = srv.conn(tls=True)
            s.sendall(b"GET / HTTP/1.1\r\nHost: x\r\n\r\n")
            time.sleep(0.2 * SLOW)
            srv.p.send_signal(signal.SIGTERM)
            got = len(read_all(s).partition(b"\r\n\r\n")[2])
            code = srv.p.wait(30 * SLOW)
            case(f"stop/https {name}: the response is whole", got == 524288 and code == 0, (got, code, srv.text()))
    for signals in (1, 2):
        with Server(HELD, "--drain", "2") as srv:
            slow = [srv.conn(rcv=4096) for _ in range(4)]
            for s in slow:
                s.sendall(b"GET /big HTTP/1.1\r\nHost: x\r\n\r\n")
            time.sleep(0.5 * SLOW)
            t = time.time()
            for _ in range(signals):
                srv.p.send_signal(signal.SIGTERM)
                time.sleep(0.3)
            while "served" not in srv.text() and time.time() - t < 30 * SLOW:
                time.sleep(0.05)
            took = time.time() - t
            case(f"stop/clients that do not read, {signals} signal(s)", took < (4 if signals == 1 else 1.5) * SLOW, f"{took:.1f} s")
            with open(f"/proc/{srv.p.pid}/status") as f:
                masks = [line.split()[1] for line in f if line.startswith(("SigBlk", "SigPnd"))]
            case(f"stop/signals are back after it, {signals}", all(int(m, 16) == 0 for m in masks), masks)
    src = "import std.http;\nimport std.websocket;\n" + REPLY + """
fn talk(s: websocket.Socket[uses serve]) -> result[void] uses serve {
    while true {
        let _ = try map_err(websocket.receive_message(s, 0), websocket.ws_error_text);
    }
}

fn handle(r: http.Request) -> http.Response uses serve {
    if r.path == "/own" {
        return websocket.ws_accept(r, new websocket.AcceptOptions { origins: [], protocols: [], max_message: 0, max_open: 0 }, talk);
    }
    return reply("ok");
}

fn setup() -> result[int] uses file.read {
    if read_file("setup_fails") == ok("") {
        return err("the database is down");
    }
    return ok(0);
}

fn main() -> result[void] uses console, file.read, serve("PORT") {
    match http.serve_workers("PORT", 2, setup, fn(n, r) => handle(r)) {
        case ok() { print("served ok"); }
        case err(e) { print("served err " + e); }
    }
    return ok();
}
"""
    with Server(src, "--drain", "3") as srv:
        talking = srv.ws("/own")
        time.sleep(0.3 * SLOW)
        open(os.path.join(srv.d, "setup_fails"), "w").close()
        for k in srv.children():  # (the idle one: it waits for a request on its pipe)
            with open(f"/proc/{k}/wchan") as f:
                if "pipe" in f.read():
                    os.kill(k, signal.SIGKILL)
        try:
            srv.p.wait(8 * SLOW)
        except subprocess.TimeoutExpired:
            pass
        talking.close()
        case("stop/a setup that fails later ends the server", "served err the database is down" in srv.text(), srv.text())
    with Server(src) as srv:  # an empty fragment adds nothing to max_message: it must add nothing to memory either
        s = srv.ws("/own")
        s.sendall(frame(1, b"a", 0))
        for _ in range(40):
            s.sendall(frame(0, b"", 0) * 50000)
        time.sleep(0.5)
        most = max(rss(k) for k in srv.children())
        case("held/empty fragments are not kept", most < 60, f"{most} MiB")


TLS = "import std.bytes;\nimport std.http;\nimport std.tcp;\nimport std.udp;\n" + REPLY


def run(src, port2=0):
    with Server(src.replace("OTHER", str(port2)), wait=False) as srv:
        try:
            srv.p.wait(30 * SLOW)
        except subprocess.TimeoutExpired:
            pass
        return srv.text()


def tls_checks():
    plain = "try http.serve(a, fn(r) => reply(body))"
    with Server(HTTPS.replace("SERVE", plain).replace(", clock", "").replace("import std.time;\n", "").replace(
            HTTPS[HTTPS.index("\nfn slow"):HTTPS.index("\nfn main")], "")) as srv:
        lost = 0
        for _ in range(20):
            with srv.conn(tls=True) as s:
                try:
                    s.sendall(b"POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 20971520\r\n\r\n")
                    for _ in range(320):
                        s.sendall(b"y" * 65536)
                except OSError:
                    pass
                lost += not read_all(s).startswith(b"HTTP/1.1 413")
        case("tls/a 413 arrives", lost == 0, f"{lost} of 20 lost")
        if not QUICK:
            stalled = []
            for _ in range(128):
                s = srv.conn(tls=True, rcv=4096)
                s.sendall(b"GET / HTTP/1.1\r\nHost: x\r\n\r\n")
                stalled.append(s)
            time.sleep(25)
            t = time.time()
            got = srv.get(tls=True)
            case("tls/128 clients that never read", got.startswith(b"HTTP/1.1 200") and time.time() - t < 3, got[:40])
    relay = socket.create_server(("127.0.0.1", 0))
    with Server(TLS + """
fn relay(tls: str) -> str uses net, serve {
    match tcp.connect("127.0.0.1", OTHER, 1000) {
        case err(e) { return tcp.tcp_error_text(e); }
        case ok(c) {
            match tcp.serve_tls(c, tls) {
                case err(e) { return tcp.tcp_error_text(e); }
                case ok() { return "ok"; }
            }
        }
    }
}

fn main() -> result[void] uses net, serve, file.read {
    let a = try http.tls("PORT", "a.pem", "a.key");
    return http.serve(a, fn(r) => reply(relay(a)));
}
""".replace("OTHER", str(relay.getsockname()[1]))) as srv:
        got = srv.get(tls=True)
        case("tls/a pair the server took", b"holds its key" in got, got)

    def bad_server(s):  # takes the hello, answers with a certificate nobody trusts; what comes in clear is kept
        c, _ = s.accept()
        c.settimeout(3 * SLOW)
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(os.path.join(CERTS, "a.test.pem"), os.path.join(CERTS, "a.test.key"))
        i, o = ssl.MemoryBIO(), ssl.MemoryBIO()
        x = ctx.wrap_bio(i, o, server_side=True)
        try:
            while d := c.recv(9999):
                heard.append(d)
                i.write(d)
                try:
                    x.do_handshake()
                except ssl.SSLError:
                    pass
                c.sendall(o.read())
        except OSError:
            pass

    heard = []
    threading.Thread(target=bad_server, args=(relay,), daemon=True).start()
    got = run("""import std.bytes;
import std.tcp;

fn main() -> result[void] uses net, console {
    let c = try map_err(tcp.connect("127.0.0.1", OTHER, 1000), tcp.tcp_error_text);
    print(str(tcp.start_tls(c, "127.0.0.1", 5000) == ok()));
    print(str(tcp.write_all(c, bytes.from_text("PASS secret"), 1000) == err(tcp.TcpError.closed)));
    return ok();
}
""", relay.getsockname()[1])
    case("tls/after a failed start_tls nothing goes out", got.endswith("false\ntrue\n") and b"PASS" not in b"".join(heard), got)
    with Server(TLS + """
fn main() -> result[void] uses net, serve, file.read, console {
    let _ = http.stopping();
    let l = try map_err(tcp.listen(try http.tls("PORT", "a.pem", "a.key")), tcp.tcp_error_text);
    let fill = new list[udp.UdpSocket];
    for _ in 0..255 {
        push(fill, try map_err(udp.open_udp(), udp.udp_error_text));
    }
    var full = 0;
    for _ in 0..250 {
        if tcp.accept(l, 5000) == err(tcp.TcpError.too_many) {
            set full = full + 1;
        }
    }
    for u in fill {
        udp.close_udp(u);
    }
    print("refused " + str(full));
    let c = try map_err(tcp.accept(l, 20000), tcp.tcp_error_text);
    match tcp.read(c, 10, 5000) {
        case ok(b) { print(value_or(bytes.to_text(b), "?")); }
        case err(e) { print(tcp.tcp_error_text(e)); }
    }
    print(str(tcp.read(c, 10, 20000) == ok(bytes.from_text(""))));
    print("stopping " + str(http.stopping()));
    return ok();
}
""", wait=False) as srv:
        n = 0
        while n < 250:
            try:
                srv.conn().close()
                n += 1
                time.sleep(0.002 * SLOW)
            except OSError:
                time.sleep(0.05)
        while "refused" not in srv.text() and srv.p.poll() is None:
            time.sleep(0.05)
        try:
            s = srv.conn(tls=True)
            s.sendall(b"hello")
            time.sleep(0.5 * SLOW)
            t = time.time()
            srv.p.send_signal(signal.SIGTERM)
            srv.p.wait(30 * SLOW)
            took = time.time() - t
        except (OSError, subprocess.TimeoutExpired) as e:
            took = repr(e)
        case("tls/a full table keeps no sessions", "refused 250\nhello\n" in srv.text(), srv.text())
        case("tls/the stop ends a TLS read", isinstance(took, float) and took < 5 * SLOW and "stopping true" in srv.text(), (took, srv.text()))


def held_checks():
    with Server(HELD) as srv:
        flood = [srv.ws() for _ in range(300)]
        pongs = frame(10) * 10000
        for s in flood:
            s.setblocking(False)
        end = time.time() + 5

        def pour():
            while time.time() < end:
                for s in flood:
                    try:
                        s.send(pongs)
                    except OSError:
                        pass
        th = threading.Thread(target=pour)
        th.start()
        time.sleep(1)
        t = time.time()
        got = srv.get(t=60)
        took = time.time() - t
        case("held/a flood of pongs", got.startswith(b"HTTP/1.1 200") and took < 4 * SLOW, f"{took:.1f} s")
        th.join()
    n = 1500
    with Server(HELD, "--max-memory", "128") as srv:
        for s in [srv.ws() for _ in range(n)]:
            s.sendall(frame(1) * (16384 // 6))
        time.sleep(1)
        got = srv.get()
        case("held/empty messages count as memory", got.startswith(b"HTTP/1.1 200"), srv.text()[-600:])
    room = HELD.replace("fn setup", """fn on_room(n: int, r: websocket.Room, s: int, e: websocket.RoomEvent) -> result[int] uses console {
    match e {
        case joined(_) { print("joined"); }
        case message(m) { print("message"); }
        case left(_), gone(_), tick(_), closing(_) {
        }
    }
    return ok(s);
}

fn setup""").replace("""            return map_err(websocket.send_to(c.id, websocket.Message.text(t)), websocket.held_error_text);
""", """            let _ = websocket.open_room(t, 0, [c.id], 0) == err(websocket.RoomError.taken);
""").replace("r), on_message)", "r), websocket.with_rooms(on_message, on_room))")
    with Server(room, "--workers", "1") as srv:
        s = srv.ws()
        s.sendall(frame(1, b"r1") + frame(1, b"a") + frame(1, b"b"))
        time.sleep(1 * SLOW)
        case("held/joined comes before the member's messages", srv.text() == "joined\nmessage\nmessage\n", srv.text())
    if not QUICK:
        with Server(HELD, "--max-memory", "256") as srv:
            held = []
            for _ in range(80):
                s = srv.ws()
                s.setblocking(False)
                held.append([s, frame(1, b"a" * 1000000, 0)])
            end = time.time() + 4
            while time.time() < end:
                for a in held:
                    try:
                        a[1] = a[1][a[0].send(a[1]):] if a[1] else a[1]
                    except OSError:
                        pass
            s = srv.ws()
            s.settimeout(60)
            s.sendall(frame(1, b"x" * 200000))
            t = time.time()
            try:
                got = len(message(s))
            except OSError as e:
                got = repr(e)
            case("held/unfinished messages do not block others for good", got == 200000 and time.time() - t < 45, (got, time.time() - t))


def main():
    resource.setrlimit(resource.RLIMIT_NOFILE, (resource.getrlimit(resource.RLIMIT_NOFILE)[1],) * 2)
    stop_checks()
    tls_checks()
    held_checks()
    print("server_clients: " + ("ok" if not failed else f"{failed} failed"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
