#!/usr/bin/env python3
"""Spec 170: a run that Ctrl-C or SIGTERM ends completes its recording, trace and profile, and replays.

  interrupted.py [--count N]   N random moments for each signal (SC-001; 20 without it)
"""
import json
import os
import pty
import random
import signal
import socket
import subprocess
import sys
import tempfile
import termios
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import window  # noqa: E402  (a display of its own)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN", os.path.join(ROOT, "build", "vo"))
COUNT = int(sys.argv[sys.argv.index("--count") + 1]) if "--count" in sys.argv else 20
SLOW = window.SLOW
bad = checks = 0


def check(ok, what, detail=""):
    global bad, checks
    checks += 1
    if not ok:
        bad += 1
        print("FAIL", what, str(detail)[:600])


PROGRAMS = {
    "computes": ("import std.time;", "console, clock", """    print("go");
    time.sleep(1);
    var n = 0;
    while true {
        set n = (n * 31 + 7) % 1000003;
    }
"""),
    "sleeps": ("import std.time;", "console, clock", "    print(\"go\");\n    time.sleep(600000);\n"),
    "reads": ("", "console, input", "    print(\"go\");\n    let _ = is_ok(read_line());\n    print(\"no\");\n"),
    "listens": ("import std.tcp;", "console, serve(\"PORT\")", """    match tcp.listen("PORT") {
        case ok(l) {
            print("go");
            let _ = is_ok(tcp.accept(l, 600000));
            print("no");
        }
        case err(_) {
            print("no listener");
        }
    }
"""),
    "waits for a child": ("import std.process;", "console, process(\"sleep\")", "    print(\"go\");\n    let _ = is_ok(process.run(\"sleep\", [\"600\"]));\n    print(\"no\");\n"),
    "waits for a worker": ("import std.workers;", "console", """    let started: result[workers.Worker[int, int], workers.WorkerError] = workers.start_worker(fn(link) {
        let _ = is_ok(workers.next_message(link, workers.Wait.forever));
    });
    print("go");
    match started {
        case ok(w) {
            let _ = is_ok(workers.receive(w, workers.Wait.forever));
        }
        case err(_) {
        }
    }
    print("no");
"""),
}


IS_OK = """    match r {
        case ok(_) {
            return true;
        }
        case err(_) {
            return false;
        }
    }
"""


def source(name, port=0):
    imports, uses, body = PROGRAMS[name]
    return f"{imports}\n\nfn is_ok[T, E](r: result[T, E]) -> bool {{\n{IS_OK}}}\n\nfn main() uses {uses} {{\n{body}}}\n".replace("PORT", str(port))


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def start(d, *opts, env=None, entry="main.vo", stdin=subprocess.PIPE, stdout=subprocess.PIPE):
    # (stdin of its own; the caller reads a line, which is "" when the program does not start)
    return subprocess.Popen([VO, "run", "--timeout", "0", *opts, entry], cwd=d, stdin=stdin, stdout=stdout, stderr=subprocess.PIPE,
                            text=True, env=env)


def finish(p, limit=20):
    try:
        if p.stdin:  # (communicate closes it, which would be input; what such a program writes fits the pipes)
            p.wait(timeout=limit * SLOW)
        out, err = p.communicate(timeout=limit * SLOW)
    except subprocess.TimeoutExpired:
        p.kill()
        out, err = p.communicate()
        err += "\nKILLED: it did not end"
    return out, err, p.returncode


def replay(d, recording="r.jsonl", timeout=20):
    p = subprocess.run([VO, "replay", "--timeout", str(timeout), recording], cwd=d, capture_output=True, text=True, timeout=120 * SLOW)
    return p.stdout, p.stderr, p.returncode


def write(d, text, name="main.vo"):
    os.makedirs(os.path.dirname(os.path.join(d, name)), exist_ok=True)
    with open(os.path.join(d, name), "w") as f:
        f.write(text)


def last(path):
    with open(path) as f:
        return json.loads(f.read().splitlines()[-1])


def waits():
    for name in PROGRAMS:
        for sig in (signal.SIGINT, signal.SIGTERM):
            with tempfile.TemporaryDirectory() as d:
                write(d, source(name, free_port()))
                p = start(d, "--record", "r.jsonl", "--trace", "t.jsonl", "--profile", "--json")
                first = p.stdout.readline()
                time.sleep(0.15 * SLOW)
                begun = time.time()
                p.send_signal(sig)
                out, err, status = finish(p)
                took = time.time() - begun
                what = f"{name}, {sig.name}"
                check(status == -sig and first == "go\n" and out == "", what + ": ends by the signal", (status, first, out, err))
                check(took < 1 * SLOW, what + ": at once", took)
                kinds = [json.loads(x)["kind"] for x in err.splitlines() if x.startswith("{")]
                check(kinds == ["profile"], what + ": the profile and nothing else", err)
                for f in ("r.jsonl", "t.jsonl"):
                    end = last(os.path.join(d, f))
                    check(end["kind"] == "end" and end["status"] == 128 + sig, f"{what}: {f} is complete", end)
                if name not in ("computes", "sleeps"):  # (these ask for nothing more)
                    got = replay(d)
                    check(got == (first, "", 128 + sig), what + ": replays", got)


def plain():
    with tempfile.TemporaryDirectory() as d:
        write(d, source("sleeps"))
        p = start(d)
        p.stdout.readline()
        p.send_signal(signal.SIGINT)
        check(finish(p) == ("", "", -2), "without the options: as before")
        p = start(d)
        p.stdout.readline()
        with open(f"/proc/{p.pid}/status") as f:
            caught = next(int(x.split()[1], 16) for x in f if x.startswith("SigCgt"))
        check(not caught & (1 << 1 | 1 << 14), "without the options: no handler (SC-002)", hex(caught))
        p.kill()
        finish(p)
        # a signal that the run was started with ignored (a script's background job) stays ignored
        write(d, 'import std.time;\n\nfn main() uses console, clock {\n    print("go");\n    time.sleep(500);\n    print("end");\n}\n')
        before = signal.signal(signal.SIGINT, signal.SIG_IGN)  # (the child inherits it)
        p = start(d, "--profile")
        signal.signal(signal.SIGINT, before)
        first = p.stdout.readline()
        p.send_signal(signal.SIGINT)
        out, _, status = finish(p)
        check((first, out, status) == ("go\n", "end\n", 0), "an ignored signal stays ignored", (first, out, status))
        # a worker's end is the signal's, and the program goes on
        write(d, source("waits for a worker"))
        p = start(d, "--record", "r.jsonl")
        p.stdout.readline()
        with open(f"/proc/{p.pid}/task/{p.pid}/children") as f:
            child = int(f.read().split()[0])
        os.kill(child, signal.SIGTERM)
        out, _, status = finish(p)
        check((out, status) == ("no\n", 0), "a signal to a worker ends the worker only", (out, status))


def key_mode():
    """std.terminal has the signals while it reads keys; after it they come back."""
    text = """import std.terminal;
import std.time;

fn main() -> result[void] uses console, input, clock {
    try terminal.key_mode();
    print("go");
    MORE
    return ok();
}
"""
    with tempfile.TemporaryDirectory() as d:
        for name, more in (("in key mode", "time.sleep(600000);"), ("after key mode", "terminal.line_mode();\n    time.sleep(600000);")):
            write(d, text.replace("MORE", more))
            ours, theirs = pty.openpty()
            p = start(d, "--record", "r.jsonl", stdin=theirs)
            check(p.stdout.readline() == "go\n", name + ": starts")
            time.sleep(0.2 * SLOW)
            p.send_signal(signal.SIGINT)
            _, err, status = finish(p)
            settings = termios.tcgetattr(ours)[3]
            os.close(ours)
            os.close(theirs)
            check(status == -2 and last(os.path.join(d, "r.jsonl"))["status"] == 130, name, (status, err))
            check(settings & termios.ICANON, name + ": the terminal is as it was")


def drain():
    """The program's own stop, past --drain."""
    text = """import std.time;

fn main() uses console, clock {
    print("go");
    while true {
        let _ = time.stop_requested();
        time.sleep(20);
    }
}
"""
    with tempfile.TemporaryDirectory() as d:
        write(d, text)
        p = start(d, "--record", "r.jsonl", "--profile", "--drain", "1")
        p.stdout.readline()
        time.sleep(0.2 * SLOW)
        p.send_signal(signal.SIGTERM)
        _, err, status = finish(p)
        check(status == -15 and "profile: " in err and last(os.path.join(d, "r.jsonl"))["status"] == 143, "past the drain", (status, err))


def a_window():
    with window.workdir() as d, window.Server() as s:
        r = window.Run(d, s, 16, 16, 1, 60, 100000, flags=("--record", "r.jsonl", "--profile"), what="")
        s.accept()
        s.opened()
        for i in range(20):
            s.frame()
            if i == 5:
                s.press(38)
        r.p.send_signal(signal.SIGINT)  # (bin/vo became the program)
        try:
            while True:
                s.frame()
        except (EOFError, ConnectionError):
            pass
        r.done()
        check(r.status in (-2, 130) and "profile: " in r.err, "a window", (r.status, r.err))
        out, status, err, _ = window.replay(d)
        check(out == r.out and "+char a" in out and status == 130, "a window replays", (out, r.out, status, err))


def second():
    """Where no deadline is looked at (a long sort), the second signal ends it."""
    with tempfile.TemporaryDirectory() as d:
        write(d, source("computes"))
        p = start(d, "--record", "r.jsonl")
        p.stdout.readline()
        p.send_signal(signal.SIGSTOP)
        p.send_signal(signal.SIGINT)
        p.send_signal(signal.SIGTERM)
        p.send_signal(signal.SIGCONT)
        _, _, status = finish(p)
        check(status in (-2, -15), "two signals", status)


def moments():
    # (the replay goes on to the last input, so it can print a line more than the run did)
    text = """fn main() uses console, clock {
    var n = 0;
    while true {
        let t = now_ms();
        for i in 0..50 {
            set n = (n * 31 + i + t % 2) % 1000003;
        }
        if t % 10 == 0 {
            print(str(n));
        }
    }
}
"""
    rng = random.Random(170)
    with tempfile.TemporaryDirectory() as d:
        write(d, text)
        for sig in (signal.SIGINT, signal.SIGTERM):
            for i in range(COUNT):
                if os.path.exists(os.path.join(d, "r.jsonl")):
                    os.unlink(os.path.join(d, "r.jsonl"))
                printed = os.path.join(d, "out")
                with open(printed, "w") as f:
                    p = start(d, "--record", "r.jsonl", "--profile", stdin=subprocess.DEVNULL, stdout=f)
                while not os.path.getsize(printed) and p.poll() is None:  # main runs
                    time.sleep(0.001)
                time.sleep(rng.random() * 0.05)
                p.send_signal(sig)
                _, err, status = finish(p)
                with open(printed) as f:
                    out = f.read()
                again = replay(d)
                check(status == -sig and "profile: " in err and again[2] == 128 + sig and out and again[0].startswith(out) and not again[1],
                      f"moment {i}, {sig.name}", (status, err[:200], again[1:], out[-40:], again[0][-40:]))


def paths():
    with tempfile.TemporaryDirectory() as top:
        top = os.path.realpath(top)
        text = "fn main() uses console {\n    print(\"hi\");\n}\n"
        write(top, text, "a/src/main.vo")
        write(top, text, "b/other.vo")
        a = os.path.join(top, "a")
        for given in (os.path.join(a, "src/main.vo"), "../a/src/main.vo", "src//main.vo", "src/../src/main.vo", "./src/main.vo", "src/main.vo"):
            out = finish(start(a, "--record", "r.jsonl", entry=given))
            got = replay(a)
            check(out == ("hi\n", "", 0) and got == ("hi\n", "", 0), f"path {given}", (out, got))
        for given in (os.path.join(top, "b/other.vo"), "../b/other.vo"):
            if os.path.exists(os.path.join(a, "no.jsonl")):
                os.unlink(os.path.join(a, "no.jsonl"))
            out, err, status = finish(start(a, "--record", "no.jsonl", entry=given))
            check(out == "" and status == 64 and "T0001" in err and given in err and not os.path.exists(os.path.join(a, "no.jsonl")),
                  f"refused {given}", (out, err, status))
            check(finish(start(a, entry=given))[0] == "hi\n", f"runs unrecorded {given}")
        out, err, status = finish(start(a, "--record", "no.jsonl", entry="/no/such.vo"))
        check(status == 66 and "T0002" in err, "a missing file is T0002 as ever", (err, status))
        out, err, status = replay(top, "a/r.jsonl")
        check(status == 64 and "T0008" in err and "`src/main.vo`" in err and "where it was recorded" in err, "replay elsewhere", err)
        with open(os.path.join(a, "r.jsonl")) as f:
            whole = f.read()
        with open(os.path.join(a, "old.jsonl"), "w") as f:
            f.write(whole.replace('"src/main.vo"', f'"{a}/src/main.vo"'))
        out, err, status = replay(a, "old.jsonl")
        check(status == 64 and "T0008" in err and f"`{a}/src/main.vo`" in err and out == "", "an absolute path in a recording is not opened", err)
        with open(os.path.join(a, "old.jsonl"), "w") as f:
            f.write(whole.replace('"src/main.vo"', '"/x\\u001b]0;owned\\u0007.vo"'))
        out, err, status = replay(a, "old.jsonl")
        check(status == 64 and "owned" in err and "\x1b" not in err and "\x07" not in err, "a recording's path does not reach the terminal raw", repr(err))


def main():
    names = [n for n in sys.argv[1:] if n in globals()]
    for group in [globals()[n] for n in names] or (waits, plain, key_mode, drain, a_window, second, moments, paths):
        group()
    print(f"interrupted: {checks} checks, {bad} failures")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
