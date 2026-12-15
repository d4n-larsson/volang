#!/usr/bin/env python3
"""Spec 132: std.udp against Python's sockets.

  udp.py

Echo from a Python socket (bytes and sender), the time limit, too large and unknown hosts, the grant's
net scopes (R0010), the SSDP multicast send, local_address, closing, and record then replay.
"""
import os
import socket
import subprocess
import sys
import tempfile
import threading

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from migrate_058 import module_form  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
failures = []
cases = 0

PROGRAM = """import std.bytes;
import std.udp;

fn show(r: result[void, udp.UdpError]) -> str {
    match r {
        case ok() {
            return "sent";
        }
        case err(e) {
            return "err " + udp.udp_error_text(e);
        }
    }
}

fn got(r: result[udp.Datagram, udp.UdpError]) -> str {
    match r {
        case ok(d) {
            return "got " + bytes.to_text_lossy(d.data) + " from " + d.from;
        }
        case err(e) {
            return "err " + udp.udp_error_text(e);
        }
    }
}

fn zeros(n: int) -> list[int] {
    let xs = new list[int];
    for _ in 0..n {
        push(xs, 0);
    }
    return xs;
}

fn main() uses console, net({SCOPES}) {
    match udp.open_udp() {
        case ok(s) {
{BODY}
            udp.close_udp(s);
        }
        case err(e) {
            print("open: " + udp.udp_error_text(e));
        }
    }
}
"""


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(name)
        print(f"FAIL {name}: {detail}")


def run(d, body, scopes='"127.0.0.1"', extra=(), port=None):
    src = PROGRAM.replace("{BODY}", body).replace("{SCOPES}", scopes)
    if port is not None:
        src = src.replace("{P}", str(port))
    with open(os.path.join(d, "p.vo"), "w") as f:
        f.write(module_form(src))
    r = subprocess.run([VO, "run", "--timeout", "30"] + list(extra) + ["p.vo"], cwd=d, capture_output=True,
                       text=True, timeout=60)
    return r.returncode, r.stdout.splitlines(), r.stderr


class Echo:
    """A UDP socket on 127.0.0.1 that sends each datagram back, uppercased, from its own port."""

    def __init__(self):
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.bind(("127.0.0.1", 0))
        self.port = self.s.getsockname()[1]
        threading.Thread(target=self.loop, daemon=True).start()

    def loop(self):
        while True:
            try:
                data, addr = self.s.recvfrom(70000)
                self.s.sendto(data.upper(), addr)
            except OSError:
                return

    def close(self):
        self.s.close()


def main():
    with tempfile.TemporaryDirectory() as d:
        e = Echo()
        body = """            print(show(udp.send_datagram(s, "127.0.0.1", {P}, bytes.from_text("hello"))));
            print(got(udp.receive_datagram(s, 5000)));"""
        code, out, err = run(d, body, port=e.port)
        lines = (code, out)
        case("echo", lines == (0, ["sent", f"got HELLO from 127.0.0.1:{e.port}"]), f"{lines} {err[:300]}")

        code, out, err = run(d, body, port=e.port, extra=["--record", "rec.jsonl"])
        e.close()
        r = subprocess.run([VO, "replay", "rec.jsonl"], cwd=d, capture_output=True, text=True, timeout=60)
        case("record then replay", code == 0 and r.returncode == 0 and r.stdout.splitlines() == out,
             f"{out} then {r.stdout.splitlines()} {r.stderr[:300]}")

        code, out, err = run(d, """            print(got(udp.receive_datagram(s, 300)));""")
        case("time limit", (code, out) == (0, ["err the time limit passed"]), f"{code} {out} {err[:300]}")

        code, out, err = run(d, """            print(show(udp.send_datagram(s, "127.0.0.1", 9, bytes.from_ints(zeros(65508)))));
            print(show(udp.send_datagram(s, "no-such-host.invalid", 9, bytes.from_text("x"))));""",
                             scopes='"127.0.0.1", "no-such-host.invalid"')
        case("too large and not found", code == 0 and out[:1] == ["err the datagram is too large"] and
             len(out) == 2 and out[1] == "err the host was not found", f"{code} {out} {err[:300]}")

        code, out, err = run(d, """            print(show(udp.send_datagram(s, "10.0.0.1", 9, bytes.from_text("x"))));""")
        case("grant: R0010 for a host the scope does not name", code != 0 and "R0010" in err, f"{code} {out} {err[:300]}")

        code, out, err = run(d, """            print(show(udp.send_datagram(s, "239.255.255.250", 1900, bytes.from_text("M-SEARCH * HTTP/1.1\\r\\n\\r\\n"))));""",
                             scopes='"239.255.255.250:1900"')
        case("SSDP multicast send", (code, out) == (0, ["sent"]), f"{code} {out} {err[:300]}")

        code, out, err = run(d, """            match udp.local_address("127.0.0.1", 9) {
                case ok(a) {
                    print(a);
                }
                case err(x) {
                    print(udp.udp_error_text(x));
                }
            }""")
        case("local address", (code, out) == (0, ["127.0.0.1"]), f"{code} {out} {err[:300]}")

        code, out, err = run(d, """            udp.close_udp(s);
            udp.close_udp(s);
            print(show(udp.send_datagram(s, "127.0.0.1", 9, bytes.from_text("x"))));
            print(got(udp.receive_datagram(s, 100)));""")
        case("closed", (code, out) == (0, ["err the socket is closed", "err the socket is closed"]),
             f"{code} {out} {err[:300]}")
    print(f"udp: {cases} cases, {len(failures)} failures")
    return 1 if failures else 0



if __name__ == "__main__":
    sys.exit(main())
