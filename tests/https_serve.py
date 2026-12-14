#!/usr/bin/env python3
"""Spec 083: serving over HTTPS with http.tls(), against curl, Python's ssl and openssl.

  https_serve.py                every group (`make test` runs `--quick`)
  https_serve.py --group NAME   one group: serve, refuse, renew, warn, secret, speed, tcp
  https_serve.py --quick        every group with fewer repetitions

serve   http.serve, serve_workers, web.serve_app and serve_app_background over TLS answer curl and Python
        (TLS 1.3 and 1.2) as the same program does over plain HTTP; an event stream and a WebSocket over
        TLS; T terminators and no more; a `vo build` executable serves TLS (SC-001)
refuse  plain HTTP, TLS 1.1, a non-forward-secret cipher and 200 idle connections, while 100 normal
        requests are answered within 1 s each (SC-005)
renew   the pair replaced under load: the new certificate within 60 s, no failed request; a broken
        replacement refused with a log record; a good one again (SC-003)
warn    a group-readable key and a certificate expiring in 3 days give their log records
secret  no output, log, trace or recording of TLS runs and start mistakes holds 9 bytes of the key; a
        recorded TLS server replays with the files gone (SC-002, SC-006)
speed   kept-connection throughput over TLS against plain HTTP, handshakes per second per terminator,
        terminators' resident memory (SC-004); checked on x86-64 outside emulation; skipped with --quick
tcp     a TLS echo server on std.tcp; a plain client's accept fails and the next one is answered

Certificates: tests/tls/certs/ (spec 019: a.test is for 127.0.0.1 and chains to test-ca.pem); openssl
makes the ones a group needs fresh. Servers run on free ports other than 8080. Every run has --timeout
and a deadline here.
"""
import http.client
import warnings
import os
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
CA = os.path.join(CERTS, "test-ca.pem")
EMULATED = any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64"))
SLOW = 20 if EMULATED else 1
QUICK = "--quick" in sys.argv
warnings.filterwarnings("ignore", category=DeprecationWarning)  # (the TLS 1.1 client of `refuse` on purpose)

failures = []
cases = 0


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(name)
        print(f"FAIL {name}: {detail}")


SERVER = """import std.http;
import std.sse;
import std.web;
import std.websocket;

fn hello(r: http.Request) -> http.Response {
    return new http.Response { status: 200, headers: [new http.Header { name: "Content-Type", value: "text/plain" }], body: "hello " + r.path };
}

fn events(r: http.Request) -> http.Response uses serve {
    let options = new sse.StreamOptions { headers: new list[http.Header], max_open: 0 };
    return sse.serve_events(r, options, fn(s) {
        for i in 0..3 {
            match sse.send_event(s, new sse.StreamEvent { name: "", data: "event " + str(i), id: "" }) {
                case ok() {
                }
                case err(_) {
                    return ok();
                }
            }
        }
        return ok();
    });
}

fn echo(r: http.Request) -> http.Response uses serve {
    let options = new websocket.AcceptOptions { origins: new list[str], protocols: new list[str], max_message: 0, max_open: 0 };
    return websocket.ws_accept(r, options, fn(s) {
        for i in 0..3 {
            match websocket.receive_message(s, 5000) {
                case ok(m) {
                    match m {
                        case text(t) {
                            match websocket.send_text(s, "echo " + t) {
                                case ok() {
                                }
                                case err(_) {
                                    return ok();
                                }
                            }
                        }
                        case binary(_) {
                        }
                    }
                }
                case err(_) {
                    return ok();
                }
            }
        }
        return ok();
    });
}

fn route(r: http.Request) -> http.Response uses serve {
    if r.path == "/events" {
        return events(r);
    }
    if r.path == "/ws" {
        return echo(r);
    }
    return hello(r);
}

fn address(mode: str, port: str) -> result[str] uses file.read {
    if mode == "tls" {
        return http.tls(port, "certs/cert.pem", "certs/key.pem");
    }
    return ok(port);
}

fn main() uses console, file.read, serve {
    let a = args();
    let setup: fn() -> result[int] = fn() => ok(0);
    match address(a[1], a[2]) {
        case ok(addr) {
            if a[0] == "serve" {
                print(str(http.serve(addr, hello) == ok()));
            }
            if a[0] == "workers" {
                print(str(http.serve_workers(addr, 4, setup, fn(n, r) => route(r)) == ok()));
            }
            if a[0] == "app" {
                let op: fn(int, web.NoInput) -> result[http.Response] = fn(n, input) => ok(hello(new http.Request { method: "GET", path: "/", query: "", headers: new list[http.Header], body: "", peer: "" }));
                print(str(web.serve_app(addr, 2, setup, web.web_app([web.on_get("/", op)])) == ok()));
            }
            if a[0] == "background" {
                let op: fn(int, web.NoInput) -> result[http.Response] = fn(n, input) => ok(hello(new http.Request { method: "GET", path: "/", query: "", headers: new list[http.Header], body: "", peer: "" }));
                print(str(web.serve_app_background(addr, 2, setup, web.web_app([web.on_get("/", op)]), fn(n) => ok()) == ok()));
            }
        }
        case err(e) {
            print("err " + e);
        }
    }
}
"""

TCP_ECHO = """import std.bytes;
import std.http;
import std.tcp;

fn main() uses console, file.read, serve {
    let a = args();
    match http.tls(a[0], "certs/cert.pem", "certs/key.pem") {
        case ok(addr) {
            match tcp.listen(addr) {
                case ok(l) {
                    print("ready");
                    for _ in 0..3 {
                        match tcp.accept(l, 10000) {
                            case ok(c) {
                                match tcp.read(c, 100, 5000) {
                                    case ok(b) {
                                        match tcp.write_all(c, bytes.from_text("echo ") + b, 5000) {
                                            case ok() {
                                            }
                                            case err(_) {
                                                print("write failed");
                                            }
                                        }
                                    }
                                    case err(e) {
                                        print("read failed " + tcp.tcp_error_text(e));
                                    }
                                }
                                tcp.close_conn(c);
                            }
                            case err(e) {
                                print("accept err " + tcp.tcp_error_text(e));
                            }
                        }
                    }
                }
                case err(_) {
                    print("listen failed");
                }
            }
        }
        case err(e) {
            print("err " + e);
        }
    }
}
"""


def free_port():
    while True:
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        if port != 8080:
            return port


def put_pair(d, name="a.test"):
    """certs/cert.pem and certs/key.pem from a fixture pair (written to a temporary name, then renamed)."""
    os.makedirs(os.path.join(d, "certs"), exist_ok=True)
    for src, dst in ((name + ".pem", "cert.pem"), (name + ".key", "key.pem")):
        tmp = os.path.join(d, "certs", dst + ".tmp")
        shutil.copy(os.path.join(CERTS, src) if not os.path.isabs(src) else src, tmp)
        os.chmod(tmp, 0o600)
        os.replace(tmp, os.path.join(d, "certs", dst))


class Server:
    def __init__(self, d, source, args, flags=(), port=None, cmd=None, ready=None):
        self.port = port or free_port()
        with open(os.path.join(d, "main.vo"), "w") as f:
            f.write(source)
        argv = cmd or [VO, "run", "--timeout", str(120 * SLOW), *flags, "main.vo", "--", *[
            a.replace("{port}", str(self.port)) for a in args]]
        self.proc = subprocess.Popen(argv, cwd=d, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.err = b""
        self.out = b""
        threading.Thread(target=self._drain, args=(self.proc.stderr, "err"), daemon=True).start()
        threading.Thread(target=self._drain, args=(self.proc.stdout, "out"), daemon=True).start()
        end = time.monotonic() + 20 * SLOW
        while ready and time.monotonic() < end and self.proc.poll() is None and ready not in self.out:
            time.sleep(0.02)  # (a program that counts its connections: no probe connection)
        while not ready and time.monotonic() < end and self.proc.poll() is None:
            try:
                socket.create_connection(("127.0.0.1", self.port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.05)

    def _drain(self, pipe, which):
        for chunk in iter(lambda: pipe.read1(65536), b""):
            setattr(self, which, getattr(self, which) + chunk)

    def stop(self):
        if self.proc.poll() is None:
            self.proc.send_signal(signal.SIGTERM)
        try:
            self.proc.wait(timeout=20 * SLOW)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
        time.sleep(0.05)
        return self.proc.returncode


def context(version=None, ciphers=None):
    ctx = ssl.create_default_context(cafile=CA)
    if version:
        ctx.minimum_version = ctx.maximum_version = version
    if ciphers:
        ctx.set_ciphers(ciphers)
    return ctx


def get(port, path="/", tls=True, version=None, timeout=5):
    """(status, headers without Date, body, the server certificate's DER) of one GET on a new connection."""
    if tls:
        c = http.client.HTTPSConnection("127.0.0.1", port, timeout=timeout * SLOW, context=context(version))
    else:
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=timeout * SLOW)
    try:
        c.request("GET", path)
        r = c.getresponse()
        body = r.read()
        der = c.sock.getpeercert(binary_form=True) if tls else None
        headers = [(k, v) for k, v in r.getheaders() if k.lower() != "date"]
        return r.status, headers, body, der
    finally:
        c.close()


def curl(port, path="/", *opts):
    r = subprocess.run(["curl", "-s", "--max-time", str(10 * SLOW), "--cacert", CA, *opts,
                        f"https://127.0.0.1:{port}{path}"], capture_output=True, timeout=30 * SLOW)
    return r.returncode, r.stdout


def tls_socket(port, version=None, ciphers=None):
    raw = socket.create_connection(("127.0.0.1", port), timeout=5 * SLOW)
    return context(version, ciphers).wrap_socket(raw, server_hostname="127.0.0.1")


def ws_echo(port, messages):
    """A WebSocket over TLS: the upgrade, then each message as a masked text frame, the echo read back."""
    s = tls_socket(port)
    key = "dGhlIHNhbXBsZSBub25jZQ=="
    s.sendall(f"GET /ws HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
              f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
    head = b""
    while b"\r\n\r\n" not in head:
        head += s.recv(1)
    got = []
    for m in messages:
        data = m.encode()
        mask = os.urandom(4)
        s.sendall(bytes([0x81, 0x80 | len(data)]) + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))
        first = s.recv(2)
        n = first[1] & 0x7f
        if n == 126:
            n = struct.unpack(">H", s.recv(2))[0]
        body = b""
        while len(body) < n:
            body += s.recv(n - len(body))
        got.append(body.decode())
    s.close()
    return head.split(b"\r\n")[0], got


def terminators(pid):
    """Pids of the processes named vo-tls under pid (recursively)."""
    found, todo = [], [pid]
    while todo:
        p = todo.pop()
        try:
            with open(f"/proc/{p}/task/{p}/children") as f:
                kids = [int(x) for x in f.read().split()]
        except OSError:
            continue
        for k in kids:
            try:
                with open(f"/proc/{k}/comm") as f:
                    if f.read().strip() == "vo-tls":
                        found.append(k)
            except OSError:
                pass
        todo.extend(kids)
    return found


def workdir():
    return tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "build"))


# ---- serve ----

def group_serve():
    with workdir() as d:
        put_pair(d)
        for kind in ("serve", "workers", "app", "background"):
            plain = Server(d, SERVER, [kind, "plain", "{port}"])
            want = get(plain.port, "/x", tls=False)
            plain.stop()
            s = Server(d, SERVER, [kind, "tls", "{port}"])
            got13 = get(s.port, "/x", version=ssl.TLSVersion.TLSv1_3)
            got12 = get(s.port, "/x", version=ssl.TLSVersion.TLSv1_2)
            code, body = curl(s.port, "/x")
            t = len(terminators(s.proc.pid))
            s.stop()
            same = got13[:3] == want[:3] and got12[:3] == want[:3] and code == 0 and body == want[2]
            case(f"serve/{kind}", same, f"plain {want[:3]}, tls1.3 {got13[:3]}, tls1.2 {got12[:3]}, curl {code} "
                 f"{body!r}; {s.err[-400:]!r}")
            expect = {"serve": 1, "workers": 4, "app": 2, "background": 2}[kind]
            expect = max(1, min(expect, os.cpu_count() or 1, 4))
            case(f"serve/{kind}-terminators", t == expect, f"{t} terminators, expected {expect}")

        s = Server(d, SERVER, ["workers", "tls", "{port}"])
        code, body = curl(s.port, "/events", "-N")
        events = [line for line in body.decode(errors="replace").splitlines() if line.startswith("data:")]
        case("serve/events", events == ["data: event 0", "data: event 1", "data: event 2"], f"{code} {body!r}")
        try:
            status, echoed = ws_echo(s.port, ["a", "b", "c"])
        except OSError as e:
            status, echoed = repr(e), []
        case("serve/websocket", b"101" in status and echoed == ["echo a", "echo b", "echo c"], f"{status} {echoed}")
        s.stop()

        out = os.path.join(d, "app")
        b = subprocess.run([VO, "build", "-o", out, "main.vo"], cwd=d, capture_output=True, text=True, timeout=120)
        port = free_port()
        s = Server(d, SERVER, [], port=port, cmd=[out, "serve", "tls", str(port)])
        got = get(port, "/built") if b.returncode == 0 else None
        s.stop()
        case("serve/built-executable", got and got[0] == 200 and got[2] == b"hello /built", f"{b.stderr[-300:]} {got}")


# ---- refuse ----

def group_refuse():
    with workdir() as d:
        put_pair(d)
        s = Server(d, SERVER, ["workers", "tls", "{port}"])
        # plain HTTP to the TLS port: closed without a response
        with socket.create_connection(("127.0.0.1", s.port), timeout=5) as c:
            c.sendall(b"GET / HTTP/1.1\r\nHost: x\r\n\r\n")
            try:
                answer = c.recv(100)
            except OSError:
                answer = b""
        case("refuse/plain-http", not answer.startswith(b"HTTP/"), f"{answer!r}")
        bad = {}
        for name, version, ciphers in (("tls1.1", ssl.TLSVersion.TLSv1_1, "DEFAULT:@SECLEVEL=0"),
                                       ("not-forward-secret", ssl.TLSVersion.TLSv1_2, "AES128-SHA256")):
            try:
                tls_socket(s.port, version, ciphers).close()
                bad[name] = "handshake succeeded"
            except (ssl.SSLError, OSError):
                pass
        case("refuse/weak", not bad, f"{bad}")
        idle = [socket.create_connection(("127.0.0.1", s.port)) for _ in range(200)]
        slow = []
        for i in range(100 if not QUICK else 20):
            t = time.monotonic()
            try:
                ok = get(s.port, f"/{i}")[0] == 200
            except OSError:
                ok = False
            took = time.monotonic() - t
            if not ok or took > 1 * SLOW:
                slow.append((i, ok, round(took, 2)))
        for c in idle:
            c.close()
        s.stop()
        case("refuse/idle-handshakes", not slow, f"{slow[:5]}")


# ---- renew ----

def group_renew():
    clients = 50 if not QUICK else 3  # (--quick runs beside other timed suites: a light load)
    with workdir() as d:
        put_pair(d, "a.test")
        s = Server(d, SERVER, ["workers", "tls", "{port}"])
        first = get(s.port)[3]
        stop = threading.Event()
        failed = []

        def load():
            while not stop.is_set():
                try:
                    if get(s.port)[0] != 200:
                        failed.append("status")
                except OSError as e:
                    failed.append(repr(e))
                if QUICK:
                    time.sleep(0.05)

        threads = [threading.Thread(target=load, daemon=True) for _ in range(clients)]
        for t in threads:
            t.start()
        put_pair(d, "a.test-ecdsa")
        t0 = time.monotonic()
        second = first
        while time.monotonic() - t0 < 60 * SLOW and second == first:
            time.sleep(0.5)
            second = get(s.port)[3]
        took = time.monotonic() - t0
        case("renew/new-pair", second != first and took <= 60 * SLOW, f"after {took:.0f} s: changed {second != first}")
        with open(os.path.join(d, "certs", "cert.pem.tmp"), "w") as f:  # half a PEM file
            f.write(open(os.path.join(CERTS, "a.test.pem")).read()[:300])
        os.replace(os.path.join(d, "certs", "cert.pem.tmp"), os.path.join(d, "certs", "cert.pem"))
        end = time.monotonic() + 30 * SLOW
        while time.monotonic() < end and b"tls_reload_refused" not in s.err:
            time.sleep(0.5)
        still = get(s.port)[3] == second
        case("renew/broken-refused", b"tls_reload_refused" in s.err and still, f"{s.err[-400:]!r} still {still}")
        put_pair(d, "a.test")
        end = time.monotonic() + 30 * SLOW
        while time.monotonic() < end and (get(s.port)[3] != first or b"tls_reloaded" not in s.err):
            time.sleep(0.5)  # (each terminator looks at the files on its own; the first one logs)
        case("renew/good-again", get(s.port)[3] == first and b"tls_reloaded" in s.err, f"{s.err[-400:]!r}")
        stop.set()
        for t in threads:
            t.join(10)
        s.stop()
        case("renew/no-failed-request", not failed, f"{len(failed)} failed: {failed[:3]}")


# ---- warn ----

def openssl(*args, cwd):
    subprocess.run(["openssl", *args], cwd=cwd, check=True, capture_output=True)


def expiring_pair(d, days):
    """certs/cert.pem and key.pem: a leaf for 127.0.0.1 valid for `days` days, from a fresh authority."""
    c = os.path.join(d, "certs")
    os.makedirs(c, exist_ok=True)
    openssl("req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-days", "30",
            "-subj", "/CN=warn-ca", "-keyout", "ca.key", "-out", "ca.pem", cwd=c)
    openssl("req", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-subj", "/CN=127.0.0.1",
            "-keyout", "key.pem", "-out", "leaf.csr", cwd=c)
    with open(os.path.join(c, "ext"), "w") as f:
        f.write("subjectAltName=IP:127.0.0.1\n")
    openssl("x509", "-req", "-in", "leaf.csr", "-CA", "ca.pem", "-CAkey", "ca.key", "-days", str(days),
            "-extfile", "ext", "-out", "cert.pem", cwd=c)
    os.chmod(os.path.join(c, "key.pem"), 0o600)


def group_warn():
    with workdir() as d:
        put_pair(d)
        os.chmod(os.path.join(d, "certs", "key.pem"), 0o644)
        s = Server(d, SERVER, ["serve", "tls", "{port}"])
        time.sleep(0.3 * SLOW)
        s.stop()
        case("warn/key-readable", b"tls_key_readable" in s.err and b"644" in s.err, f"{s.err[-400:]!r}")
    with workdir() as d:
        expiring_pair(d, 3)
        s = Server(d, SERVER, ["serve", "tls", "{port}"])
        time.sleep(0.3 * SLOW)
        s.stop()
        case("warn/expiring", b"tls_expiring" in s.err, f"{s.err[-400:]!r}")


# ---- secret ----

def windows(blob, n=9):
    return {blob[i:i + n] for i in range(0, len(blob) - n + 1)}


def group_secret():
    runs = 1000 if not QUICK else 20
    key_pem = open(os.path.join(CERTS, "a.test.key"), "rb").read()
    der = subprocess.run(["openssl", "pkey", "-in", os.path.join(CERTS, "a.test.key"), "-outform", "DER"],
                         capture_output=True, check=True).stdout
    secret = windows(der) | windows(b"".join(key_pem.split(b"\n")[1:-2]))
    leaks = []
    with workdir() as d:
        put_pair(d)
        for i in range(runs):
            s = Server(d, SERVER, ["serve", "tls", "{port}"], flags=("--record", "r.jsonl", "--trace", "t.jsonl"))
            for _ in range(3):
                get(s.port, "/p")
            s.stop()
            seen = s.out + s.err + open(os.path.join(d, "r.jsonl"), "rb").read() + open(os.path.join(d, "t.jsonl"), "rb").read()
            if any(w in seen for w in secret):
                leaks.append(i)
                break
        case("secret/no-key-bytes", not leaks, f"key bytes found in run {leaks}")
        os.rename(os.path.join(d, "certs"), os.path.join(d, "certs-away"))
        p = subprocess.run([VO, "replay", "r.jsonl"], cwd=d, capture_output=True, timeout=60 * SLOW)
        case("secret/replay-without-files", p.returncode == s.proc.returncode and p.stdout == s.out,
             f"{p.returncode} vs {s.proc.returncode}; {p.stdout[-200:]!r} vs {s.out[-200:]!r}; {p.stderr[-300:]!r}")


# ---- speed ----

def group_speed():
    if QUICK:  # (make test runs --quick beside other timed suites: no load test there)
        print("https_serve: speed skipped with --quick")
        return
    with workdir() as d:
        put_pair(d)
        n = 2000 if not QUICK else 300

        def rate(tls, port):
            done = []

            def one():
                c = (http.client.HTTPSConnection("127.0.0.1", port, context=context()) if tls
                     else http.client.HTTPConnection("127.0.0.1", port))
                for _ in range(n // 4):
                    c.request("GET", "/k")
                    c.getresponse().read()
                c.close()
                done.append(1)
            t = time.monotonic()
            ts = [threading.Thread(target=one) for _ in range(4)]
            for x in ts:
                x.start()
            for x in ts:
                x.join()
            return n / (time.monotonic() - t)
        plain = Server(d, SERVER, ["workers", "plain", "{port}"])
        p = rate(False, plain.port)
        plain.stop()
        s = Server(d, SERVER, ["workers", "tls", "{port}"])
        t = rate(True, s.port)
        r = subprocess.run(["openssl", "s_time", "-connect", f"127.0.0.1:{s.port}", "-new", "-time", "3",
                            "-CAfile", CA], capture_output=True, text=True, timeout=60)
        hs = [line for line in r.stdout.splitlines() if "connections/user sec" in line]
        rss = []
        for pid in terminators(s.proc.pid):
            with open(f"/proc/{pid}/status") as f:
                rss += [int(line.split()[1]) // 1024 for line in f if line.startswith("VmRSS")]
        s.stop()
        print(f"https_serve: kept connections {t:.0f}/s over TLS, {p:.0f}/s plain ({t / p:.0%}); "
              f"handshakes: {hs[:1]}; terminators' resident memory {rss} MiB")
        if not EMULATED and not QUICK:
            case("speed/kept-connections", t >= 0.7 * p, f"{t:.0f} vs {p:.0f}")


# ---- tcp ----

def group_tcp():
    with workdir() as d:
        put_pair(d)
        s = Server(d, TCP_ECHO, ["{port}"], ready=b"ready")
        got = []
        c = tls_socket(s.port)
        c.sendall(b"one")
        got.append(c.recv(100))
        c.close()
        with socket.create_connection(("127.0.0.1", s.port), timeout=5) as p:
            p.sendall(b"plain\r\n\r\n")
            try:
                p.recv(100)
            except OSError:
                pass
        c = tls_socket(s.port)
        c.sendall(b"two")
        got.append(c.recv(100))
        c.close()
        s.proc.wait(timeout=30 * SLOW)
        out = s.out.decode()
        # spec 129: accept returns at once; the plain client's handshake fails in its first read
        case("tcp/echo", got == [b"echo one", b"echo two"] and "read failed TLS failed" in out, f"{got} {out!r} {s.err[-300:]!r}")


GROUPS = {"serve": group_serve, "refuse": group_refuse, "renew": group_renew, "warn": group_warn,
          "secret": group_secret, "speed": group_speed, "tcp": group_tcp}


def main():
    names = list(GROUPS)
    if "--group" in sys.argv:
        names = [sys.argv[sys.argv.index("--group") + 1]]
    os.makedirs(os.path.join(ROOT, "build"), exist_ok=True)
    for name in names:
        GROUPS[name]()
    if failures:
        print(f"https_serve: {len(failures)} of {cases} checks failed")
        sys.exit(1)
    print(f"https_serve: {cases} checks passed ({', '.join(names)})")


if __name__ == "__main__":
    main()
