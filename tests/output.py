#!/usr/bin/env python3
"""Spec 163: what a program prints arrives, or somebody is told.

waits   printed text is out before the program waits for the network or a program it started, so a kill loses nothing
sends   it is out before anything the program sends over the network or starts
failed  a write that fails gives status 74 and T0009, unless flush_stdout told the program
pipe    a full non-blocking pipe loses nothing
VO_BIN picks the binary."""
import fcntl
import os
import select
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

NETWORK = """
import std.bytes;
import std.http;
import std.tcp;

fn shown(what: str) -> str uses console {
    print("before " + what);
    return what;
}

fn main() -> result[void] uses console, net {
    let port = value_or(parse_int(args()[1]), 0);
    if args()[0] == "http" {
        print("before the request");
        let r = try http.get("http://127.0.0.1:" + args()[1] + "/");
        return ok();
    }
    let c = try map_err(tcp.connect("127.0.0.1", port, 20000), tcp.tcp_error_text);
    if args()[0] == "send" {
        try map_err(tcp.write_all(c, bytes.from_text(shown("the send")), 20000), tcp.tcp_error_text);
    } else {
        let _ = shown("the read");
    }
    let _ = try map_err(tcp.read(c, 10, 60000), tcp.tcp_error_text);
    return ok();
}
"""

STARTS = """
import std.process;

fn main() -> result[void] uses console, process("sh") {
    print("before the program");
    let r = try process.run("sh", ["-c", args()[0]]);
    return ok();
}
"""

FLUSH = """
import std.bytes;

fn main() uses console {
    print("one");
    match bytes.flush_stdout() {
        case ok() {
            eprint("ok");
        }
        case err(e) {
            eprint(e);
        }
    }
    if len(args()) > 0 {
        print("two");
    }
    if len(args()) > 1 {
        exit(3);
    }
}
"""

LINES = """
fn main() uses console {
    for i in 0..100000 {
        print("line number " + str(i));
    }
}
"""


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(name)
        print(f"FAIL {name}: {detail}"[:600])


def vo(d, source, *args, **how):
    with open(os.path.join(d, "main.vo"), "w") as f:
        f.write(source)
    return subprocess.Popen([VO, "run", "--timeout", "0", "main.vo", "--", *args], cwd=d, **how)


def out_now(p):
    """What p's output has without waiting for more."""
    return os.read(p.stdout.fileno(), 65536).decode() if select.select([p.stdout], [], [], 0)[0] else ""


def waits_and_sends(d):
    for what, want in (("read", "before the read\n"), ("send", "before the send\n"), ("http", "before the request\n")):
        with socket.create_server(("127.0.0.1", 0)) as listener:
            p = vo(d, NETWORK, what, str(listener.getsockname()[1]), stdout=subprocess.PIPE)
            listener.settimeout(20 * SLOW)
            c = listener.accept()[0]
            if what != "read": # (the bytes are here, so what was printed before them must be too)
                c.recv(1000)
            else:
                select.select([p.stdout], [], [], 20 * SLOW)
            got = out_now(p)
            p.kill()
            p.wait()
            c.close()
            case(f"network/{what}", got == want, repr(got))
    p = vo(d, STARTS, "echo started > mark; sleep 60", stdout=subprocess.PIPE)
    end = time.monotonic() + 20 * SLOW
    while not os.path.exists(os.path.join(d, "mark")) and time.monotonic() < end:
        time.sleep(0.01)
    got = out_now(p)
    p.kill()
    p.wait()
    case("program", got == "before the program\n", repr(got))


def failed(d):
    told = "cannot write to standard output: no space left\n"
    lost = "error[T0009]: Cannot write standard output: no space left.\n"
    for name, source, args, want in (("told", FLUSH, [], (0, told)), ("told-once", FLUSH, ["x"], (74, told + lost)),
                                     ("own-status", FLUSH, ["x", "y"], (3, told + lost)), ("untold", LINES, [], (74, lost))):
        with open("/dev/full", "w") as full:
            p = vo(d, source, *args, stdout=full, stderr=subprocess.PIPE, text=True)
            err = p.communicate(timeout=60 * SLOW)[1]
        case(f"failed/{name}", (p.returncode, err) == want, f"{p.returncode} {err}")
    p = vo(d, FLUSH, "x", stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    got = (*p.communicate(timeout=60 * SLOW), p.returncode)
    case("failed/not", got == ("one\ntwo\n", "ok\n", 0), str(got))
    with open("/dev/full", "w") as full:
        r = subprocess.run([VO, "run", "--record", "r.jsonl", "main.vo"], cwd=d, stdout=full, stderr=subprocess.PIPE, text=True)
    again = subprocess.run([VO, "replay", "r.jsonl"], cwd=d, capture_output=True, text=True)
    case("failed/replay", (again.stderr, again.returncode) == (r.stderr, r.returncode) == (told, 0), f"{r} {again}")


def pipe(d):
    r, w = os.pipe()
    fcntl.fcntl(w, fcntl.F_SETFL, os.O_NONBLOCK)
    p = vo(d, LINES, stdout=w)
    os.close(w)
    time.sleep(0.2)
    n = 0
    while piece := os.read(r, 65536):
        n += piece.count(b"\n")
    os.close(r)
    case("pipe", (n, p.wait()) == (100000, 0), f"{n} lines, status {p.returncode}")


with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "build")) as scratch:
    waits_and_sends(scratch)
    failed(scratch)
    pipe(scratch)
print(f"output: {cases - len(failures)} checks passed" + (f", {len(failures)} failed" if failures else ""))
sys.exit(1 if failures else 0)
