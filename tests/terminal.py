#!/usr/bin/env python3
"""Spec 082: std.terminal under a real pseudo-terminal.

  terminal.py                 every group (part of `make test`)
  terminal.py --group NAME    one group: keys, restore, wait, size, replay

keys     in key mode typed keys are not echoed and arrive without Enter, each key of the Key table as
         itself (SC-001), Escape alone within 50 ms, text typed before key mode as keys
restore  the terminal's settings are back after every end a program can observe: return, exit, a
         runtime error, --timeout, Ctrl-C (also during a sleep), SIGTERM, SIGHUP (SC-003); key mode
         twice; Ctrl-Z restores while stopped and key mode comes back on continue, with `resized`; a
         worker never restores
wait     keys and a worker's ticks in the order of their times, each within 20 ms (SC-002); a time limit
size     the pty's size; a resize gives one `resized` within 50 ms and the new size (SC-004); several
         resizes give one; the size from the input's terminal when output is a file
replay   recorded key-mode sessions replay to their own output with no change to any terminal
         (SC-005); `vo test` in a terminal never switches it (FR-017)

The program runs as a shell would run it: in its own process group, in the foreground of a pty whose
session leader is a small forked process (so Ctrl-Z stops it: a stop signal to an orphaned process
group is discarded by the kernel). Every run has --timeout and a deadline here: a hang is a failure.
"""
import fcntl
import os
import random
import select
import signal
import struct
import sys
import tempfile
import termios
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")  # bin/vo runs $VO_BIN when it is set
EMULATED = any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64"))
SLOW = 20 if EMULATED else 1

failures = []
cases = 0


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(name)
        print(f"FAIL {name}: {detail}")


PRELUDE = open(os.path.join(ROOT, "tests", "cases", "terminal", "keys_piped.vo")).read()
PRELUDE = PRELUDE[PRELUDE.index("import std.bytes;"):PRELUDE.index("fn main()")]

CONSOLE = PRELUDE.replace("import std.terminal;", "import std.terminal;\nimport std.time;") + """
fn num(text: str) -> int {
    match parse_int(text) {
        case ok(n) {
            return n;
        }
        case err(_) {
            return 0;
        }
    }
}

fn ticker(n: int, every: int) -> fn(workers.Link[int, int]) uses clock {
    return fn(link) {
        for i in 0..n {
            time.sleep(every);
            if workers.emit(link, i) != ok() {
                return;
            }
        }
    };
}

fn sleeper(link: workers.Link[int, int]) uses clock {
    time.sleep(600000);
}

fn print_size() uses console {
    match terminal.size() {
        case ok(s) {
            print("size " + str(s.rows) + " x " + str(s.columns));
        }
        case err(e) {
            print("size err " + e);
        }
    }
}

fn act(k: str) -> bool uses console, input, clock {
    if k == "text q" {
        terminal.line_mode();
        print("bye");
        return false;
    }
    if k == "text x" {
        exit(3);
    }
    if k == "text e" {
        let zero = len(chars(""));
        print(str(1 / zero));
    }
    if k == "text s" {
        print("sleeping");
        time.sleep(60000);
    }
    if k == "text l" {
        terminal.line_mode();
        print("line mode");
    }
    if k == "text k" {
        print(str(terminal.key_mode() == ok()));
    }
    return true;
}

fn main() uses console, input, clock {
    let a = args();
    let opts = a[2];
    if find(opts, "p") >= 0 {
        print("waiting");
        time.sleep(300);
    }
    let ws = new list[workers.Worker[int, int]];
    if num(a[0]) > 0 {
        match workers.start_worker(ticker(num(a[0]), num(a[1]))) {
            case ok(w) {
                push(ws, w);
            }
            case err(e) {
                print("no worker " + why(e));
            }
        }
    }
    if find(opts, "w") >= 0 {
        match workers.start_worker(sleeper) {
            case ok(w) {
                push(ws, w);
            }
            case err(e) {
                print("no worker " + why(e));
            }
        }
    }
    if find(opts, "n") < 0 {
        match terminal.key_mode() {
            case ok() {
            }
            case err(e) {
                print("err " + e);
            }
        }
    }
    if find(opts, "z") >= 0 {
        print_size();
    }
    print("ready");
    var open = true;
    while open {
        let r = terminal.receive_key_or_first(ws, workers.Wait.forever);
        print(show(r));
        match r {
            case ok(event) {
                match event {
                    case key(k) {
                        set open = act(name(k));
                    }
                    case resized {
                        print_size();
                    }
                    case input_ended {
                    }
                    case arrival(_) {
                    }
                }
            }
            case err(_) {
                set open = false;
            }
        }
    }
}
"""


class Session:
    """vo run (or another vo command) in the foreground of a fresh pty, as a shell would run it."""

    def __init__(self, d, args=("0", "0", ""), flags=(), cmd=None, rows=24, cols=80, stdout_path=None,
                 timeout=60, source=CONSOLE):
        if source is not None:
            with open(os.path.join(d, "main.vo"), "w") as f:
                f.write(source)
        self.master, self.slave = os.openpty()
        fcntl.ioctl(self.slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
        self.before = termios.tcgetattr(self.slave)
        argv = [VO] + (cmd or ["run", "--timeout", str(timeout * SLOW), *flags, "main.vo", "--", *args])
        err_r, err_w = os.pipe()
        ev_r, ev_w = os.pipe()
        leader = os.fork()
        if leader == 0:  # the session leader: a minimal job-controlling shell
            try:
                null = os.open(os.devnull, os.O_RDWR)  # the leader holds none of the test's pipes open
                for fd in (0, 1, 2):
                    os.dup2(null, fd)
                os.close(self.master)
                os.close(err_r)
                os.close(ev_r)
                os.setsid()
                fcntl.ioctl(self.slave, termios.TIOCSCTTY, 0)
                signal.signal(signal.SIGTTOU, signal.SIG_IGN)
                child = os.fork()
                if child == 0:
                    os.setpgid(0, 0)
                    signal.signal(signal.SIGTTOU, signal.SIG_DFL)
                    os.dup2(self.slave, 0)
                    if stdout_path:
                        out = os.open(stdout_path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o644)
                        os.dup2(out, 1)
                    else:
                        os.dup2(self.slave, 1)
                    os.dup2(err_w, 2)
                    os.chdir(d)
                    os.execv(argv[0], argv)
                try:
                    os.setpgid(child, child)
                except PermissionError:  # it already ran exec, after its own setpgid
                    pass
                os.tcsetpgrp(self.slave, child)
                os.write(ev_w, f"P{child}\n".encode())
                while True:
                    _, st = os.waitpid(child, os.WUNTRACED | os.WCONTINUED)
                    if os.WIFSTOPPED(st):
                        os.write(ev_w, b"S\n")
                    elif os.WIFCONTINUED(st):
                        os.write(ev_w, b"C\n")
                    else:
                        os.write(ev_w, f"E{os.waitstatus_to_exitcode(st)}\n".encode())
                        break
            finally:
                os._exit(0)
        os.close(err_w)
        os.close(ev_w)
        self.leader, self.err_r, self.ev_r = leader, err_r, ev_r
        for fd in (self.master, err_r, ev_r):
            os.set_blocking(fd, False)
        self.out, self.err, self.ev = b"", b"", b""
        self.done = set()
        self.timed = []  # (ms since start, line)
        self.t0 = time.monotonic()
        self.status = None
        self.pid = None
        end = time.monotonic() + 10 * SLOW
        while self.pid is None and time.monotonic() < end:
            self.pump(0.1)
            for line in self.ev.decode().splitlines():
                if line.startswith("P"):
                    self.pid = int(line[1:])
        if self.pid is None:
            raise RuntimeError(f"the session did not start: {self.ev!r}")

    def now(self):
        return (time.monotonic() - self.t0) * 1000

    def pump(self, seconds):
        """Reads what has arrived, waiting at most `seconds` for something."""
        live = [fd for fd in (self.master, self.err_r, self.ev_r) if fd not in self.done]
        if not live:
            time.sleep(max(seconds, 0))
            return False
        r, _, _ = select.select(live, [], [], max(seconds, 0))
        for fd in r:
            try:
                data = os.read(fd, 65536)
            except OSError:
                data = b""
            if not data:  # the end (EIO on the master once nothing holds the pty open but us)
                self.done.add(fd)
                continue
            if fd == self.master:
                before = self.out.count(b"\n")
                self.out += data
                for line in self.out.split(b"\n")[before:-1]:
                    self.timed.append((self.now(), line.decode(errors="replace").rstrip("\r")))
            elif fd == self.err_r:
                self.err += data
            else:
                self.ev += data
        return bool(r)

    def lines(self):
        return [t for _, t in self.timed]

    def until(self, test, seconds=10):
        """Pumps until test(self) holds (True) or the time passes or the program ended (False)."""
        end = time.monotonic() + seconds * SLOW
        while not test(self):
            if time.monotonic() > end or self.ended():
                self.pump(0.05)
                return test(self)
            self.pump(min(0.05, end - time.monotonic()))
        return True

    def line(self, text, seconds=10):
        return self.until(lambda s: text in s.lines(), seconds)

    def events(self):
        return self.ev.decode().splitlines()

    def ended(self):
        return any(e.startswith("E") for e in self.events())

    def stopped(self):
        ev = [e for e in self.events() if e in ("S", "C")]
        return bool(ev) and ev[-1] == "S"

    def write(self, data):
        os.write(self.master, data)

    def settings(self):
        return termios.tcgetattr(self.slave)

    def key_mode_on(self):
        return not (self.settings()[3] & termios.ECHO)

    def resize(self, rows, cols):
        fcntl.ioctl(self.master, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))

    def signal(self, sig):
        os.kill(self.pid, sig)

    def wait(self, seconds=30):
        if not self.until(lambda s: s.ended(), seconds):
            os.kill(self.pid, signal.SIGKILL)
            self.until(lambda s: s.ended(), 5)
        while self.pump(0.05):
            pass
        os.waitpid(self.leader, 0)
        code = [int(e[1:]) for e in self.events() if e.startswith("E")]
        self.status = code[0] if code else None
        for fd in (self.master, self.slave, self.err_r, self.ev_r):
            os.close(fd)
        return self.status


def workdir():
    return tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "build"))


# ---- keys ----

ESC = b"\x1b"
KEYS = [(b"a", "text a"), (b"\r", "enter"), (b"\t", "tab"), (b"\x7f", "backspace"), (ESC + b"[A", "up"),
        (ESC + b"[B", "down"), (ESC + b"[C", "right"), (ESC + b"[D", "left"), (ESC + b"[H", "home"),
        (ESC + b"[F", "end"), (ESC + b"[5~", "page_up"), (ESC + b"[6~", "page_down"), (ESC + b"[2~", "insert"),
        (ESC + b"[3~", "delete"), (ESC + b"OP", "f 1"), (ESC + b"[24~", "f 12"), (b"\x01", "ctrl a"),
        (b"\x13", "ctrl s"), ("é".encode(), "text é"), (ESC, "escape")]


def group_keys():
    with workdir() as d:
        s = Session(d)
        s.line("ready")
        before = len(s.out)
        s.write(b"abc")
        got = s.line("key text c", 5)
        echoed = s.out[before:].replace(b"key text ", b"")
        case("keys/no-echo", got and b"abc" not in echoed and s.key_mode_on(), f"{s.lines()} {echoed!r}")
        s.write(b"q")
        s.wait()

        s = Session(d)
        s.line("ready")
        rounds = 100 if not EMULATED else 10
        wrong = []
        for r in range(rounds):
            for data, name in KEYS:
                n = len(s.lines())
                s.write(data)
                if not s.until(lambda x: len(x.lines()) > n, 5) or s.lines()[n] != "key " + name:
                    wrong.append((r, name, s.lines()[n:n + 2]))
                    break
            if wrong:
                break
        case("keys/each", not wrong, f"{wrong[:3]}")
        s.write(b"q")
        s.wait()

        s = Session(d)
        s.line("ready")
        late = []
        for _ in range(10):
            n = len(s.lines())
            at = s.now()
            s.write(ESC)
            s.until(lambda x: len(x.lines()) > n, 5)
            took = s.timed[n][0] - at if len(s.timed) > n else 9999
            if took > 50 * SLOW or s.timed[n][1] != "key escape":
                late.append((round(took), s.timed[n][1] if len(s.timed) > n else None))
        case("keys/escape-alone", not late, f"{late}")
        s.write(b"q")
        s.wait()

        s = Session(d, args=("0", "0", "p"))
        s.line("waiting")
        s.write(b"ab")  # (letters the console program takes no action on)
        ok = s.line("key text b", 5)
        case("keys/before-key-mode", ok and "key text a" in s.lines(), f"{s.lines()} {s.err[-300:]!r}")
        s.write(b"q")
        s.wait()


# ---- restore ----

def end_run(d, args, key, then, timeout):
    """One run ended in one way; (settings after == before, exit status)."""
    s = Session(d, cmd=["run", "--timeout", str(timeout), "main.vo", "--", *args])
    s.line("ready")
    if key:
        s.write(key)
    if then == "ctrl-c":
        s.line("sleeping")
        time.sleep(0.05)
        s.write(b"\x03")
    elif then:
        time.sleep(0.05)
        s.signal(then)
    s.until(lambda x: x.ended(), 30)
    restored = s.settings() == s.before
    return restored, s.wait()


def group_restore():
    runs = 50 if not EMULATED else 5
    with workdir() as d:
        with open(os.path.join(d, "main.vo"), "w") as f:
            f.write(CONSOLE)
        # name: (key typed, then what, --timeout)
        ends = {
            "return": (b"q", None, 60),
            "exit": (b"x", None, 60),
            "runtime-error": (b"e", None, 60),
            "timeout": (None, None, 1),
            "ctrl-c": (b"\x03", None, 60),
            "ctrl-c-sleeping": (b"s", "ctrl-c", 60),
            "sigterm": (None, signal.SIGTERM, 60),
            "sighup": (None, signal.SIGHUP, 60),
        }
        for name, (key, then, timeout) in ends.items():
            bad, statuses = [], set()
            for i in range(runs):
                restored, status = end_run(d, ("0", "0", ""), key, then, timeout * SLOW)
                statuses.add(status)
                if not restored:
                    bad.append(i)
                    break
            # the same end without key mode: the status a program has today (Enter completes the line there)
            _, want = end_run(d, ("0", "0", "n"), key + b"\n" if key and key != b"\x03" else key, then,
                              timeout * SLOW)
            case(f"restore/{name}", not bad and statuses == {want},
                 f"settings differ in run {bad}; statuses {statuses}, without key mode {want}")

        s = Session(d, source=None)
        s.line("ready")
        s.write(b"k")
        s.line("true")
        s.write(b"l")
        s.line("line mode")
        restored = s.settings() == s.before
        s.write(b"q\n")
        s.wait()
        case("restore/twice", restored, f"{s.lines()}")

        s = Session(d, source=None)
        s.line("ready")
        s.write(b"\x1a")
        stopped = s.until(lambda x: x.stopped(), 5)
        while_stopped = s.settings() == s.before
        n = len(s.lines())
        s.signal(signal.SIGCONT)
        again = s.until(lambda x: "resized" in x.lines()[n:], 5)
        key_mode_again = s.key_mode_on()
        s.write(b"q")
        s.wait()
        case("restore/suspend", stopped and while_stopped and again and key_mode_again,
             f"stopped {stopped}, restored while stopped {while_stopped}, resized {again}, key mode {key_mode_again}"
             f" {s.lines()} {s.err[-300:]!r}")

        s = Session(d, args=("0", "0", "w"), source=None)
        s.line("ready")
        s.until(lambda x: bool(children(x.pid)), 5)
        kids = children(s.pid)
        for k in kids:
            os.kill(k, signal.SIGTERM)
        time.sleep(0.2 * SLOW)
        still = s.key_mode_on()
        s.write(b"q")
        s.wait()
        case("restore/worker", bool(kids) and still, f"workers {kids}, key mode after a worker's SIGTERM: {still}")


def children(pid):
    try:
        with open(f"/proc/{pid}/task/{pid}/children") as f:
            return [int(x) for x in f.read().split()]
    except OSError:
        return []


# ---- wait ----

def group_wait():
    with workdir() as d:
        s = Session(d, args=("10", "100", ""))
        s.line("ready")
        start = s.now()
        sent = {}
        for at, key in ((250, b"a"), (550, b"b")):
            while s.now() < start + at:  # read meanwhile: a line is timed when it is read
                s.pump(min(0.005, (start + at - s.now()) / 1000))
            sent[key] = s.now()
            s.write(key)
        s.until(lambda x: "err ended" in x.lines() or "arrival 0 ended" in x.lines(), 10)
        s.write(b"q")
        s.wait()
        texts = [t for t in s.lines() if t.startswith(("key", "arrival 0 ok"))]
        want = ["arrival 0 ok 0", "arrival 0 ok 1", "key text a", "arrival 0 ok 2", "arrival 0 ok 3", "arrival 0 ok 4",
                "key text b", "arrival 0 ok 5"]
        late = [(t, round(at - sent[k])) for k, t in ((b"a", "key text a"), (b"b", "key text b"))
                for at, u in s.timed if u == t and at - sent[k] > 20]
        if EMULATED:
            ok = "key text a" in texts and "key text b" in texts and texts.index("key text a") < texts.index("key text b")
        else:
            ok = texts[:8] == want and not late
        case("wait/order-and-latency", ok, f"{texts} late {late}")

    with workdir() as d:
        src = PRELUDE + """
fn main() uses console, input {
    print(show(terminal.receive_key_or_first(new list[workers.Worker[int, int]], workers.Wait.at_most(100))));
}
"""
        s = Session(d, source=src, args=())
        s.until(lambda x: x.ended(), 10)
        s.wait()
        case("wait/time-limit", s.lines() == ["err timed_out"], f"{s.lines()} {s.err[-300:]!r}")


# ---- size ----

def group_size():
    with workdir() as d:
        s = Session(d, args=("0", "0", "z"), rows=24, cols=80)
        s.line("ready")
        first = "size 24 x 80" in s.lines()
        n = len(s.lines())
        at = s.now()
        s.resize(40, 120)
        got = s.until(lambda x: "size 40 x 120" in x.lines()[n:], 5)
        took = next((t - at for t, u in s.timed[n:] if u == "resized"), 9999)
        case("size/first-and-resize", first and got and took <= 50 * SLOW, f"{s.lines()} resized after {took:.0f} ms")

        s.write(b"q")
        s.wait()

        # resizes while the program is stopped (it reads nothing): one `resized` when it continues
        s = Session(d, args=("0", "0", ""))
        s.line("ready")
        s.write(b"k")  # key mode again: a no-op, but a round trip
        s.line("true")
        s.signal(signal.SIGSTOP)
        time.sleep(0.05)
        n = len(s.lines())
        for rows in (30, 31, 32):
            s.resize(rows, 100)
            time.sleep(0.02)
        s.signal(signal.SIGCONT)
        s.until(lambda x: "size 32 x 100" in x.lines()[n:], 5)
        time.sleep(0.1 * SLOW)
        s.pump(0.05)
        events = [t for t in s.lines()[n:] if t == "resized"]
        s.write(b"q")
        s.wait()
        case("size/several-one-event", len(events) == 1 and "size 32 x 100" in s.lines()[n:], f"{s.lines()[n:]}")

        path = os.path.join(d, "out.txt")
        s = Session(d, args=("0", "0", "z"), rows=33, cols=99, stdout_path=path)
        time.sleep(0.3 * SLOW)
        s.write(b"q")
        s.wait()
        text = open(path).read()
        case("size/output-piped", "size 33 x 99" in text, f"{text!r} {s.err[-300:]!r}")


# ---- replay ----

def group_replay():
    runs = 50 if not EMULATED else 5
    rng = random.Random(82)
    with workdir() as d:
        differ, outputs = [], set()
        for i in range(runs):
            s = Session(d, args=("6", "20", ""), flags=("--record", "r.jsonl"))
            s.line("ready")
            start = s.now()
            for at, key in sorted((rng.uniform(0, 120), k) for k in (b"a", b"b", b"c")):
                while s.now() < start + at:
                    s.pump(min(0.005, (start + at - s.now()) / 1000))
                s.write(key)
            s.resize(30, 90)
            s.until(lambda x: "err ended" in x.lines() or "arrival 0 ended" in x.lines(), 10)
            s.write(b"q")
            status = s.wait()
            out = [t for t in s.lines()]
            outputs.add(tuple(out))
            p = Session(d, cmd=["replay", "r.jsonl"], source=None)
            p.until(lambda x: x.ended(), 30)
            changed = p.settings() != p.before
            p_status = p.wait()
            if (p.lines(), p_status) != (out, status) or changed:
                differ.append((i, status, p_status, changed, out[-5:], p.lines()[-5:], p.err[-300:]))
        case("replay/own-output", not differ, f"{len(differ)} of {runs}: {differ[:1]}")
        if not EMULATED:
            case("replay/the-race-is-real", len(outputs) > 1, "every run printed the same")
        print(f"terminal: {runs} recorded sessions, {len(outputs)} different outputs")

        with open(os.path.join(d, "t.vo"), "w") as f:
            f.write("""import std.terminal;
import std.workers;

test "no terminal under vo test" uses console, input {
    expect_eq(terminal.key_mode(), err("not a terminal"));
    expect(terminal.size() == err("not a terminal"));
}
""")
        s = Session(d, cmd=["test", "t.vo"], source=None)
        s.until(lambda x: x.ended(), 30)
        unchanged = s.settings() == s.before
        status = s.wait()
        case("replay/vo-test-in-a-terminal", status == 0 and unchanged, f"status {status}, unchanged {unchanged}, "
             f"{s.lines()[-5:]} {s.err[-300:]!r}")


GROUPS = {"keys": group_keys, "restore": group_restore, "wait": group_wait, "size": group_size,
          "replay": group_replay}


def main():
    names = list(GROUPS)
    if "--group" in sys.argv:
        names = [sys.argv[sys.argv.index("--group") + 1]]
    os.makedirs(os.path.join(ROOT, "build"), exist_ok=True)
    for name in names:
        GROUPS[name]()
    if failures:
        print(f"terminal: {len(failures)} of {cases} checks failed")
        sys.exit(1)
    print(f"terminal: {cases} checks passed ({', '.join(names)})")


if __name__ == "__main__":
    main()
