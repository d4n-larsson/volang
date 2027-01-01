#!/usr/bin/env python3
"""vo run --profile (spec 159): shares of known programs, every way a run can end, and no change to the program."""
import json
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN", os.path.join(ROOT, "build", "vo"))
bad = 0


def check(ok, what):
    global bad
    if not ok:
        bad += 1
        print("FAIL", what)


def run(text, *opts, args=()):
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, "main.vo"), "w") as f:
            f.write(text)
        p = subprocess.run([VO, "run", "--timeout", "60", *opts, "main.vo", *(["--", *args] if args else [])], cwd=d,
                           capture_output=True, text=True, timeout=120)
        return p.returncode, p.stdout, p.stderr


def profile(text, *opts):
    code, out, err = run(text, "--profile", "--json", *opts)
    recs = [json.loads(x) for x in err.splitlines() if x.startswith("{")]
    recs = [r for r in recs if r["kind"] == "profile"]
    check(len(recs) == 1, f"one profile record, found {len(recs)}: {err[:300]}")
    r = recs[0] if recs else {"samples": 0, "cpu_ms": 0, "functions": []}
    return code, out, r, {f["name"]: f for f in r["functions"]}


def share(r, fs, name, key="self"):
    return 100.0 * fs.get(name, {key: 0})[key] / max(r["samples"], 1)


# One function does three times the work of the other; neither calls anything.
LOOPS = """fn work(n: int) -> int {
    var x = 1;
    for i in 0..n { set x = (x * 31 + i) % 1000003; }
    return x;
}

fn big(n: int) -> int {
    var x = 1;
    for i in 0..n { set x = (x * 31 + i) % 1000003; }
    return x;
}

fn small(n: int) -> int {
    var x = 1;
    for i in 0..n { set x = (x * 31 + i) % 1000003; }
    return x;
}

fn outer(n: int) -> int { return work(n) + big(n * 3) + small(n - 2950000); }

fn main() uses console {
    var t = 0;
    for i in 0..40 { set t = t + outer(3000000 + i); }
    print(str(t));
}
"""
code, out, r, fs = profile(LOOPS)
check(code == 0 and out == run(LOOPS)[1], "the program's output is the same")
check(r["samples"] >= 50, f"enough samples: {r['samples']}")
check(abs(share(r, fs, "big") - 75) <= 7, f"big has 75%: {share(r, fs, 'big'):.1f}")
check(abs(share(r, fs, "work") - 25) <= 7, f"work has 25%: {share(r, fs, 'work'):.1f}")
check(share(r, fs, "outer", "total") >= 97, "outer's total has both")
check(share(r, fs, "main", "total") >= 99, "main's total is everything")

# fib has five parameters, so its results are not remembered (spec 140). Small functions called natively, an anonymous function, recursion (counted once in a sample), a builtin.
CALLS = """fn fib(n: int, a: int, b: int, c: int, d: int) -> int {
    if n < 2 { return n; }
    return fib(n - 1, b, c, d, a) + fib(n - 2, c, d, a, b);
}

fn main() uses console {
    print(str(fib(34, 1, 2, 3, 4)));
}
"""
code, out, r, fs = profile(CALLS)
check(out == "5702887\n", "fib's output")
check(share(r, fs, "fib") >= 97, f"fib has all of it: {share(r, fs, 'fib'):.1f}")
check(fs.get("fib", {"total": 0})["total"] <= r["samples"], "a recursive function counts once in a sample")

ANY = """fn main() uses console {
    var xs: list[int] = [];
    for i in 0..1000 { push(xs, i); }
    var t = 0;
    for i in 0..20000 {
        if any(xs, fn(x) => x * 7 % 1009 == 2000 + i) { set t = t + 1; }
    }
    print(str(t));
}
"""
code, out, r, fs = profile(ANY)
lam = [f for f in r["functions"] if f["name"] not in ("main",)]
check(len(lam) == 1 and lam[0]["start"]["line"] == 6, f"the anonymous function has its place: {lam}")

SORT = """fn sorted(xs: list[int]) -> int {
    var ys = slice(xs, 0, len(xs));
    sort(ys);
    return ys[0];
}

fn main() uses console {
    var xs: list[int] = [];
    for i in 0..300000 { push(xs, i * 7919 % 1000003); }
    var t = 0;
    for _ in 0..10 { set t = t + sorted(xs); }
    print(str(t));
}
"""
code, out, r, fs = profile(SORT)
check(share(r, fs, "sorted") >= 60, f"a builtin's time is its caller's: {share(r, fs, 'sorted'):.1f}")

# Every way to end.
BUSY = "fn busy() -> int { var x = 1; for i in 0..50000000 { set x = (x * 31 + i) % 1000003; } return x; }\n"
for what, body, opts, want in [
    ("exit", "print(str(busy())); exit(3);", [], 3),
    ("a runtime error", "let xs = [busy()]; print(str(xs[len(xs)]));", [], None),
    ("a time limit", "while true { print(str(busy())); }", ["--timeout", "1"], 124),
]:
    text = BUSY + "fn main() uses console { " + body + " }\n"
    plain = run(text, *opts)[0]
    code, _, r, fs = profile(text, *opts)
    check(code == plain and (want is None or code == want), f"{what}: status {code}, without --profile {plain}")
    check(share(r, fs, "busy") >= 90, f"{what}: busy has the time: {share(r, fs, 'busy'):.1f}")

# Deep recursion, collections and sleeping: nothing changes.
DEEP = """import std.time;

fn depth(n: int) -> int {
    if n == 0 { return 0; }
    return 1 + depth(n - 1);
}

fn main() uses console, clock {
    var t = 0;
    for _ in 0..100 { set t = t + depth(100000); }
    var s = 0;
    for i in 0..300000 { set s = s + len("a" + str(i)); }
    let from = now_ms();
    time.sleep(300);
    print(str(t) + " " + str(s) + " " + str(now_ms() - from >= 300));
}
"""
plain = run(DEEP)
code, out, r, fs = profile(DEEP)
check((code, out) == plain[:2] and code == 0, f"deep recursion: {code} {out} {plain}")

# The text report: small, with 0.4% of the work, is left out, and those after it with no time of their own are not.
code, out, err = run(LOOPS, "--profile")
check(re.match(r"profile: \d+\.\d\d s of CPU time, \d+ samples\n +self +total +function\n", err), f"the heading: {err[:200]}")
rows = re.findall(r"^ +([\d.]+)% +([\d.]+)%  (.+) \(main\.vo:(\d+):\d+\)$", err, re.M)
check(rows and rows[0][2] == "big" and rows[0][3] == "7", f"big is first: {err}")
# (main and outer have no work of their own; a stray sample in one of them decides their order)
check([r[2] for r in rows[:2]] == ["big", "work"] and sorted(r[2] for r in rows[2:]) == ["main", "outer"] and err.endswith("  and 1 more\n"), f"the rows: {err}")
code, out, err = run('fn main() uses console { print("hi"); }\n', "--profile")
check(code == 0 and out == "hi\n" and "too short" in err, f"a short run says so: {err}")

print(f"profile: {bad} problems")
sys.exit(1 if bad else 0)
