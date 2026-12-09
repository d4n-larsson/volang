#!/usr/bin/env python3
"""Spec 089 (SC-002): clone(v) is independent at every depth.

  clone_check.py [--quick]     1,000 values (--quick 100)

One vo program builds values of a nested record type from seeded numbers, and for each: clones it twice
(one clone to change, one saved), makes one change to the first clone chosen by the value's index (a
field, a push to a list, a map key, a nested record's field, a list inside a map, an Option, an element
of a list of records), and prints whether the original still equals the saved clone and whether the
changed clone differs from it. Every line must be "true true".
VO_BIN picks the binary (bin/vo).
"""
import os
import random
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
SLOW = 20 if any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64", "instrumented", "stress")) else 1

PROGRAM = """import std.option;

record Leaf {
    n: int;
    words: list[str];
}

record Node {
    name: str;
    count: int;
    leaf: Leaf;
    leaves: list[Leaf];
    scores: map[str, int];
    groups: map[str, list[int]];
    maybe: option.Option[int];
}

fn make(seed: int) -> Node {
    let leaves = new list[Leaf];
    for i in 0..(seed % 4) {
        push(leaves, new Leaf { n: seed + i, words: [str(i), str(seed)] });
    }
    let scores = new map[str, int];
    set scores[str(seed % 7)] = seed;
    let groups = new map[str, list[int]];
    set groups["g"] = [seed, seed + 1];
    return new Node {
        name: "n" + str(seed),
        count: seed,
        leaf: new Leaf { n: seed * 2, words: ["w"] },
        leaves: leaves,
        scores: scores,
        groups: groups,
        maybe: option.Option.some(seed)
    };
}

fn change(c: Node, how: int) {
    if how == 0 {
        set c.count = c.count + 1;
    } else if how == 1 {
        push(c.leaf.words, "x");
    } else if how == 2 {
        set c.scores["new"] = 1;
    } else if how == 3 {
        set c.leaf.n = c.leaf.n + 1;
    } else if how == 4 {
        push(c.groups["g"], 9);
    } else if how == 5 {
        set c.maybe = option.Option.none;
    } else if how == 6 {
        push(c.leaves, new Leaf { n: 0, words: new list[str] });
    } else {
        if len(c.leaves) > 0 {
            push(c.leaves[0].words, "y");
        } else {
            set c.name = c.name + "!";
        }
    }
}

fn main() uses console {
    for seed in __SEEDS__ {
        let v = make(seed);
        let saved = clone(v);
        let c = clone(v);
        change(c, seed % 8);
        print(str(v == saved) + " " + str(c != v));
    }
}
"""


def main():
    count = 100 if "--quick" in sys.argv else 1000
    rnd = random.Random(89)
    seeds = [rnd.randrange(0, 10000) for _ in range(count)]
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, "c.vo"), "w") as f:
            f.write(PROGRAM.replace("__SEEDS__", "[" + ", ".join(map(str, seeds)) + "]"))
        r = subprocess.run([VO, "run", "--timeout", str(120 * SLOW), "c.vo"], cwd=d, capture_output=True, text=True,
                           timeout=600 * SLOW)
    lines = r.stdout.split("\n")[:-1]
    bad = [(s, l) for s, l in zip(seeds, lines) if l != "true true"]
    failures = 0
    if r.returncode != 0 or len(lines) != count:
        print(f"FAIL clone_check: exit {r.returncode}, {len(lines)} lines of {count}: {r.stderr[:500]}")
        failures += 1
    for s, l in bad[:10]:
        print(f"FAIL seed {s} (change {s % 8}): {l}")
    failures += len(bad)
    print(f"clone_check: {count} values, {failures} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
