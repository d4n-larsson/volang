#!/usr/bin/env python3
"""Spec 164: what a program with a log on disk and many slow connections needs.

truncate  cuts a file, never makes it longer, and keeps to the scopes of file.write
sync      reaches the disk (strace, where it is installed)
line      read_stdin_line gives any bytes, keeps a \\r, and skips a line that is too long
some      write_some sends what fits and tells how much; wait_any says when there is room, plain and over TLS
clock     elapsed_ms and elapsed_us go forward by the time that passed, and in a test with its clock
replay    a recorded run gives the same again, without the files and the network
mutate    a survivor is printed when it is found
VO_BIN picks the binary."""
import os
import select
import shutil
import socket
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
SLOW = 20 if any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64", "instrumented")) else 1
failures = []
cases = 0

FILES = """
import std.bytes;
import std.fs;

fn show(r: result[void]) -> str {
    match r {
        case ok(_) {
            return "ok";
        }
        case err(e) {
            return e;
        }
    }
}

fn main() -> result[void] uses console, file.read, file.write("logs/") {
    try fs.write_bytes("logs/a", bytes.from_text("0123456789"));
    print(show(fs.truncate_file("logs/a", 7)));
    print(try read_file("logs/a"));
    print(show(fs.truncate_file("logs/a", 8)));
    print(show(fs.truncate_file("logs/a", -1)));
    print(show(fs.truncate_file("logs/none", 0)));
    print(show(fs.truncate_file("logs", 0)));
    print(show(fs.sync("logs/a")));
    print(show(fs.sync("logs")));
    print(show(fs.sync("logs/none")));
    print(show(fs.truncate_file("logs/a", 0)));
    print(str(len(try read_file("logs/a"))));
    print(show(fs.truncate_file(args()[0], 0)));
    return ok();
}
"""

LINES = """
import std.bytes;

fn main() -> result[void] uses console, input {
    while true {
        match bytes.read_stdin_line(10) {
            case ok(b) {
                print("line " + bytes.to_hex(b));
            }
            case err(e) {
                print(e);
                if e == "eof" {
                    return ok();
                }
            }
        }
    }
}
"""

# Sends 4 MB to a reader that starts late, with the clock of the program as the judge of what waits.
SOME = """
import std.bytes;
import std.tcp;
import std.time;

fn connected(port: int, pin: str) -> result[tcp.Conn[uses net], tcp.TcpError] uses net {
    if pin == "" {
        return tcp.connect("127.0.0.1", port, 20000);
    }
    return tcp.connect_pinned("127.0.0.1", port, pin, 20000);
}

fn send(port: int, pin: str) -> result[void, tcp.TcpError] uses console, net, clock {
    let c = try connected(port, pin);
    var piece = bytes.from_text("0123456789abcdef");
    while len(piece) < 4194304 {
        set piece = piece + piece;
    }
    var left = piece;
    var full = 0;
    while len(left) > 0 {
        let n = try tcp.write_some(c, left, 300);
        set left = slice(left, n, len(left));
        if n == 0 {
            if full == 0 {
                let start = time.elapsed_ms();
                let none = try tcp.wait_any(new list[tcp.Conn[uses net]], [c], new list[tcp.Listener], 100);
                print("full " + str(len(none.writing)) + " " + str(time.elapsed_ms() - start >= 100));
                print("now read");
            }
            set full = full + 1;
            let ready = try tcp.wait_any([c], [c], new list[tcp.Listener], 20000);
            if len(ready.writing) + len(ready.reading) == 0 {
                print("woken for nothing");
            }
        }
    }
    print("sent, full " + str(full > 0));
    let answer = try tcp.read(c, 10, 20000);
    print(bytes.to_hex(answer));
    tcp.close_conn(c);
    return ok();
}

fn main() -> result[void] uses console, net, clock {
    return map_err(send(value_or(parse_int(args()[0]), 0), args()[1]), tcp.tcp_error_text);
}
"""

CLOCK = """
import std.time;

fn main() uses console, clock {
    let ms = time.elapsed_ms();
    let us = time.elapsed_us();
    time.sleep(50);
    let took = time.elapsed_ms() - ms;
    let took_us = time.elapsed_us() - us;
    print(str(took >= 50 and took < 5000) + " " + str(took_us >= 50000 and took_us < 5000000) + " " + str(took_us % 1000 != 0 or took_us > 0));
}

test "follows the test's clock" uses clock {
    let a = time.elapsed_ms();
    time.sleep(1000);
    expect_eq(time.elapsed_ms() - a, 1001);
    let b = time.elapsed_us();
    time.sleep(2);
    expect_eq(time.elapsed_us() - b, 3000);
}
"""

MUTATE = """
import std.time;

fn first(n: int) -> bool {
    return n > 5;
}

fn slow(n: int) -> int {
    return n + 1;
}

test "first" {
    expect(first(100));
}

test "slow" uses clock {
    expect_eq(slow(1), 2);
}
"""


def check(ok, what, got=""):
    global cases
    cases += 1
    if not ok:
        failures.append(what)
        print(f"FAIL {what}\n{str(got)[:1500]}")


def run(args, cwd, **kw):
    return subprocess.run([VO, *args], cwd=cwd, capture_output=True, timeout=120 * SLOW, **kw)


def program(d, text):
    with open(os.path.join(d, "main.vo"), "w") as f:
        f.write(text)


def files(d):
    program(d, FILES)
    os.makedirs(os.path.join(d, "logs"))
    with open(os.path.join(d, "outside"), "w") as f:
        f.write("keep")
    want = ["ok", "0123456", "the file is shorter than that", "the size is negative", "not found", "is a directory", "ok", "ok",
            "not found", "ok", "0"]
    r = run(["run", "--record", "r.jsonl", "main.vo", "--", "outside"], d)
    out = r.stdout.decode().splitlines()
    check(out == want, "truncate and sync answer as the reference says", r.stdout + r.stderr)
    check(b"R0010" in r.stderr and open(os.path.join(d, "outside")).read() == "keep", "truncate keeps to the scopes", r.stderr)
    shutil.rmtree(os.path.join(d, "logs"))
    again = run(["replay", "r.jsonl"], d)
    check(again.stdout == r.stdout and not os.path.exists(os.path.join(d, "logs")), "a replay cuts and syncs nothing",
          again.stdout + again.stderr)
    if shutil.which("strace") and SLOW == 1:
        os.makedirs(os.path.join(d, "logs"))
        t = subprocess.run(["strace", "-f", "-e", "trace=fsync", VO, "run", "main.vo", "--", "logs/a"], cwd=d, capture_output=True, timeout=120)
        check(t.stderr.count(b"fsync(") == 2, "sync asks the system to write the file and the directory", t.stderr)


def lines(d):
    program(d, LINES)
    data = b"plain\n\xff\xfe\x00\r\n\n" + b"x" * 300000 + b"\nafter it\n0123456789\n0123456789a\nlast"
    want = ["line " + b"plain".hex(), "line fffe000d", "line ", "the line is longer than 10 bytes", "line " + b"after it".hex(),
            "line " + b"0123456789".hex(), "the line is longer than 10 bytes", "line " + b"last".hex(), "eof"]
    r = run(["run", "--record", "r.jsonl", "main.vo"], d, input=data)
    check(r.stdout.decode().splitlines() == want, "lines of any bytes", r.stdout[:800] + r.stderr)
    again = run(["replay", "r.jsonl"], d, input=b"")
    check(again.stdout == r.stdout and again.returncode == 0, "lines of any bytes are replayed", again.stdout[:800] + again.stderr)
    big = subprocess.Popen([VO, "run", "--max-memory", "20", "main.vo"], cwd=d, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    for _ in range(100):
        big.stdin.write(b"y" * 1000000)
    big.stdin.write(b"\nend\n")
    out = big.communicate(timeout=120 * SLOW)[0].decode().splitlines()
    check(out == ["the line is longer than 10 bytes", "line " + b"end".hex(), "eof"], "a line larger than memory is skipped", out)


def some(d, tls):
    program(d, SOME)
    name = "over TLS" if tls else "plain"
    server = socket.create_server(("127.0.0.1", 0))
    pin = ""
    ctx = None
    if tls:
        import hashlib
        import ssl
        key, cert = os.path.join(d, "key.pem"), os.path.join(d, "cert.pem")
        subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes", "-keyout", key,
                        "-out", cert, "-subj", "/CN=here", "-days", "30"], check=True, capture_output=True)
        pem = open(cert).read()
        pin = hashlib.sha256(ssl.PEM_cert_to_DER_cert(pem)).hexdigest()
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(cert, key)
    p = subprocess.Popen([VO, "run", "--record", "r.jsonl", "main.vo", "--", str(server.getsockname()[1]), pin], cwd=d, stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE)
    server.settimeout(60 * SLOW)
    c = server.accept()[0]
    c.settimeout(60 * SLOW)
    if ctx:
        c = ctx.wrap_socket(c, server_side=True)
    seen = b""
    end = time.time() + 60 * SLOW
    while b"now read" not in seen and time.time() < end and p.poll() is None:
        if select.select([p.stdout], [], [], 0.2)[0]:
            seen += os.read(p.stdout.fileno(), 4096)
    got = bytearray()
    try:
        while len(got) < 4194304:
            part = c.recv(1 << 20)
            if not part:
                break
            got += part
        c.sendall(b"done")
    except OSError as e:
        failures.append(str(e))
    out, err = p.communicate(timeout=60 * SLOW)
    seen += out
    check(bytes(got) == b"0123456789abcdef" * 262144, f"write_some {name}: every byte once, in order", f"{len(got)} bytes, {err}")
    want = ["full 0 true", "now read", "sent, full true", b"done".hex()]
    check(seen.decode().splitlines() == want, f"write_some {name}: none is taken while nobody reads, and wait_any tells when", seen + err)
    server.close()
    again = run(["replay", "r.jsonl"], d)
    check(again.stdout == seen and again.returncode == 0, f"write_some {name} is replayed", again.stdout + again.stderr)


def recorded(d):
    """A test's recording of write_some holds the bytes: a changed program that sends others is told."""
    text = """
import std.bytes;
import std.tcp;

test "sends a part" uses net {
    match tcp.connect("127.0.0.1", PORT, 20000) {
        case ok(c) {
            expect_eq(tcp.write_some(c, bytes.from_text("GET /a"), 1000), ok(6));
        }
        case err(_) {
            expect(false);
        }
    }
}
"""
    server = socket.create_server(("127.0.0.1", 0))
    port = str(server.getsockname()[1])
    program(d, text.replace("PORT", port))
    r = run(["test", "--record", "rec", "main.vo"], d)
    server.close()
    again = run(["test", "--replay", "rec", "main.vo"], d)
    check(r.returncode == 0 and again.returncode == 0, "a test with write_some is recorded and replayed", r.stdout + again.stdout + again.stderr)
    program(d, text.replace("PORT", port).replace("GET /a", "GET /b"))
    other = run(["test", "--replay", "rec", "main.vo"], d)
    check(other.returncode == 1, "a replayed test that sends other bytes fails", other.stdout + other.stderr)


def gone(d):
    """A connection that the peer has reset is ready to write, and write_some says so."""
    program(d, """
import std.bytes;
import std.tcp;

fn main() uses console, net {
    match tcp.connect("127.0.0.1", value_or(parse_int(args()[0]), 0), 20000) {
        case ok(c) {
            print(str(tcp.read(c, 1, 20000) == err(tcp.TcpError.closed)));
            print(str(tcp.wait_any(new list[tcp.Conn[uses net]], [c], new list[tcp.Listener], 20000) == ok(new tcp.AnyReady { reading: [], writing: [0], listeners: [] })));
            print(str(tcp.write_some(c, bytes.from_text("x"), 1000) == err(tcp.TcpError.closed)));
        }
        case err(e) {
            print(tcp.tcp_error_text(e));
        }
    }
}
""")
    server = socket.create_server(("127.0.0.1", 0))
    p = subprocess.Popen([VO, "run", "main.vo", "--", str(server.getsockname()[1])], cwd=d, stdout=subprocess.PIPE)
    server.settimeout(60 * SLOW)
    server.accept()[0].close()
    out = p.communicate(timeout=60 * SLOW)[0]
    check(out == b"true\ntrue\ntrue\n", "a closed connection is ready to write, and write_some is closed", out)


def clock(d):
    program(d, CLOCK)
    r = run(["run", "--record", "r.jsonl", "main.vo"], d)
    check(r.stdout == b"true true true\n", "the clock goes forward by the time that passed", r.stdout + r.stderr)
    again = run(["replay", "r.jsonl"], d)
    check(again.stdout == r.stdout and again.returncode == 0, "the clock is replayed", again.stdout + again.stderr)
    t = run(["test", "main.vo"], d)
    check(t.returncode == 0, "in a test it is the test's clock", t.stdout + t.stderr)


def mutate(d):
    """The first survivor arrives while later changes are still tried: one of them never ends, so it takes a second."""
    program(d, MUTATE.replace("return n + 1;", "var i = 0;\n    while i < n {\n        set i = i + 1;\n    }\n    return i + 1;"))
    p = subprocess.Popen([VO, "test", "--mutate", "main.vo"], cwd=d, stdout=subprocess.PIPE)
    end = time.time() + 60 * SLOW
    seen = b""
    while b"SURVIVED" not in seen and time.time() < end:
        part = os.read(p.stdout.fileno(), 4096)
        if not part:
            break
        seen += part
    running = b"mutation:" not in seen and p.poll() is None
    out = seen + p.communicate(timeout=120 * SLOW)[0]
    check(b"SURVIVED" in seen and running, "a survivor is printed when it is found", out)


with tempfile.TemporaryDirectory() as top:
    for name, f in [("files", files), ("lines", lines), ("plain", lambda d: some(d, False)), ("gone", gone), ("recorded", recorded), ("clock", clock),
                    ("mutate", mutate)] + ([("tls", lambda d: some(d, True))] if shutil.which("openssl") else []):
        d = os.path.join(top, name)
        os.makedirs(d)
        f(d)
print(f"broker: {cases - len(failures)} passed, {len(failures)} failed")
sys.exit(1 if failures else 0)
