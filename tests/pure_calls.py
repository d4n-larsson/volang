#!/usr/bin/env python3
"""Spec 140: which functions' results are remembered, read from build-profile/vo (`make PROFILE=1`).

What a program prints can't show most mistakes here: a function remembered that reads the time, or one of
std.crypto's, gives the right answer in every test that is fast enough. Each case names the functions that
must be remembered; any other one fails. Run by `make gate`.
"""
import json
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
PROFILE = os.path.join(ROOT, "build-profile", "vo")
LOOP = "    var t = 0;\n    for i in 0..n {\n        set t = t + i;\n    }\n    return t;\n"
SUM = "fn sum(n: int) -> int {\n" + LOOP + "}\n"


def program(items, calls, uses="console"):
    return items + "fn main() uses " + uses + " {\n    for _ in 0..3 {\n" + "".join(
        f"        print(str({c}));\n" for c in calls) + "    }\n}\n"


CASES = {
    "a loop": (program(SUM, ["sum(9)"]), {"sum"}),
    "through another function": (program(SUM + "fn two(n: int) -> int {\n    return sum(n) * 2;\n}\n", ["two(9)"]), {"two", "sum"}),
    "neither loop nor call": (program("fn add(a: int, b: int) -> int {\n    return a + b;\n}\n", ["add(1, 2)"]), set()),
    "a str parameter": (program("fn size(s: str) -> int {\n    var t = 0;\n    for c in s {\n        set t = t + ord(c);\n    }\n    return t;\n}\n",
                                ['size("ab")']), set()),
    "five parameters": (program("fn f(a: int, b: int, c: int, d: int, e: int) -> int {\n    return a + b + c + d + g(e);\n}\n"
                                "fn g(n: int) -> int {\n" + LOOP + "}\n", ["f(1, 2, 3, 4, 5)"]), {"g"}),
    "a function value": (program("fn f(n: int) -> int {\n    return len(map([n], fn(x) => x + 1));\n}\nfn g(n: int) -> int {\n    return f(n) + 1;\n}\n",
                                 ["g(1)"]), set()),
    "an effect": (program("fn f(n: int) -> int uses console {\n    print(str(n));\n    return g(n);\n}\nfn g(n: int) -> int {\n" + LOOP + "}\n",
                          ["f(1)"]), {"g"}),
    "a deadline": (program("import std.workers;\n\n" + SUM +
                           "fn in_time(n: int) -> bool {\n    match workers.with_deadline(1000, fn() => sum(n)) {\n"
                           "        case ok(_) {\n            return true;\n        }\n        case err(_) {\n            return false;\n        }\n    }\n}\n",
                           ["in_time(9)"]), set()),
    "a hash": (program("import std.bytes;\nimport std.crypto;\n\nfn f(n: int) -> int {\n"
                       "    return len(crypto.sha256(bytes.from_text(str(n))));\n}\n", ["f(1)"]), set()),
}


def main():
    if not os.path.exists(PROFILE):
        sys.exit("pure_calls: build-profile/vo is missing; run `make PROFILE=1`")
    bad = 0
    with tempfile.TemporaryDirectory() as tmp:
        for name, (text, want) in CASES.items():
            path = os.path.join(tmp, "main.vo")
            with open(path, "w") as f:
                f.write(text)
            r = subprocess.run([VO, "run", path], capture_output=True, text=True, env=dict(os.environ, VO_BIN=PROFILE))
            plain = subprocess.run([VO, "run", path], capture_output=True, text=True)
            if r.returncode or r.stdout != plain.stdout:
                print(f"FAIL {name}: exit {r.returncode}\n{r.stdout}{r.stderr[-600:]}")
                bad += 1
                continue
            got = json.loads(r.stderr.strip().splitlines()[-1])["remembered"]
            if set(got) != want or (want and not any(v[0] for v in got.values())):
                print(f"FAIL {name}: remembered {got}, want {sorted(want)}, with hits")
                bad += 1
    print(f"pure_calls: {len(CASES)} programs, {bad} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
