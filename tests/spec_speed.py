#!/usr/bin/env python3
"""Spec 064 FR-016: a `vo.spec` makes `vo check` at most 10% slower. A generated program with 1,000
requirements, 1,000 annotated functions (100 of them under a budget) and 1,000 annotated tests is checked
with its `vo.spec` and with the file moved away (IDs are then checked by shape only); 31 pairs of runs,
the slowdown is the median over the pairs (the method of tests/structure_speed.py). Needs an idle
machine: in `make gate`, not `make test`.
"""
import os
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
N = 1000


def generated(d):
    spec, src = [], []
    for i in range(N):
        spec.append(f"FR-{i:04d} Function number {i} adds {i % 9} to its argument.\n")
        if i % 10 == 0:
            spec.append("    pure\n")
        src.append(f'@spec("FR-{i:04d}")\nfn add{i}(x: int) -> int {{\n    return x + {i % 9};\n}}\n\n'
                   f'@spec("FR-{i:04d}")\ntest "adds {i}" {{\n    expect_eq(add{i}(1), {1 + i % 9});\n}}\n')
    open(os.path.join(d, "main.vo"), "w").write("\n".join(src))
    return "".join(spec)


def once(d):
    t = time.monotonic()
    p = subprocess.run([VO, "check", "main.vo"], cwd=d, capture_output=True, timeout=120)
    if p.returncode:
        sys.exit("spec_speed: the generated program does not check:\n" + p.stdout.decode()[:600])
    return time.monotonic() - t


def main():
    with tempfile.TemporaryDirectory() as d:
        spec = generated(d)
        path = os.path.join(d, "vo.spec")

        def run(with_spec):
            if with_spec:
                open(path, "w").write(spec)
            elif os.path.exists(path):
                os.remove(path)
            return once(d)
        a, b = [], []
        for i in range(31):
            if i % 2:
                b.append(run(True))
                a.append(run(False))
            else:
                a.append(run(False))
                b.append(run(True))
    slow = statistics.median(y / x for x, y in zip(a, b))
    ok = slow <= 1.10
    print(f"spec_speed: {N} requirements, without vo.spec {min(a) * 1000:.0f} ms, with {min(b) * 1000:.0f} ms, "
          f"median slowdown {(slow - 1) * 100:+.1f}% (limit +10%): {'ok' if ok else 'FAIL'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
