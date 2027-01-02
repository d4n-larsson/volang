#!/usr/bin/env python3
"""Specs 167 and 171, SC-001: std.window's drawing equals its plain-vo version on at least 1,000 generated inputs
each. The golden case library/window_reference runs every prop with --seed 1 (100 inputs per function);
this runs it with --seed 2 to 10. VO_BIN picks the binary (bin/vo)."""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN") or os.path.join(ROOT, "bin", "vo")
CASE = os.path.join(ROOT, "tests", "cases", "library", "window_reference.vo")


def main():
    failures = 0
    for seed in range(2, 11):
        r = subprocess.run([VO, "test", "--seed", str(seed), CASE], capture_output=True, text=True, timeout=600)
        if r.returncode != 0:
            failures += 1
            print(f"FAIL seed {seed}:\n{r.stdout[-2000:]}{r.stderr[-1000:]}")
    print(f"window_seeds: seeds 2 to 10, 9 props each, {failures} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
