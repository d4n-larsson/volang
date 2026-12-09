#!/usr/bin/env python3
"""Spec 091: every std example parses with the parser `vo test` uses for a program's examples.

std's examples are run by tests/doc_conformance.py, which reads them itself; this checks that the
toolchain's own example parser accepts the same lines. Every std example (from `vo doc --json`) becomes an
example line of one documented function in a scratch program; `vo test --json` must report no syntax
diagnostic (E01xx) and no E0605. Name errors are expected (std's names are unqualified there) and ignored.
VO_BIN picks the binary (bin/vo).
"""
import json
import re
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")


# Known: std examples the program parser refuses for reasons other than spec 091's form, kept visible here
# (follow-ups noted in specs/091-example-statements/results.md): the minimum int is not writable as a
# literal in a program (E0105), and doc_conformance.py compares VALUE as text; a function-valued field of
# a call's result, `expiring(...).value_at(t)`, is read as a method call (E0110).
KNOWN = {
    "shift_left(1, 63) is -9223372036854775808",
    "rotate_left(1, 63) is -9223372036854775808",
    "rotate_right(1, 1) is -9223372036854775808",
    "wrapping_add(9223372036854775807, 1) is -9223372036854775808",
    'expiring("t", 1000).value_at(999) == ok("t") is true',
    'expiring("t", 1000).value_at(1000) == err("expired at 1000, read at 1000") is true',
}


def main():
    r = subprocess.run([VO, "doc", "--json"], capture_output=True, text=True, timeout=120)
    modules = sorted({json.loads(l)["module"] for l in r.stdout.splitlines()
                      if l.startswith("{") and json.loads(l).get("module", "").startswith("std.")})
    examples = []
    for m in modules:
        out = subprocess.run([VO, "doc", "--json", m], capture_output=True, text=True, timeout=120).stdout
        for line in out.splitlines():
            if not line.startswith("{"):
                continue
            item = json.loads(line)
            for ex in item.get("examples") or ([item["example"]] if item.get("example") else []):
                examples.append(ex)
    with_statements = sum(1 for e in examples if e.startswith("let ") or "; " in e)
    known = [e for e in examples if e in KNOWN]
    examples = [e for e in examples if e not in KNOWN]
    bad = []
    chunk = 5  # vo shows at most 50 diagnostics: few examples per file, so a syntax error is never cut off
    with tempfile.TemporaryDirectory() as d:
        for start in range(0, len(examples), chunk):
            part = examples[start:start + chunk]
            # every std module imported, so `bytes.from_text(...)` in an example reads as std's module
            text = " ".join(part)
            imports = [f"import {m};" for m in modules if re.search(r"\b" + m.split(".")[-1] + r"\.", text)]
            lines = imports + ["", "# std's examples (spec 091)."] + ["#     " + e for e in part]
            path = os.path.join(d, f"examples{start}.vo")
            with open(path, "w") as f:
                f.write("\n".join(lines) + "\nexport fn f() -> int {\n    return 0;\n}\n")
            r = subprocess.run([VO, "test", "--json", path], capture_output=True, text=True, timeout=300)
            for line in (r.stdout + r.stderr).splitlines():
                if not line.startswith("{"):
                    continue
                rec = json.loads(line)
                code = rec.get("code", "")
                if rec.get("kind") == "summary" and rec.get("truncated"):
                    bad.append(f"examples {start}..{start + chunk}: {rec['truncated']} diagnostics not shown")
                if rec.get("kind") == "diagnostic" and (code.startswith("E01") or code == "E0605"):
                    row = rec.get("start", {}).get("line", 0)
                    bad.append(f"{code} {rec.get('message', '')} in: {lines[row - 1][6:] if 0 < row <= len(lines) else '?'}")
    for b in bad[:20]:
        print("FAIL " + b[:300])
    print(f"example_forms: {len(examples) + len(known)} std examples ({with_statements} with statements), "
          f"{len(known)} known exceptions, {len(bad)} failures")
    if len(examples) < 300:
        print("FAIL example_forms: too few examples found: is build/vo built?")
        return 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
