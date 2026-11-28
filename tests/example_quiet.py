#!/usr/bin/env python3
"""Spec 067 (research R2; FR-002, FR-003): what an example line causes is reported in that line.

Queries and edits read example lines quietly: a diagnostic positioned in an example line is dropped, and
an error there makes the line unread. That is only right if every diagnostic an example causes is
positioned in its own line. `vo test` reports them all, so for every program with example lines under
tests/cases/doc_examples, tests/cases/doc and tests/cases/query/examples:
  - every diagnostic of `vo test --json` that `vo check --json` does not report is in an example line;
  - `vo check --json` reports nothing in an example line.
"""
import glob
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN", os.path.join(ROOT, "bin", "vo"))
EXAMPLE = re.compile(r"^\s*#     \S")


def diagnostics(command, path):
    p = subprocess.run([VO, command, "--json", os.path.basename(path)], cwd=os.path.dirname(path),
                       capture_output=True, text=True, timeout=120)
    out = set()
    for line in (p.stdout + p.stderr).splitlines():
        if line.startswith('{"v":1,"kind":"diagnostic"'):
            r = json.loads(line)
            out.add((r["code"], r["file"], r["start"]["line"], r["start"]["col"]))
    return out


def main():
    problems, programs = [], 0
    files = [f for d in ("doc_examples", "doc", "query/examples")
             for f in sorted(glob.glob(os.path.join(ROOT, "tests", "cases", d, "*.vo")))]
    for path in files:
        lines = open(path, encoding="utf-8").read().split("\n")
        if not any(EXAMPLE.match(l) for l in lines):
            continue
        programs += 1
        in_example = lambda d: d[1] == os.path.basename(path) and EXAMPLE.match(lines[d[2] - 1])
        checked, tested = diagnostics("check", path), diagnostics("test", path)
        rel = os.path.relpath(path, ROOT)
        for d in sorted(tested - checked):
            if not in_example(d):
                problems.append(f"{rel}: {d[0]} at {d[2]}:{d[3]} comes from an example but is not in its line")
        for d in sorted(checked):
            if in_example(d):
                problems.append(f"{rel}: `vo check` reports {d[0]} in the example line {d[2]}")
    for p in problems:
        print("FAIL", p)
    print(f"example_quiet: {programs} programs, {len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
