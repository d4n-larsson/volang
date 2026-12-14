#!/usr/bin/env python3
"""Spec 125 research R2: what the VM executes, per speed program.

  vm_profile.py [--top N] [--json] [PROGRAM...]

Runs build-profile/vo (`make PROFILE=1`) on each tests/speed/vm program (or the names given) and prints
the top N opcodes and consecutive pairs by count, with their shares of all dispatches, and calls and
returns per dispatch. With --json, prints one object per program instead. Counts, not times: a
technique is still judged by tests/speed.py --vm.
"""
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SPEED = os.path.join(ROOT, "tests", "speed", "vm")
PROFILE = os.path.join(ROOT, "build-profile", "vo")
VO = os.path.join(ROOT, "bin", "vo")


def profile(name):
    r = subprocess.run([VO, "run", name + ".vo"], cwd=SPEED, capture_output=True, text=True,
                       env=dict(os.environ, VO_BIN=PROFILE))
    want = open(os.path.join(SPEED, name + ".out")).read()
    if r.returncode != 0 or r.stdout != want:
        sys.exit(f"vm_profile: {name} printed {r.stdout[:80]!r} (exit {r.returncode})")
    return json.loads(r.stderr.strip().splitlines()[-1])


def main():
    args = sys.argv[1:]
    top = 20
    if "--top" in args:
        top = int(args[args.index("--top") + 1])
        del args[args.index("--top"):args.index("--top") + 2]
    as_json = "--json" in args
    args = [a for a in args if a != "--json"]
    if not os.path.exists(PROFILE):
        sys.exit("vm_profile: build-profile/vo is missing; run `make PROFILE=1`")
    names = args or sorted(f[:-3] for f in os.listdir(SPEED) if f.endswith(".vo"))
    for n in names:
        p = profile(n)
        if as_json:
            print(json.dumps({"program": n, **p}))
            continue
        total = sum(p["ops"].values())
        print(f"== {n}: {total:,} dispatches; {p['calls'] / total:.1%} calls, {p['returns'] / total:.1%} returns, "
              f"{p['slots_zeroed'] / max(p['calls'], 1):.1f} slots zeroed per call")
        for title, counts in (("opcodes", p["ops"]), ("pairs", p["pairs"])):
            print(f"  {title}:")
            for k, v in sorted(counts.items(), key=lambda kv: -kv[1])[:top]:
                print(f"    {v / total:6.1%} {v:>14,}  {k}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
