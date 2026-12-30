#!/usr/bin/env python3
"""Spec 153: http.fetch, in a network of its own where every address is this machine (`unshare -rnm`; left out where that is
not allowed). A name server here gives the answers, and web servers on ports 80, 443 and 8080 write down the address each
connection was made to, so a connection to a refused address would succeed, and be seen.

ranges     the first and last address of every refused range, and the public ones next to it (FR-002)
inside     addresses by name, by /etc/hosts, in odd spellings, by redirect, and a name that changes its answer (story 1)
limits     redirects, headers, the deadline, max_bytes, schemes, ports, the net scope (story 2)
replay     a recorded run is replayed with the servers gone
random     10,000 random URLs with random DNS answers: no connection to a refused address, in the servers' notes and, where
           there is strace, in the program's system calls (SC-002)

Usage: tests/fetch.py [--quick] [--group NAME]    (VO_BIN names another build; SLOW=N allows N times the time)
"""
import base64
import ipaddress
import json
import os
import random
import re
import shutil
import socket
import socketserver
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN", os.path.join(ROOT, "bin", "vo"))
SLOW = float(os.environ.get("SLOW", "1"))

# (IANA's registry of special-purpose IPv4 addresses, read 2026-12-30, and multicast; written apart from src/net.c's list)
REFUSED = [ipaddress.ip_network(n) for n in (
    "0.0.0.0/8", "10.0.0.0/8", "100.64.0.0/10", "127.0.0.0/8", "169.254.0.0/16", "172.16.0.0/12", "192.0.0.0/24", "192.0.2.0/24",
    "192.88.99.0/24", "192.168.0.0/16", "198.18.0.0/15", "198.51.100.0/24", "203.0.113.0/24", "224.0.0.0/4", "240.0.0.0/4")]

PROGRAM = """import std.bytes;
import std.fs;
import std.http;
import std.json;

record Ask {
    url: str;
    names: list[str];
    max_bytes: int;
    deadline_ms: int;
    max_redirects: int;
    allow_http: bool;
    allow_private: bool;
}

record Got {
    error: str;
    url: str;
    status: int;
    body: str;
    complete: bool;
}

fn main() -> result[void] uses console, file.read("./"), net SCOPE {
    try fs.each_line("asks.txt", fn(line) {
        let a: Ask = try json.from_json(try json.parse_json(line));
        let options = new http.FetchOptions {
            headers: map(a.names, fn(n) => new http.Header { name: n, value: "v" }),
            max_bytes: a.max_bytes,
            deadline_ms: a.deadline_ms,
            max_redirects: a.max_redirects,
            allow_http: a.allow_http,
            allow_private: a.allow_private
        };
        match http.fetch(a.url, options) {
            case ok(g) {
                print(json.encode(new Got { error: "", url: g.url, status: g.status, body: bytes.to_base64(g.body), complete: g.complete }));
            }
            case err(m) {
                print(json.encode(new Got { error: m, url: "", status: 0, body: "", complete: false }));
            }
        }
        return ok(true);
    });
    return ok();
}
"""

failures = 0
cases = 0


def case(name, ok, detail=""):
    global failures, cases
    cases += 1
    if not ok:
        failures += 1
        print(f"FAIL {name}: {detail}"[:500])


def refused(address):
    return any(ipaddress.ip_address(address) in n for n in REFUSED)


# ---- the name server: NAMES gives a name's addresses, one for each question, the last for the rest ----

NAMES = {}
asked = []


class Dns(socketserver.BaseRequestHandler):
    def handle(self):
        q, sock = self.request
        at, labels = 12, []
        while q[at]:
            labels.append(q[at + 1:at + 1 + q[at]].decode("latin-1"))
            at += q[at] + 1
        name = ".".join(labels).lower()
        asked.append(name)
        found = NAMES.get(name)
        m = re.fullmatch(r"r(\d+)-(\d+)-(\d+)-(\d+)\.example", name)
        if m:
            found = [".".join(m.groups())]
        end = at + 5
        if not found:
            sock.sendto(q[:2] + b"\x81\x83" + q[4:6] + bytes(6) + q[12:end], self.client_address)
            return
        address = found.pop(0) if len(found) > 1 else found[0]
        # (a second, private address in the answer: the one that is dialed must be the one that was checked)
        rows = b"".join(b"\xc0\x0c\0\1\0\1\0\0\0\0\0\4" + socket.inet_aton(a) for a in address.split("+"))
        sock.sendto(q[:2] + b"\x81\x80" + q[4:6] + struct.pack(">HHH", len(address.split("+")), 0, 0) + q[12:end] + rows, self.client_address)


# ---- the web servers ----

seen = []  # (address, port, path, header names)


class Web(socketserver.StreamRequestHandler):
    def handle(self):
        address, port = self.request.getsockname()
        try:
            self.request.settimeout(20)
            line = self.rfile.readline().decode("latin-1").split(" ")
            names = []
            while (h := self.rfile.readline().strip()):
                names.append(h.split(b":")[0].decode().lower())
            path = line[1] if len(line) > 1 else ""
            seen.append((address, port, path, names))
            self.answer(path)
        except OSError:
            pass

    def answer(self, path):
        w = self.wfile.write
        to = re.match(r"/to/(\d+)/(.*)", path)
        if to:
            w(f"HTTP/1.1 {to[1]} X\r\nLocation: {to[2]}\r\nContent-Length: 1000000\r\n\r\n".encode())  # (a body that never comes)
            time.sleep(0.5)
        elif path.startswith("/hops/"):
            n = int(path[6:])
            w((f"HTTP/1.1 302 X\r\nLocation: {n - 1}\r\n" if n else "HTTP/1.1 200 OK\r\n").encode() + b"Content-Length: 4\r\n\r\npage")
        elif path == "/nowhere":
            w(b"HTTP/1.1 302 X\r\nContent-Length: 0\r\n\r\n")
        elif path == "/slow":
            w(b"HTTP/1.1 200 OK\r\nContent-Length: 100000\r\n\r\n")
            for _ in range(int(20 * SLOW)):
                w(b"x")
                time.sleep(0.2)
        elif path == "/slow_head":
            for b in b"HTTP/1.1 200 OK\r\nX: " + b"1" * int(20 * SLOW) + b"\r\n\r\n":
                w(bytes([b]))
                time.sleep(0.1)
        elif path == "/crumbs":  # never a wait, and one byte of body for each KiB sent
            w(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n")
            while True:
                w((b"1;" + b"x" * 1000 + b"\r\nx\r\n") * 64)
        elif path == "/endless":
            w(b"HTTP/1.1 200 OK\r\n\r\n")
            while True:
                w(b"abcdefgh" * 512)
        elif path == "/small_chunks":
            w(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n" + b"".join(b"1\r\n%c\r\n" % (97 + i % 26) for i in range(5000)) + b"0\r\n\r\n")
        elif path == "/cut":
            w(b"HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc")
        elif path == "/304":
            w(b"HTTP/1.1 304 X\r\nLocation: /x\r\n\r\n")
        elif path == "/404":
            w(b"HTTP/1.1 404 X\r\nContent-Length: 2\r\n\r\nno")
        else:
            w(b"HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\npage")


class Server(socketserver.ThreadingTCPServer):
    daemon_threads = True
    allow_reuse_address = True
    request_queue_size = 100
    tls = None
    flood = None  # on 93.184.216.36: TLS session tickets without end, so that a reader need never wait

    def handle_error(self, request, address):
        pass

    def finish_request(self, request, address):
        if self.tls:
            to = request.getsockname()
            try:
                request = (self.flood if to[0] == "93.184.216.36" else self.tls).wrap_socket(request, server_side=True)
            except (OSError, ssl.SSLError):
                seen.append((*to, "(no TLS)", []))
                return
        super().finish_request(request, address)


def certificates(d):
    def run(*a):
        subprocess.run(["openssl", *a], cwd=d, check=True, capture_output=True)
    run("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", "ca.key", "-out", "ca.pem", "-days", "30", "-subj", "/CN=fetch test CA")
    run("req", "-newkey", "rsa:2048", "-nodes", "-keyout", "web.key", "-out", "web.csr", "-subj", "/CN=web")
    with open(os.path.join(d, "ext"), "w") as f:
        f.write("subjectAltName=DNS:*.example\nbasicConstraints=CA:FALSE\n")
    run("x509", "-req", "-in", "web.csr", "-CA", "ca.pem", "-CAkey", "ca.key", "-CAcreateserial", "-days", "30", "-extfile", "ext", "-out", "web.pem")


def start(d):
    certificates(d)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(os.path.join(d, "web.pem"), os.path.join(d, "web.key"))
    flood = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    flood.load_cert_chain(os.path.join(d, "web.pem"), os.path.join(d, "web.key"))
    flood.num_tickets = 1 << 30
    dns = socketserver.UDPServer(("127.0.0.1", 53), Dns)
    threading.Thread(target=dns.serve_forever, daemon=True).start()
    for port in (80, 443, 8080):
        s = Server(("0.0.0.0", port), Web)
        s.tls = ctx if port == 443 else None
        s.flood = flood
        threading.Thread(target=s.serve_forever, daemon=True).start()


def fetch(d, asks, scope="", options=(), wrap=()):
    """What the program got for each ask, and what the servers and the name server saw meanwhile."""
    base = {"names": [], "max_bytes": 100000, "deadline_ms": int(5000 * SLOW), "max_redirects": 5, "allow_http": True, "allow_private": False}
    with open(os.path.join(d, "asks.txt"), "w") as f:
        f.writelines(json.dumps({**base, **a}) + "\n" for a in asks)
    with open(os.path.join(d, "f.vo"), "w") as f:
        f.write(PROGRAM.replace("net SCOPE", "net" + scope))
    seen.clear()
    asked.clear()
    r = subprocess.run([*wrap, VO, "run", "--timeout", str(int(300 * SLOW)), "--ca-file", "ca.pem", *options, "f.vo"], cwd=d, capture_output=True, text=True)
    out = [json.loads(x) for x in r.stdout.splitlines()]
    case("the program ran", r.returncode == 0 and len(out) == len(asks), f"{r.returncode} {len(out)} lines {r.stderr[:400]}")
    for o in out:
        o["body"] = base64.b64decode(o["body"])
    for address, port, path, _ in seen:
        if not any(a.get("allow_private") for a in asks):
            case("no refused address was reached", not refused(address), f"{address}:{port}{path}")
    return out


def one(d, url, scope="", **ask):
    out = fetch(d, [{"url": url, **ask}], scope)
    return out[0] if out else {"error": "?", "url": "", "status": 0, "body": b"", "complete": False}


def group_ranges(d, quick):
    inside, beside = [], []
    for n in REFUSED:
        inside += [n[0], n[-1]]
        beside += [a for a in ((n[0] - 1) if int(n[0]) else None, (n[-1] + 1) if int(n[-1]) < 2 ** 32 - 1 else None) if a and not refused(a)]
    for how, name in (("by address", "{}"), ("by name", "r{}.example")):
        def url(a):
            return f"http://{name.format(str(a).replace('.', '-') if 'example' in name else a)}/"
        for a, o in zip(inside, fetch(d, [{"url": url(a)} for a in inside])):
            case(f"ranges/{a} {how}", o["error"].endswith("does not lead to a public address"), o)
        case(f"ranges/nothing was reached {how}", not seen, seen[:3])
        out = fetch(d, [{"url": url(a)} for a in beside])
        for a, o, s in zip(beside, out, seen):
            case(f"ranges/{a} {how}", o["body"] == b"page" and s[0] == str(a), (o, s))
    print(f"  ranges: {len(inside)} refused addresses, {len(beside)} public ones beside them")


def group_inside(d, quick):
    NAMES.update({
        "local.example": ["127.0.0.1"], "metadata.example": ["169.254.169.254"], "public.example": ["93.184.216.34"], "localhost": ["127.0.0.1"],
        "2130706433": ["127.0.0.1"], "127.1": ["127.0.0.1"], "0x7f000001": ["127.0.0.1"], "0x7f.0.0.1": ["127.0.0.1"],
        "two.example": ["10.0.0.1+93.184.216.34"], "other.example": ["93.184.216.34+10.0.0.1"]})
    no = "does not lead to a public address"
    for scheme in ("http", "https"):
        for host in ("local.example", "metadata.example", "LOCAL.example", "hosted.example", "localhost", "2130706433", "127.1", "0x7f000001",
                     "0x7f.0.0.1", "127.0.0.1", "127.000.000.001", "two.example"):
            o = one(d, f"{scheme}://{host}/")
            case(f"inside/{scheme} {host}", o["error"].endswith(no) and not seen, (o, seen))
        for host in ("[::1]", "[::ffff:127.0.0.1]", "me@public.example", "public.example@127.0.0.1", "public.example\\@127.0.0.1", "public.example#@127.0.0.1:1/", "", "a b"):
            o = one(d, f"{scheme}://{host}/")
            case(f"inside/{scheme} {host}", (o["error"] != "" and not seen) or (seen and seen[0][0] == "93.184.216.34"), (o, seen))
    o = one(d, "https://other.example/")
    case("inside/the first of two addresses", o["body"] == b"page" and [s[0] for s in seen] == ["93.184.216.34"], (o, seen))
    for to in ("https://local.example/", "https://127.0.0.1/", "//metadata.example/latest", "https://hosted.example/"):
        for status in (301, 302, 303, 307, 308):
            o = one(d, f"https://public.example/to/{status}/{to}")
            case(f"inside/a redirect {status} to {to}", o["error"].endswith(no) and len(seen) == 1, (o, seen))
    NAMES["flip.example"] = ["93.184.216.34", "127.0.0.1"]
    o = one(d, "https://flip.example/")
    case("inside/one lookup for a connection", o["body"] == b"page" and asked == ["flip.example"], (o, asked))
    NAMES["flip.example"] = ["93.184.216.34", "127.0.0.1"]
    o = one(d, "https://flip.example/hops/1")
    case("inside/a name that changes", o["error"].endswith(no) and len(seen) == 1 and len(asked) == 2, (o, seen, asked))
    o = one(d, "http://127.0.0.1:8080/", allow_private=True)
    case("inside/allow_private", o["body"] == b"page" and seen[0][0] == "127.0.0.1", (o, seen))
    print("  inside: names, spellings, redirects, changing answers")


def group_limits(d, quick):
    NAMES.update({"a.example": ["93.184.216.34"], "b.example": ["93.184.216.35"]})
    a = "https://a.example"

    def error(name, want, url, **ask):
        o = one(d, url, **ask)
        case(f"limits/{name}", want in o["error"] and want != "", o)
        return o

    o = one(d, a + "/hops/2", max_redirects=3)
    case("limits/two redirects", (o["url"], o["status"], o["body"], o["complete"]) == (a + "/hops/0", 200, b"page", True), o)
    o = one(d, a + "/hops/2", max_redirects=2)
    case("limits/exactly as many", o["body"] == b"page", o)
    error("one too many", "more than 1 redirects", a + "/hops/2", max_redirects=1)
    case("limits/and no request more", len(seen) == 2, seen)
    error("none", "more than 0 redirects", a + "/hops/1", max_redirects=0)
    error("a loop", "more than 10 redirects", a + "/to/302//to/302/https://a.example/hops/90", max_redirects=10)
    error("no Location", "a redirect without a Location", a + "/nowhere")
    error("a bad Location", "bad host", a + "/to/302/https://")
    error("to http", "from https to http is not followed", a + "/to/302/http://b.example/")
    error("http", "only https:// is fetched", "http://a.example/", allow_http=False)
    error("another port", "only the usual port", "http://a.example:8080/")
    error("another port by redirect", "only the usual port", a + "/to/302/https://b.example:8443/")
    error("another scheme", "not an http:// or https:// URL", "file:///etc/passwd")
    error("another scheme by redirect", "not an http:// or https:// URL", a + "/to/302/ftp://b.example/")
    for path, status, body in (("/304", 304, b""), ("/404", 404, b"no")):
        o = one(d, a + path)
        case(f"limits{path} is an answer", (o["status"], o["body"], o["complete"], o["error"]) == (status, body, True, ""), o)
    error("a body cut short", "ended early", a + "/cut")
    NAMES["a.wrong.example"] = ["93.184.216.34"]
    error("a certificate for another host", "certificate", "https://a.wrong.example/")
    case("limits/and nothing was sent to it", [s[2] for s in seen] in ([], ["(no TLS)"]), seen)

    for path in ("/slow", "/slow_head", "/crumbs", "/to/302//slow"):
        start = time.time()
        o = one(d, a + path, deadline_ms=int(1000 * SLOW), max_bytes=16777216)
        took = time.time() - start
        case(f"limits/the deadline on {path}", "time limit" in o["error"] and took < 2.5 * SLOW, f"{took:.2f} s {str(o)[:200]}")
    # each read takes a millisecond longer, so that the server is always ahead: else the program waits now and then
    NAMES["tickets.example"] = ["93.184.216.36"]
    ms = int(2000 * SLOW)
    slower = ("strace", "-f", "-o", "/dev/null", "-e", "trace=recvfrom", "-e", "inject=recvfrom:delay_enter=1000") if shutil.which("strace") else ()
    out = fetch(d, [{"url": "https://tickets.example/", "deadline_ms": ms}], wrap=(*slower, "timeout", "-s", "KILL", str(ms // 200)))
    case("limits/the deadline on endless session tickets", out and out[0]["error"] == "the time limit passed", out)
    for n in (1, 4096, 100001):
        o = one(d, a + "/endless", max_bytes=n)
        case(f"limits/an endless body, {n} bytes", o["body"] == (b"abcdefgh" * (n // 8 + 1))[:n] and not o["complete"], str(o)[:200])
    for n, complete in ((3, False), (4, True), (5, True)):
        o = one(d, a + "/", max_bytes=n)
        case(f"limits/max_bytes {n} of 4", o["body"] == b"page"[:n] and o["complete"] == complete, o)
    o = one(d, a + "/small_chunks")
    case("limits/chunks of one byte", o["body"] == bytes(97 + i % 26 for i in range(5000)) and o["complete"], str(o)[:200])

    names = ["Accept", "Authorization", "Cookie", "X-Api-Key", "Session-Id", "accessToken"]
    secret = {"authorization", "cookie", "x-api-key", "session-id", "accesstoken"}
    for to, kept in (("https://b.example/", False), ("/x", True), ("https://a.example/x", True)):
        o = one(d, a + "/to/302/" + to, names=names)
        got = [set(s[3]) & (secret | {"accept"}) for s in seen]
        case(f"limits/headers to {to}", got == [secret | {"accept"}, (secret if kept else set()) | {"accept"}], (o, got))
    o = one(d, "https://a.example/to/302/https://b.example/to/302/https://a.example/x", names=names)
    case("limits/headers do not come back", [bool(set(s[3]) & secret) for s in seen] == [True, False, False], seen)
    o = one(d, "http://a.example/to/302/https://a.example/x", names=names)
    case("limits/headers to another scheme", [bool(set(s[3]) & secret) for s in seen] == [True, False], seen)

    scope = '("a.example", "93.184.216.34:80")'
    o = one(d, a + "/", scope)
    case("limits/in the scope", o["body"] == b"page", o)
    for url in ("https://b.example/", a + "/to/302/https://b.example/"):
        o = one(d, url, scope)
        case(f"limits/outside the scope {url}", "outside the program's `net` scope" in o["error"] and "b.example" not in asked, (o, asked))
    print("  limits: redirects, deadline, size, headers, scope")


def group_replay(d, quick):
    NAMES.update({"a.example": ["93.184.216.34"], "local.example": ["127.0.0.1"]})
    asks = [{"url": "https://a.example/hops/2"}, {"url": "https://a.example/to/302/https://local.example/"}, {"url": "https://a.example/endless", "max_bytes": 5000}]
    first = fetch(d, asks, options=("--record", "r.jsonl"))
    seen.clear()
    asked.clear()
    r = subprocess.run([VO, "replay", "r.jsonl"], cwd=d, capture_output=True, text=True)
    again = [{**o, "body": base64.b64decode(o["body"])} for o in map(json.loads, r.stdout.splitlines())]
    case("replay/the same answers", first == again, (str(first)[:200], str(again)[:200], r.stderr[:300]))
    case("replay/no connection and no question", not seen and not asked, (seen, asked))
    print("  replay: three fetches")


def group_random(d, quick):
    rnd = random.Random(153)
    count = 1000 if quick else 10000
    ends = [int(a) for n in REFUSED for a in (n[0], n[-1])]

    def address():
        n = rnd.choice(ends) + rnd.randint(-2, 2) if rnd.random() < 0.6 else rnd.randrange(2 ** 32)
        return str(ipaddress.ip_address(n % 2 ** 32))

    def host():
        a = address()
        parts = a.split(".")
        return rnd.choice([a, "r" + a.replace(".", "-") + ".example", "R" + a.replace(".", "-") + ".EXAMPLE", str(int(ipaddress.ip_address(a))),
                           "0" + a, a + ".", ".".join(parts[:3]), f"[::ffff:{a}]", f"public.example@{a}", hex(int(ipaddress.ip_address(a)))])

    def url():
        return "http://" + host() + rnd.choice(["", ":80", ":8080", ":080"]) + "/"
    asks = [{"url": url() + (f"to/302/{url()}" if rnd.random() < 0.3 else "x"), "deadline_ms": int(3000 * SLOW)} for _ in range(count)]
    trace = os.path.join(d, "trace")
    wrap = ("strace", "-f", "-e", "trace=connect,sendto", "-o", trace) if shutil.which("strace") else ()
    out = fetch(d, asks, wrap=wrap)
    reached = len(seen)
    dialed = 0
    if wrap:
        for m in re.finditer(r'connect\(\d+, \{sa_family=AF_INET, sin_port=htons\((\d+)\), sin_addr=inet_addr\("([\d.]+)"\)', open(trace).read()):
            if m[1] == "53" and m[2] == "127.0.0.1":
                continue  # (the name server)
            dialed += 1
            case("random/a refused address was dialed", not refused(m[2]), m[0])
        case("random/something was dialed", dialed > count / 10, dialed)
    print(f"  random: {count} URLs, {sum(not o['error'] for o in out)} fetched, {reached} connections, {dialed} in the system calls")


GROUPS = {"ranges": group_ranges, "inside": group_inside, "limits": group_limits, "replay": group_replay, "random": group_random}


def main():
    if "--inside" not in sys.argv:
        if subprocess.run(["unshare", "-rnm", "true"], capture_output=True).returncode:
            print("fetch: left out, `unshare -rnm` is not allowed here")
            return 0
        return subprocess.run(["unshare", "-rnm", sys.executable, os.path.abspath(__file__), "--inside", *sys.argv[1:]]).returncode
    groups = [sys.argv[sys.argv.index("--group") + 1]] if "--group" in sys.argv else list(GROUPS)
    with tempfile.TemporaryDirectory() as d:
        for path, text in (("/etc/resolv.conf", "nameserver 127.0.0.1\n"), ("/etc/hosts", "10.0.0.5 hosted.example\n")):
            mine = os.path.join(d, os.path.basename(path))
            with open(mine, "w") as f:
                f.write(text)
            subprocess.run(["mount", "--bind", mine, os.path.realpath(path)], check=True)
        subprocess.run(["ip", "link", "set", "lo", "up"], check=True)
        subprocess.run(["ip", "route", "add", "local", "default", "dev", "lo"], check=True)
        start(d)
        for g in groups:
            GROUPS[g](d, "--quick" in sys.argv)
    print(f"fetch: {len(groups)} groups, {cases} cases, {failures} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
