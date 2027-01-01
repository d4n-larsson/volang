#!/usr/bin/env python3
"""Spec 087: std.process.start_detached, inherited and started.

  detached.py [--quick] [--group NAME[,NAME]]

survive  a helper started detached outlives the call, a normal end, a runtime error, --timeout and a
         SIGKILL of vo (10 runs each, --quick 2); the call returns before the helper ends (SC-002)
leaks    1,000 starts (--quick 100) leave no child of vo and no extra open descriptor (SC-003)
errors   not found as run's err; an ungranted program R0010; a NUL in an argument R0007
streams  the started program has /dev/null on 0, 1, 2 and a session of its own
tests    `vo test` starts nothing (SC-004); started() is checked by tests/cases/process/detached_test
replay   a replay starts nothing and prints the same; the recording has one `detach` event
env      inherited() passes exactly the named, set variables; a name outside the scope is R0010
opener   veamo's opener with process("xdg-open") only, a fake xdg-open and DISPLAY passed on (SC-001)
Only fake programs (shell scripts in a scratch directory) are ever started. VO_BIN picks the binary.
"""
import os
import signal
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
SLOW = 20 if any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64", "instrumented")) else 1
QUICK = "--quick" in sys.argv

failures = []
cases = 0


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(name)
        print(f"FAIL {name}: {detail}"[:600])


def write(d, name, text, mode=0o644):
    p = os.path.join(d, name)
    with open(p, "w") as f:
        f.write(text)
    os.chmod(p, mode)
    return p


def helper(d):
    """./helper SECONDS TEXT FILE: sleeps, then writes TEXT to FILE."""
    write(d, "helper", '#!/bin/sh\nsleep "$1"\necho "$2" > "$3"\n', 0o755)


def wait_for(path, seconds):
    end = time.monotonic() + seconds * SLOW
    while time.monotonic() < end:
        if os.path.exists(path) and open(path).read().strip():
            return open(path).read().strip()
        time.sleep(0.02)
    return None


SURVIVE = """import std.process;

fn main() -> result[void] uses console, input, process("./helper") {
    let a = args();
    try process.start_detached("./helper", [a[2], "done", a[1]], new list[str]);
    print("started");
    if a[0] == "error" {
        let xs = [1];
        print(str(xs[5]));
    } else if a[0] == "timeout" {
        while true {
        }
    } else if a[0] == "kill" {
        match read_line() {
            case ok(_) {
            }
            case err(_) {
            }
        }
    }
    return ok();
}
"""


def group_survive(d):
    helper(d)
    write(d, "s.vo", SURVIVE)
    runs = 2 if QUICK else 10
    for how in ("return", "error", "timeout", "kill"):
        good = 0
        detail = ""
        for n in range(runs):
            out = os.path.join(d, f"out-{how}-{n}")
            # The helper must outlive the kill, which comes 0.2 * SLOW s in.
            delay = str(0.5 * SLOW) if how == "kill" else "0.5"
            args = [VO, "run", "--timeout", "1", "s.vo", "--", how, out, delay]
            t = time.monotonic()
            if how == "kill":
                p = subprocess.Popen(args, cwd=d, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                time.sleep(0.2 * SLOW)
                p.send_signal(signal.SIGKILL)
                p.wait()
            else:
                r = subprocess.run(args, cwd=d, capture_output=True, text=True, timeout=30 * SLOW)
                detail = f"{r.returncode} {r.stdout} {r.stderr[:200]}"
            took = time.monotonic() - t
            ended_first = os.path.exists(out) is False or how == "timeout"
            if wait_for(out, 3) == "done" and ended_first:
                good += 1
            if how == "return" and n == 0:
                case("survive/the call returns before the helper ends", took < 0.45 * SLOW + 0.3, f"{took:.2f} s")
        case(f"survive/{how}: {good} of {runs}", good == runs, detail)


LEAKS = """import std.fs;
import std.process;
import std.time;

fn state() -> result[str] uses file.read {
    var kids = 0;
    for t in try fs.list_dir("/proc/self/task") {
        for word in split(trim(try read_file("/proc/self/task/" + t.name + "/children")), " ") {
            if word != "" {
                set kids = kids + 1;
            }
        }
    }
    return ok(str(kids) + " " + str(len(try fs.list_dir("/proc/self/fd"))));
}

fn main() -> result[void] uses console, file.read, clock, process("./helper") {
    let before = try state();
    var i = 0;
    while i < __COUNT__ {
        try process.start_detached("./helper", ["0", "x", "/dev/null"], new list[str]);
        set i = i + 1;
    }
    time.sleep(300);
    print(before + " | " + try state());
    return ok();
}
"""


def group_leaks(d):
    helper(d)
    count = 100 if QUICK else 1000
    write(d, "l.vo", LEAKS.replace("__COUNT__", str(count)))
    r = subprocess.run([VO, "run", "--timeout", "0", "l.vo"], cwd=d, capture_output=True, text=True, timeout=120 * SLOW)
    parts = r.stdout.strip().split(" | ")
    case("leaks/ran", r.returncode == 0 and len(parts) == 2, f"{r.returncode} {r.stdout} {r.stderr[:300]}")
    if len(parts) == 2:
        (k0, f0), (k1, f1) = parts[0].split(), parts[1].split()
        case(f"leaks/no child left after {count} starts", k1 == "0", f"{k1} children (before: {k0})")
        case("leaks/no descriptor left", f1 == f0, f"{f0} -> {f1}")


ERRORS = """import std.process;

fn main() -> result[void] uses console, process("./nothing-here", "./helper") {
    let a = args();
    if a[0] == "missing" {
        let d = process.start_detached("./nothing-here", new list[str], new list[str]);
        match process.run("./nothing-here", new list[str]) {
            case ok(_) {
                print("ran?");
            }
            case err(e) {
                print(str(d == err(e)));
            }
        }
    } else if a[0] == "ungranted" {
        try process.start_detached("./other", new list[str], new list[str]);
    } else {
        try process.start_detached("./helper", ["a" + chr(0) + "b"], new list[str]);
    }
    return ok();
}
"""


def group_errors(d):
    helper(d)
    write(d, "other", "#!/bin/sh\n", 0o755)
    write(d, "e.vo", ERRORS)
    r = subprocess.run([VO, "run", "e.vo", "--", "missing"], cwd=d, capture_output=True, text=True, timeout=30 * SLOW)
    case("errors/not found is run's err", r.stdout == "true\n", f"{r.returncode} {r.stdout} {r.stderr[:300]}")
    r = subprocess.run([VO, "run", "e.vo", "--", "ungranted"], cwd=d, capture_output=True, text=True, timeout=30 * SLOW)
    case("errors/ungranted is R0010", r.returncode == 70 and "R0010" in r.stderr, f"{r.returncode} {r.stderr[:300]}")
    r = subprocess.run([VO, "run", "e.vo", "--", "nul"], cwd=d, capture_output=True, text=True, timeout=30 * SLOW)
    case("errors/a NUL in an argument is R0007", "R0007" in r.stderr, f"{r.returncode} {r.stderr[:300]}")


STREAMS = """import std.process;

fn main() -> result[void] uses console, process("./show") {
    try process.start_detached("./show", [args()[0]], new list[str]);
    return ok();
}
"""


def group_streams(d):
    # read before any redirection of the shell's own: its 0, 1, 2, how many descriptors, its session
    # (counted through a file: with $(ls | wc) the shell's end of the pipe may still be open when ls looks)
    write(d, "show", '#!/bin/sh\na=$(readlink /proc/$$/fd/0); b=$(readlink /proc/$$/fd/1); c=$(readlink /proc/$$/fd/2)\n'
                     'ls /proc/$$/fd > "$1.n"; n=$(wc -l < "$1.n"); s=$(ps -o sid= -p $$)\n'
                     'printf "%s\\n%s\\n%s\\n%s\\n%s\\n" "$a" "$b" "$c" "$n" "$s" > "$1.tmp"; mv "$1.tmp" "$1"\n', 0o755)
    write(d, "t.vo", STREAMS)
    out = os.path.join(d, "fds")
    r = subprocess.run([VO, "run", "t.vo", "--", out], cwd=d, capture_output=True, text=True, timeout=30 * SLOW)
    got = wait_for(out, 3)
    lines = (got or "").split("\n")
    case("streams/0, 1, 2 are /dev/null", lines[:3] == ["/dev/null"] * 3, got)
    base = os.path.join(d, "base")  # the same script started with null streams and nothing else open
    subprocess.run([os.path.join(d, "show"), base], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL, close_fds=True, cwd=d, timeout=30)
    want = open(base).read().split("\n")[3]
    case("streams/nothing else inherited (as a clean start)", len(lines) > 3 and lines[3] == want, f"{got} (clean: {want})")
    case("streams/a session of its own", len(lines) > 4 and lines[4].strip() != str(os.getsid(0)), f"{got} (ours {os.getsid(0)})")


TESTS = """import std.process;

test "starts" uses process("./helper") {
    expect(process.start_detached("./helper", ["0", "started", "__OUT__"], new list[str]) == ok());
}
"""


def group_tests(d):
    helper(d)
    out = os.path.join(d, "out")
    write(d, "t.vo", TESTS.replace("__OUT__", out))
    r = subprocess.run([VO, "test", "t.vo"], cwd=d, capture_output=True, text=True, timeout=30 * SLOW)
    case("tests/the test passes", r.returncode == 0, f"{r.returncode} {r.stdout} {r.stderr[:300]}")
    time.sleep(0.5 * SLOW)
    case("tests/nothing started", not os.path.exists(out))


def group_replay(d):
    helper(d)
    write(d, "s.vo", SURVIVE)
    out = os.path.join(d, "out")
    rec = os.path.join(d, "r.jsonl")
    r = subprocess.run([VO, "run", "--record", rec, "s.vo", "--", "return", out, "0.5"], cwd=d, capture_output=True,
                       text=True, timeout=30 * SLOW)
    case("replay/recorded", r.returncode == 0 and wait_for(out, 3) == "done", f"{r.returncode} {r.stderr[:300]}")
    os.remove(out)
    text = open(rec).read() if os.path.exists(rec) else ""
    case("replay/one detach event", text.count('"detach"') == 1, text[:500])
    r2 = subprocess.run([VO, "replay", rec], cwd=d, capture_output=True, text=True, timeout=30 * SLOW)
    case("replay/same output", r2.returncode == 0 and r2.stdout == r.stdout, f"{r2.returncode} {r2.stdout} {r2.stderr[:300]}")
    time.sleep(0.8 * SLOW)
    case("replay/nothing started", not os.path.exists(out))


ENV = """import std.process;

fn main() uses console, env("A_SET", "B_SET", "C_UNSET") {
    print(join(process.inherited(["B_SET", "C_UNSET", "A_SET"]), ";"));
    if len(args()) > 0 {
        print(join(process.inherited(["D_OTHER"]), ";"));
    }
}
"""


def group_env(d):
    write(d, "e.vo", ENV)
    env = dict(os.environ, A_SET="1", B_SET="2", D_OTHER="4")
    env.pop("C_UNSET", None)
    r = subprocess.run([VO, "run", "e.vo"], cwd=d, env=env, capture_output=True, text=True, timeout=30 * SLOW)
    case("env/named and set, in order", r.stdout == "B_SET=2;A_SET=1\n", f"{r.returncode} {r.stdout} {r.stderr[:300]}")
    r = subprocess.run([VO, "run", "e.vo", "--", "x"], cwd=d, env=env, capture_output=True, text=True, timeout=30 * SLOW)
    case("env/outside the scope is R0010", r.returncode == 70 and "R0010" in r.stderr, f"{r.returncode} {r.stderr[:300]}")


OPENER = """import std.process;

effects Opening = env("DBUS_SESSION_BUS_ADDRESS", "DISPLAY", "WAYLAND_DISPLAY"), process("xdg-open");

fn open(url: str) -> result[void] uses Opening {
    let vars = process.inherited(["DISPLAY", "WAYLAND_DISPLAY", "DBUS_SESSION_BUS_ADDRESS"]);
    return process.start_detached("xdg-open", [url], vars);
}

fn main() -> result[void] uses console, Opening {
    try open("https://example.test/a b?c=d&e");
    print("opened");
    return ok();
}
"""


def group_opener(d):
    bindir = os.path.join(d, "bin")
    os.makedirs(bindir)
    out = os.path.join(d, "opened")
    write(bindir, "xdg-open", f'#!/bin/sh\nprintf "%s\\n%s\\n" "$1" "$DISPLAY" > "{out}.tmp"; mv "{out}.tmp" "{out}"\n', 0o755)
    write(d, "o.vo", OPENER)
    env = dict(os.environ, PATH=bindir + ":" + os.environ.get("PATH", ""), DISPLAY=":9")
    env.pop("WAYLAND_DISPLAY", None)
    r = subprocess.run([VO, "run", "o.vo"], cwd=d, env=env, capture_output=True, text=True, timeout=30 * SLOW)
    case("opener/returns", r.returncode == 0 and r.stdout == "opened\n", f"{r.returncode} {r.stdout} {r.stderr[:300]}")
    case("opener/the URL unchanged and DISPLAY passed on", wait_for(out, 3) == "https://example.test/a b?c=d&e\n:9",
         open(out).read() if os.path.exists(out) else "nothing")


GROUPS = {"survive": group_survive, "leaks": group_leaks, "errors": group_errors, "streams": group_streams,
          "tests": group_tests, "replay": group_replay, "env": group_env, "opener": group_opener}


def main():
    args = sys.argv[1:]
    groups = args[args.index("--group") + 1].split(",") if "--group" in args else list(GROUPS)
    for g in groups:
        with tempfile.TemporaryDirectory() as d:
            GROUPS[g](os.path.realpath(d))
    print(f"detached: {len(groups)} groups, {cases} cases, {len(failures)} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
