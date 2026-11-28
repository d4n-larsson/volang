#!/usr/bin/env python3
"""Malformed-input fuzzer (SC-007): no crash, no hang, always structured output.

Usage: python3 tests/fuzz.py --iterations N --seed S
"""
import argparse
import json
import os
import random
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
WORK = os.path.join(ROOT, "build", "fuzz")
FAILS = os.path.join(ROOT, "build", "fuzz-failures")
ALLOWED = set(range(0, 64)) | {65, 70, 124}


def corpus():
    files = []
    for d, _, names in os.walk(os.path.join(ROOT, "tests", "cases")):
        files += [os.path.join(d, n) for n in names if n.endswith(".vo")]
    return sorted(files)


def mutate(data, rng):
    data = bytearray(data)
    for _ in range(rng.randint(1, 5)):
        op = rng.randrange(6)
        n = len(data)
        if op == 0 and n:  # delete bytes
            i = rng.randrange(n)
            del data[i:i + rng.randint(1, 3)]
        elif op == 1 and n:  # duplicate a token-sized chunk
            i = rng.randrange(n)
            data[i:i] = data[i:i + rng.randint(1, 8)]
        elif op == 2 and n > 1:  # swap two bytes
            i, j = rng.randrange(n), rng.randrange(n)
            data[i], data[j] = data[j], data[i]
        elif op == 3 and n:  # delete a token-sized chunk
            i = rng.randrange(n)
            del data[i:i + rng.randint(1, 8)]
        elif op == 4:  # insert random bytes, including invalid UTF-8
            i = rng.randrange(n + 1)
            data[i:i] = bytes(rng.randrange(256) for _ in range(rng.randint(1, 4)))
        else:  # insert syntax-shaped noise
            i = rng.randrange(n + 1)
            data[i:i] = rng.choice([b"{", b"}", b"(", b")", b";", b",", b"\"", b"\n",
                                    # spec 042: raw strings, the \\u escape, exponents, a text loop
                                    b"`", b"\\u{", b"\\u{e5}", b"\\r", b"1e", b"e+9", b"for c in \"ab\" ",
                                    b"let ", b"fn ", b"match ", b"case ", b"[", b"]", b"..", b"#",
                                    # v2: effects, functions as values, generics
                                    b" uses ", b"console", b"file.write(\"out/\")", b"env(\"X\")",
                                    b"fn(", b"-> ", b"fn(x: int) { return x; }", b")(", b"[T]",
                                    b"[T: ordered]", b": effects", b"sort_by(", b"map(", b"new Box[int] ",
                                    b"uses E", b"Stack[", b"fold(",
                                    # spec 029: field annotations, records without fields
                                    b"@size(1, 2)\n", b"@range(-1.5, ", b"@default(", b"@default([])\n",
                                    b"@pattern(\"[a-z\")\n", b"@header(\"X\")", b"@", b"new P {}", b"{}",
                                    # spec 030: effect sets
                                    b"\neffects S = ", b"\neffects S = file.read(\"x/\");\n", b"export effects ",
                                    b"uses Storage", b"uses console, Storage", b"effects ", b"Storage",
                                    # spec 031: constants
                                    b"\nconst a = ", b"\nconst a: int = 1;\n", b"export const ", b"const A = 1 +;",
                                    b"\nconst a = a;\n", b"const x = 1;", b"const ", b"max_items",
                                    # spec 058: module imports and qualified names
                                    b"\nimport ;\n", b"\nimport a..b;\n", b"\nimport std.json\n", b"\nimport std.json;\n",
                                    b"\nimport std;\n", b"json.", b"json.1", b"new json. {", b"json.Json.",
                                    b"uses json.", b"json.Json[", b"json.parse_json(", b"bytes.", b"\nimport std.bytes;\n",
                                    # spec 059: untyped anonymous functions and `=>`
                                    b"=>", b"fn(a,) =>", b"fn(a b)", b"fn(a) =>;", b"fn(a) => {", b"fn(a: ) =>",
                                    b"fn(x) => x", b"fn(a, b) => a + b", b"fn() =>", b" => ",
                                    # spec 060: value arms, `else`, case fields
                                    b"case 200 {", b"case -1 {", b"case \"a\" {", b"else {", b"case x.y {",
                                    b"else { } case 1 { }", b" { a: int; b: str; }", b"T.c { a: 1, b: 2 }", b"T.c {",
                                    b"T.c { a"])
    return bytes(data)


ENV = None       # the inherited environment, unless --stress
SLOW = 1


def run(args, path):
    try:
        p = subprocess.run([VO] + args + [path], capture_output=True, timeout=5 * SLOW,
                           stdin=subprocess.DEVNULL, cwd=WORK, env=ENV)
    except subprocess.TimeoutExpired:
        return None, b"", b""
    return p.returncode, p.stdout, p.stderr


def problem(args, path):
    code, out, err = run(args, path)
    if code is None:
        return "hung (killed after 5 s)"
    if code not in ALLOWED:
        return f"exit status {code}"
    if args[0] == "check":
        for line in out.decode("utf-8", "replace").splitlines():
            try:
                rec = json.loads(line)
            except ValueError:
                return f"stdout line is not JSON: {line[:120]!r}"
            if rec.get("v") != 1:
                return f"record without \"v\":1: {line[:120]!r}"
    return None


def manifests(n, rng):
    """Spec 061: n manifests of lines built from valid and broken pieces (versions, `indirect`, noise),
    beside a program that imports a package. `vo check --json` must end with a status and JSON records,
    and its manifest errors must be E0703 or E0704."""
    d = os.path.join(WORK, "manifest")
    os.makedirs(os.path.join(d, "pk"), exist_ok=True)
    open(os.path.join(d, "pk", "m.vo"), "w").write("export fn v() -> int {\n    return 1;\n}\n")
    open(os.path.join(d, "main.vo"), "w").write("import pk.m;\n\nfn main() uses console {\n    print(str(m.v()));\n}\n")
    names = ["pk", "a", "b9", "std", "9x", "p-q", ""]
    hashes = ["sha256:" + "ab" * 32, "sha256:" + "AB" * 32, "sha256:" + "a" * 63, "sha1:" + "ab" * 32, "sha256:"]
    urls = ["https://h.example/r", "https://h.example/r.git", "https://h.example/r#sub", "https://h.example/a.tar.gz",
            "http://h.example/r", "https://u@h.example/r", "https://", "ftp://x/y", ""]
    vers = ["@1.2.3", "@0.0.0", "@v1.2.3", "@1.2", "@1.2.3.4", "@-1.0.0", "@99999999999999999999.0.0", "@1.2.3-rc1", "@", "@@1.0.0",
            "@1.2.x", "", ""]
    tails = ["", "", " indirect", " indirect indirect", " direct", " indirect x", "\tindirect", " INDIRECT", " \x00", " \x7f"]
    failures = 0
    for i in range(n):
        lines = []
        for _ in range(rng.randint(1, 6)):
            line = f"{rng.choice(names)} {rng.choice(['pk', '../x', '/abs', 'pk pk'])} {rng.choice(hashes)} {rng.choice(urls)}{rng.choice(vers)}{rng.choice(tails)}"
            if rng.random() < 0.3:
                at = rng.randrange(len(line) + 1)
                line = line[:at] + rng.choice(["@", " ", "#", "indirect", "\r", "\x01", "é", "0"]) + line[at + rng.randint(0, 2):]
            lines.append(line)
        text = "\n".join(lines) + rng.choice(["\n", "", "\r\n"])
        open(os.path.join(d, "vo.packages"), "w").write(text)
        path = os.path.join(d, "main.vo")
        why = problem(["check", "--json"], path)
        if not why:
            out = run(["check", "--json"], path)[1].decode("utf-8", "replace")
            codes = {json.loads(line).get("code") for line in out.splitlines() if "vo.packages" in line and '"diagnostic"' in line}
            if codes - {"E0703", "E0704", "E0709"}:
                why = f"manifest diagnostics {sorted(codes)}"
        if why:
            failures += 1
            os.makedirs(FAILS, exist_ok=True)
            keep = os.path.join(FAILS, f"manifest-seed-{i}.packages")
            open(keep, "w").write(text)
            print(f"FAIL manifest {keep}: {why}")
    return failures


def specs(n, rng):
    """Spec 064: n damaged `vo.spec` files beside a program that names requirements. `vo check --json`,
    `vo spec status --json` and `vo query --json specs` must end with a status and JSON records."""
    d = os.path.join(WORK, "spec")
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, "main.vo"), "w").write(
        'const host = "api.example.com";\n\n@spec("FR-001", "US1/AC1")\nfn save(last: int) -> int {\n'
        '    return todo("FR-002", "the rest");\n}\n\n@spec("FR-001")\ntest "saves" {\n    expect_eq(save(1), 2);\n}\n')
    base = (b"# requirements\nFR-001 A note is saved.\n    uses net(host), file.read(\"data/\")\n"
            b"FR-002 Notes are listed.\n    pure\nUS1 A visitor keeps notes.\nUS1/AC1 Saving shows the note.\n")
    noise = [b"    uses ", b"    pure\n", b"uses", b"pure", b"\t", b"  ", b"\r", b"\n", b"#", b"/", b"//", b"FR-001 ",
             b"net(", b")", b"\"", b",", b"E", b"console", b"host", b"file.write(\"../\")", b"\x01", b"\xff", b"x" * 1100]
    failures = 0
    for i in range(n):
        data = bytearray(base)
        for _ in range(rng.randint(1, 5)):
            at = rng.randrange(len(data) + 1)
            if rng.random() < 0.5:
                data[at:at] = rng.choice(noise)
            else:
                del data[at:at + rng.randint(1, 12)]
        open(os.path.join(d, "vo.spec"), "wb").write(bytes(data))
        path = os.path.join(d, "main.vo")
        for args in (["check", "--json"], ["spec", "status", "--json"], ["query", "--json", "specs"]):
            why = problem(args, path)
            if why:
                failures += 1
                os.makedirs(FAILS, exist_ok=True)
                keep = os.path.join(FAILS, f"spec-seed-{i}.spec")
                open(keep, "wb").write(bytes(data))
                print(f"FAIL vo {' '.join(args)} {keep}: {why}")
                break
    return failures


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iterations", type=int, default=200)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--stress", action="store_true", help="run with build-stress/vo, collecting every 16th allocation")
    ap.add_argument("--manifests", type=int, default=0, help="spec 061: this many generated vo.packages files instead")
    ap.add_argument("--specs", type=int, default=0, help="spec 064: this many damaged vo.spec files instead")
    a = ap.parse_args()
    global ENV, SLOW
    if a.stress:
        ENV = dict(os.environ, VO_BIN=os.path.join(ROOT, "build-stress", "vo"), VO_GC_STRESS="16")
        SLOW = 4
    rng = random.Random(a.seed)
    os.makedirs(WORK, exist_ok=True)
    if a.manifests:
        failures = manifests(a.manifests, rng)
        print(f"fuzz: {a.manifests} manifests, {failures} failures")
        return 1 if failures else 0
    if a.specs:
        failures = specs(a.specs, rng)
        print(f"fuzz: {a.specs} vo.spec files, {failures} failures")
        return 1 if failures else 0
    files = corpus()
    if a.stress:  # the cases tests/run.sh --stress skips (`<case>.stress-every` is `skip`) do not fit that build
        def skipped(f):
            mark = f[:-3] + ".stress-every"
            return os.path.exists(mark) and open(mark).read().strip() == "skip"
        files = [f for f in files if not skipped(f)]
    if not files:
        print("fuzz: empty corpus")
        return 0
    hello = os.path.join(ROOT, "tests", "cases", "run", "hello.vo")
    run_ready = os.path.exists(hello) and run(["run"], hello)[0] != 125
    commands = [["check", "--json"]] + ([["run", "--timeout", "2"]] if run_ready else [])
    failures = 0
    for i in range(a.iterations):
        src = rng.choice(files)
        with open(src, "rb") as f:
            data = mutate(f.read(), rng)
        path = os.path.join(WORK, "case.vo")
        with open(path, "wb") as f:
            f.write(data)
        for args in commands:
            why = problem(args, path)
            if why:
                failures += 1
                os.makedirs(FAILS, exist_ok=True)
                keep = os.path.join(FAILS, f"seed{a.seed}-{i}.vo")
                with open(keep, "wb") as f:
                    f.write(data)
                print(f"FAIL vo {' '.join(args)} {keep}: {why} (from {os.path.relpath(src, ROOT)})")
    print(f"fuzz: {a.iterations} iterations, commands {[c[0] for c in commands]}, {failures} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
