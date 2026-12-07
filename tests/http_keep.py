#!/usr/bin/env python3
"""std.http keeps a connection for the next request to the same host (src/net.c net_exchange): one
vo program against a local server that keeps connections and says, in each answer, which connection
(in the order accepted) and which request on it this was. Run over plain HTTP, then over HTTPS (a
certificate of tests/tls/certs/).

What is checked: a GET reuses a kept connection; another method a proven one (two requests carried,
the server answered `Connection: keep-alive`, or, spec 080, it stayed open 50 ms after its answer:
a POST waits for that rather than opening a connection, so POSTs alone keep connections too); a
connection the server closes after its answer without saying so is not proven, and the next POST
goes, once, on a new one; chunked and 1xx answers leave the connection usable; a kept connection the
server closes instead of answering is retried for GET and an err for POST, also when the server
resets it after reading the request (bug sweep 2, finding 16: the POST was sent again and carried
out twice); a connection is not used after 4 s. Part of `make test` (about 6 s).
"""
import os
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import threading

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
CERTS = os.path.join(ROOT, "tests", "tls", "certs")

PROGRAM = """import std.http;
import std.time;

fn show(r: result[http.Response]) uses console {
    match r {
        case ok(x) {
            print(str(x.status) + " " + x.body);
        }
        case err(e) {
            print("err " + e);
        }
    }
}

fn main() uses console, net("{HOST}"), clock {
    let u = "{URL}";
    show(http.get(u + "/a"));
    show(http.get(u + "/b"));
    show(http.post(u + "/p", "text/plain", "hi"));
    show(http.get(u + "/chunked"));
    show(http.get(u + "/early"));
    show(http.get(u + "/c"));
    show(http.get(u + "/drop"));
    show(http.get(u + "/d"));
    show(http.post(u + "/drop", "text/plain", "x"));
    show(http.post(u + "/once", "text/plain", ""));
    show(http.post(u + "/first", "text/plain", ""));
    show(http.post(u + "/second", "text/plain", ""));
    show(http.post(u + "/ka", "text/plain", ""));
    show(http.post(u + "/third", "text/plain", ""));
    show(http.post(u + "/reset", "text/plain", "charge"));
    time.sleep(4500);
    show(http.get(u + "/late"));
}
"""

# conn N: the Nth connection accepted; n: the request's number on it
WANT = """200 GET /a conn 1 n 1
200 GET /b conn 1 n 2
200 POST /p conn 1 n 3
200 abcde
200 later
200 GET /c conn 1 n 6
200 GET /drop conn 2 n 1
200 GET /d conn 2 n 2
err the connection to {HOST} failed while reading
200 POST /once conn 3 n 1
200 POST /first conn 4 n 1
200 POST /second conn 4 n 2
200 POST /ka conn 4 n 3
200 POST /third conn 4 n 4
err the connection to {HOST} failed while reading
200 GET /late conn 5 n 1
"""


class Server:
    def __init__(self, tls):
        self.conns = 0
        self.sock = socket.socket()
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(50)
        self.port = self.sock.getsockname()[1]
        self.ctx = None
        if tls:
            self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            self.ctx.load_cert_chain(os.path.join(CERTS, "a.test.pem"), os.path.join(CERTS, "a.test.key"))
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            c, _ = self.sock.accept()
            self.conns += 1
            threading.Thread(target=self.serve, args=(c, self.conns), daemon=True).start()

    def serve(self, c, conn):
        try:
            if self.ctx:
                c = self.ctx.wrap_socket(c, server_side=True)
            n, buf = 0, b""
            while True:
                while b"\r\n\r\n" not in buf:
                    d = c.recv(65536)
                    if not d:
                        return
                    buf += d
                head, buf = buf.split(b"\r\n\r\n", 1)
                lines = head.split(b"\r\n")
                method, path = lines[0].decode().split()[:2]
                need = ([int(h.split(b":")[1]) for h in lines if h.lower().startswith(b"content-length")] or [0])[0]
                while len(buf) < need:
                    buf += c.recv(65536)
                buf = buf[need:]
                n += 1
                if path == "/drop" and n > 1:  # closes a kept connection instead of answering
                    return
                if path == "/reset" and n > 1:  # took the request, then resets the connection
                    c.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
                    return
                extra = b"Connection: keep-alive\r\n" if path == "/ka" else b""
                if path == "/chunked":
                    out = b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n2\r\nde\r\n0\r\n\r\n"
                elif path == "/early":
                    out = b"HTTP/1.1 103 Early Hints\r\nLink: </x>\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nlater"
                else:
                    b = f"{method} {path} conn {conn} n {n}".encode()
                    out = b"HTTP/1.1 200 OK\r\n" + extra + b"Content-Length: %d\r\n\r\n" % len(b) + b
                c.sendall(out)
                if path == "/once":  # answers as if it kept the connection, then closes it
                    return
        except OSError:
            pass
        finally:
            c.close()


def check(tls):
    srv = Server(tls)
    host = f"127.0.0.1:{srv.port}"
    url = ("https://" if tls else "http://") + host
    with tempfile.TemporaryDirectory() as d:
        open(os.path.join(d, "main.vo"), "w").write(PROGRAM.replace("{HOST}", host).replace("{URL}", url))
        extra = ["--ca-file", os.path.join(CERTS, "test-ca.pem")] if tls else []
        p = subprocess.run([VO, "run"] + extra + ["main.vo"], cwd=d, capture_output=True, text=True, timeout=300)
    want = WANT.replace("{HOST}", host)
    ok = p.returncode == 0 and [x.rstrip() for x in p.stdout.splitlines()] == want.splitlines()
    print(f"http_keep {'https' if tls else 'http'}: {'ok' if ok else 'FAIL'}")
    if not ok:
        print(f"exit {p.returncode}\n--- got\n{p.stdout}--- want\n{want}--- stderr\n{p.stderr[:800]}")
    return ok


def main():
    results = [check(False), check(True)]
    print(f"http_keep: {len(results)} checks, {results.count(False)} failures")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
