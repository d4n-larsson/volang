#!/usr/bin/env python3
"""Bug sweep 2 (finding 13): clients that never read must not end a server with R0006. A server run
with `--max-memory 128` (http.serve_workers, whose serving process queues what the workers answer) is given
  - 60 connections asking for a 4 MiB response and reading nothing (queued responses), then
  - 120 event streams reading nothing, each published 30 events of 150 KB (held queues).
Each kind is bounded by a quarter of the memory limit; past it a response is a 503 and a stream is
dropped as not_reading. The server must still answer afterwards. Exit 1 when it does not.

  unread.py [VO]
"""
import os, socket, subprocess, sys, tempfile, time

VO = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else
                     os.path.join(os.path.dirname(__file__), "..", "..", "build", "vo"))


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


port = free_port()
PROGRAM = """import std.http;
import std.sse;

fn big() -> str {
    var s = "0123456789abcdef";
    for _ in 0..18 {
        set s = s + s;
    }
    return s;
}

fn answer(status: int, body: str) -> http.Response {
    return new http.Response { status: status, headers: new list[http.Header], body: body };
}

fn handle(r: http.Request) -> http.Response uses serve {
    if r.path == "/big" {
        return answer(200, big());
    }
    if r.path == "/live" {
        let options = new sse.HeldOptions { headers: new list[http.Header], max_held: 0 };
        return sse.subscribe(r, options, ["a"], new list[sse.StreamEvent]);
    }
    if r.path == "/tell" {
        match sse.publish("a", new sse.StreamEvent { name: "note", data: r.body, id: "" }) {
            case ok(n) {
                return answer(200, str(n));
            }
            case err(e) {
                return answer(500, "publish failed");
            }
        }
    }
    return answer(200, "ok");
}

fn setup() -> result[int] {
    return ok(0);
}

fn main() -> result[void] uses serve("PORT") {
    return http.serve_workers("PORT", 4, setup, fn(n, r) => handle(r));
}
""".replace("PORT", str(port))


def request(data, timeout=10):
    try:
        s = socket.create_connection(("127.0.0.1", port), timeout=timeout)
    except OSError:
        return b""
    try:
        s.sendall(data)
        s.shutdown(socket.SHUT_WR)
    except OSError:
        pass
    out = b""
    try:
        while True:
            b = s.recv(65536)
            if not b:
                break
            out += b
    except OSError:
        pass
    s.close()
    return out


def deaf(path):
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 2048)
    try:
        s.connect(("127.0.0.1", port))
        s.sendall(b"GET " + path + b" HTTP/1.1\r\nHost: x\r\n\r\n")
    except OSError:
        pass
    return s


d = tempfile.mkdtemp()
open(os.path.join(d, "main.vo"), "w").write(PROGRAM)
p = subprocess.Popen([VO, "run", "--max-memory", "128", "main.vo"], cwd=d, stdout=subprocess.DEVNULL,
                     stderr=subprocess.PIPE)
failures = []
try:
    for _ in range(100):
        try:
            socket.create_connection(("127.0.0.1", port), timeout=1).close()
            break
        except OSError:
            time.sleep(0.05)
    held = [deaf(b"/big") for _ in range(60)]
    time.sleep(3)
    ok = request(b"GET /x HTTP/1.1\r\n\r\n").endswith(b"ok") and p.poll() is None
    print(("ok   " if ok else "FAIL ") + "60 unread 4 MiB responses: the server answers", flush=True)
    ok or failures.append(1)
    for s in held:
        s.close()
    streams = [deaf(b"/live") for _ in range(120)]
    time.sleep(1)
    event = b"x" * 150000
    for _ in range(30):
        request(b"POST /tell HTTP/1.1\r\nContent-Length: %d\r\n\r\n" % len(event) + event)
    ok = request(b"GET /x HTTP/1.1\r\n\r\n").endswith(b"ok") and p.poll() is None
    print(("ok   " if ok else "FAIL ") + "120 unread event streams: the server answers", flush=True)
    ok or failures.append(2)
    for s in streams:
        s.close()
finally:
    p.kill()
    err = p.communicate()[1].decode(errors="replace")
    subprocess.run(["rm", "-rf", d])
if failures and "R0006" in err:
    print("  " + [l for l in err.splitlines() if "R0006" in l][0])
print("unread: %d failed" % len(failures))
sys.exit(1 if failures else 0)
