#!/usr/bin/env python3
"""Spec 125 research R2: what the VM executes, per speed program.

  vm_profile.py [--top N] [--json] [PROGRAM...]
  vm_profile.py --native [PROGRAM...]

Runs build-profile/vo (`make PROFILE=1`) on each tests/speed/vm program (or the names given) and prints
the top N opcodes and consecutive pairs by count, with their shares of all dispatches, and calls and
returns per dispatch. With --json, prints one object per program instead. Counts, not times: a
technique is still judged by tests/speed.py --vm.

--native (spec 144): build-profile-native/vo (`make PROFILE=1 NATIVE=1`) runs them and the tests of every
example, and what is printed is how often native code handed an instruction to the interpreter, per 1,000
steps. (Tasks and workers are processes of their own: their counts are left out.) More than one fails, as part of
`make gate`; remembered calls (spec 140) don't count, since they are the interpreter's on purpose.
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


def native(names):
    vo = os.path.join(ROOT, "build-profile-native", "vo")
    if not os.path.exists(vo):
        sys.exit("vm_profile: build-profile-native/vo is missing; run `make PROFILE=1 NATIVE=1`")
    runs = [(n, ["run", os.path.join(SPEED, n + ".vo")]) for n in sorted(f[:-3] for f in os.listdir(SPEED) if f.endswith(".vo"))]
    runs += [(e, ["test", os.path.join(ROOT, "examples", e, "src", "main.vo")]) for e in sorted(os.listdir(os.path.join(ROOT, "examples")))
             if os.path.exists(os.path.join(ROOT, "examples", e, "src", "main.vo"))]
    bad = 0
    for name, cmd in runs:
        if names and name not in names:
            continue
        r = subprocess.run([vo, *cmd], capture_output=True, text=True)
        if r.returncode:
            sys.exit(f"vm_profile: {name}: exit {r.returncode}\n{r.stdout[-500:]}{r.stderr[:500]}")
        p = json.loads(r.stderr.strip().splitlines()[-1])
        given, steps = p["handed_over"], max(p["steps"], 1)
        most = sorted(given.items(), key=lambda kv: -kv[1])[:6]
        print(f"{name:<18} {steps:>12,} steps {sum(given.values()) * 1000 / steps:>8.2f} per 1,000: "
              + ", ".join(f"{k} {v * 1000 / steps:.2f}" for k, v in most))
        over = sum(v for k, v in given.items() if not k.endswith("_pure")) * 1000 / steps
        if over > 1:
            print(f"vm_profile: {name}: {over:.2f} per 1,000 steps without remembered calls (at most 1)")
            bad = 1
    return bad


def main():
    args = sys.argv[1:]
    if "--native" in args:
        return native([a for a in args if a != "--native"])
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
