#!/usr/bin/env python3
"""Spec 088 (SC-003): std.text.display_width against the Unicode 16.0.0 data.

  text_width.py           every code point (but surrogates), then 50 sequences

The per-code-point widths are derived here from the data files in build/unicode-16.0.0/ (fetched by
tools/unicode_width.py) with this file's own parsing, independent of the generated C table:
control or Mn/Me/Cf or U+1160..U+11FF, variation selectors, emoji modifiers, tags: 0; East Asian Width
W or F, or Emoji_Presentation (but regional indicators): 2; else 1. The sequences are checked by hand.
VO_BIN picks the binary (bin/vo).
"""
import json
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
SLOW = 20 if any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64", "instrumented")) else 1
DATA = os.path.join(ROOT, "build", "unicode-16.0.0")

# (text, width): checked by hand against what xterm, GNOME Terminal and kitty show
SEQUENCES = [
    ("", 0), ("a", 1), ("abc", 3), ("\t", 0), ("a\nb", 2), ("\x7f", 0),
    ("é", 1), ("é", 1), ("é̂", 1), ("नमस्ते", 4),
    ("日本", 4), ("한국어", 6), ("각", 2), ("Ａ", 2), ("ｱ", 1),
    ("👍", 2), ("👍🏽", 2), ("👍︎", 1), ("☺", 1), ("☺️", 2), ("❤", 1), ("❤️", 2),
    ("1️⃣", 2), ("#️⃣", 2),
    ("👨‍👩‍👧", 2), ("👩🏽‍💻", 2), ("🏳️‍🌈", 2), ("❤️‍🔥", 2),
    ("🇸🇪", 2), ("🇸🇪🇫🇮", 4), ("🇸", 1),
    ("a👍b", 4), ("日a本", 5), ("​", 0), ("‍", 0), ("­", 0),
    ("﻿", 0), ("\U000e0041", 0), ("😀😃", 4), ("🙂🙃", 4), ("⌚", 2), ("⏰", 2),
    ("✅", 2), ("✔", 1), ("✔️", 2), ("中文字", 6), ("ｶﾀｶﾅ", 4), ("〜", 2), ("…", 1),
    ("🧑‍🤝‍🧑", 2),
]


def ranges(path, keep):
    out = []
    for line in open(path, encoding="utf-8"):
        line = line.split("#")[0].strip()
        if not line:
            continue
        cps, prop = [x.strip() for x in line.split(";")[:2]]
        if keep(prop):
            a, _, b = cps.partition("..")
            out.append((int(a, 16), int(b or a, 16)))
    return out


def width_table():
    w = [1] * 0x110000
    for a, b in ranges(os.path.join(DATA, "EastAsianWidth.txt"), lambda p: p in ("W", "F")):
        for c in range(a, b + 1):
            w[c] = 2
    for a, b in ranges(os.path.join(DATA, "emoji_emoji-data.txt"), lambda p: p == "Emoji_Presentation"):
        for c in range(a, b + 1):
            w[c] = 2
    for c in range(0x1F1E6, 0x1F200):  # regional indicators: 1 each, so a flag is 2
        w[c] = 1
    zero = ranges(os.path.join(DATA, "extracted_DerivedGeneralCategory.txt"), lambda p: p in ("Mn", "Me", "Cf"))
    zero += [(0, 0x1F), (0x7F, 0x9F), (0x1160, 0x11FF), (0xFE00, 0xFE0F), (0xE0100, 0xE01EF),
             (0x1F3FB, 0x1F3FF), (0xE0020, 0xE007F)]
    for a, b in zero:
        for c in range(a, b + 1):
            w[c] = 0
    return w


PROGRAM = """import std.fs;
import std.json;
import std.text;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        print(str(text.display_width(try json.as_text(try json.parse_json(line)))));
        return ok(true);
    });
    return ok();
}
"""


def widths(texts):
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, "p.vo"), "w") as f:
            f.write(PROGRAM)
        with open(os.path.join(d, "in.txt"), "w") as f:
            for t in texts:
                f.write(json.dumps(t) + "\n")
        r = subprocess.run([VO, "run", "--timeout", str(600 * SLOW), "p.vo"], cwd=d, capture_output=True,
                           text=True, timeout=1200 * SLOW)
        if r.returncode != 0:
            sys.exit(f"text_width: the program failed: {r.stderr[:500]}")
        return [int(x) for x in r.stdout.split()]


def main():
    last = os.path.join(DATA, "extracted_DerivedGeneralCategory.txt")  # the last one fetched: then all are there
    if not os.path.exists(last):  # fetched (and checked against its pinned hashes) by the tool
        subprocess.run([sys.executable, os.path.join(ROOT, "tools", "unicode_width.py"), "--check"], timeout=600)
    if not os.path.exists(last):
        print("text_width: skipped: no Unicode data in build/unicode-16.0.0 (offline? run tools/unicode_width.py)")
        return 0
    want = width_table()
    cps = [c for c in range(0x110000) if not 0xD800 <= c <= 0xDFFF]
    got = widths([chr(c) for c in cps])
    bad = [(c, want[c], g) for c, g in zip(cps, got) if want[c] != g]
    failures = 0
    if len(got) != len(cps):
        print(f"FAIL text_width: {len(got)} answers for {len(cps)} code points")
        failures += 1
    for c, w, g in bad[:20]:
        print(f"FAIL U+{c:04X}: data says {w}, display_width says {g}")
    failures += len(bad)
    seq = widths([t for t, _ in SEQUENCES])
    for (t, w), g in zip(SEQUENCES, seq):
        if w != g:
            print(f"FAIL {t!r}: expected {w}, got {g}")
            failures += 1
    print(f"text_width: {len(cps)} code points, {len(SEQUENCES)} sequences, {failures} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
