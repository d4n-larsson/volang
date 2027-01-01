#!/usr/bin/env python3
"""Spec 167: makes src/window_font.c, the font of std.window's draw_text, from third_party/misc-fixed/6x10.bdf.

  window_font.py          write the file
  window_font.py --check  fail when the file is not what this script makes
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BDF = os.path.join(ROOT, "third_party", "misc-fixed", "6x10.bdf")
OUT = os.path.join(ROOT, "src", "window_font.c")
CHARS = list(range(32, 127)) + list(range(160, 256))


def main():
    glyphs = {}
    for g in re.findall(r"^STARTCHAR .*?^ENDCHAR", open(BDF).read(), re.M | re.S):
        code = int(re.search(r"^ENCODING (-?\d+)", g, re.M).group(1))
        if code not in CHARS:
            continue
        assert "\nBBX 6 10 0 -2\n" in g, code
        glyphs[code] = [int(r, 16) for r in g.split("BITMAP\n")[1].split()[:-1]]
        assert len(glyphs[code]) == 10 and all(r & 3 == 0 for r in glyphs[code]), code
    lines = ["/* Made by tools/window_font.py from third_party/misc-fixed/6x10.bdf (public domain): do not edit.",
             " * Spec 167: 10 rows a character, the left pixel in the highest bit; 32 to 126, then 160 to 255. */",
             "extern const unsigned char window_font[191][10];", "const unsigned char window_font[191][10] = {"]
    for c in CHARS:
        lines.append("    {" + ", ".join(f"0x{r:02x}" for r in glyphs[c]) + "}, /* " + f"{c} */")
    text = "\n".join(lines + ["};", ""])
    if "--check" in sys.argv[1:]:
        same = open(OUT).read() == text
        print("window_font: " + ("as made" if same else "src/window_font.c differs: run tools/window_font.py"))
        return 0 if same else 1
    open(OUT, "w").write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
