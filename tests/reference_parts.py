#!/usr/bin/env python3
"""vo reference --list and NAME..., vo --help (spec 160), compared with docs/reference.md itself."""
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
DOC = open(os.path.join(ROOT, "docs", "reference.md"), encoding="utf-8").read()
bad = 0


def check(ok, what):
    global bad
    if not ok:
        bad += 1
        print("FAIL", what)


def vo(*args):
    p = subprocess.run([VO, *args], capture_output=True, text=True)
    return p.returncode, p.stdout


# The sections as this script reads them: (level, name, start, end), headings in code blocks left out.
heads, code, at = [], False, 0
for line in DOC.splitlines(True):
    if line.startswith("```"):
        code = not code
    m = re.match(r"(##|###) (.*)\n", line)
    if m and not code:
        heads.append([len(m[1]), m[2], at, len(DOC)])
    at += len(line)
for i, h in enumerate(heads):
    h[3] = next((g[2] for g in heads[i + 1:] if g[0] <= h[0]), len(DOC))
text = {name: DOC[a:b] for _, name, a, b in heads}
check(len(heads) > 20 and len(text) == len(heads), "every heading has a name of its own")

check(vo("reference") == (0, DOC), "vo reference prints the document")
for name in text:
    check(vo("reference", name) == (0, text[name]), f"section {name}")
    check(vo("reference", name.upper()) == (0, text[name]), f"section {name}, in capitals")
check(vo("reference", "types") == (0, text["Types"]), "a whole heading means that one only")
check(vo("reference", "builtins", "ERRORS", "lexical") ==
      (0, text["Lexical rules"] + text["Results and errors"] + text["Builtins"]), "the document's order")
check(vo("reference", "tests", "property", "tests") == (0, text["Tests"]), "a subsection of a printed section: once")
both = "".join(t for n, t in text.items() if "tests" in n.lower() and n in ("Tests and imports", "Property tests"))
check(vo("reference", "property tests", "tests and") == (0, both), "two subsections")
for args in (["nope"], ["types", "nope"], [""], ["--list", "types"]):
    code, out = vo("reference", *args)
    check(code == 64 and "T0001" in out and "\n## " not in out, f"{args}: {code}")

code, out = vo("reference", "--list")
intro = DOC[:heads[0][2]]
check(code == 0 and out.startswith(intro), "the list starts with the introduction")
listed = [n for line in out[len(intro):].splitlines()[1:] for n in re.split(r": |, ", line.strip())]
names = [f"{h[1]} ({len(DOC[h[2]:h[3]].split())})" if h[0] == 2 else h[1] for h in heads]
check(listed == names, f"the list names every section: {listed}")
check(len(out.split()) < 600, f"the list has {len(out.split())} words")
r = json.loads(vo("reference", "--json", "--list")[1])
check(r["kind"] == "reference" and r["text"] == intro, "the list's record")
check([(s["name"], s["words"], 3 if "in" in s else 2) for s in r["sections"]] ==
      [(h[1], len(DOC[h[2]:h[3]].split()), h[0]) for h in heads], "names, words and levels in the record")
r = json.loads(vo("reference", "--json", "effects")[1])
check(r["text"] == text["Effects"] and "sections" not in r, "a section's record")
check(json.loads(vo("reference", "--json")[1])["text"] == DOC, "the document's record")

# Help is the reference's command block.
block = re.search(r"^```sh\n(vo check .*?)^```", DOC, re.M | re.S)[1]
for args in (["--help"], ["-h"], ["help"]):
    code, out = vo(*args)
    check(code == 0 and out.startswith(block), f"vo {args[0]}")
for line in block.splitlines(True):
    cmd = line.split()[1]
    check(vo(cmd, "--help") == (0, line), f"vo {cmd} --help")
    check(vo(cmd, "-h") == (0, line), f"vo {cmd} -h")
check(vo("run", "--timeout", "5", "--help") == (0, next(l for l in block.splitlines(True) if l.startswith("vo run "))),
      "--help after another option")
check(json.loads(vo("check", "--help", "--json")[1])["kind"] == "help", "help's record")
check(vo("--version") == vo("version"), "vo --version")
check(vo("nope", "--help")[0] == 64, "an unknown command stays one")

print(f"reference_parts: {len(heads)} sections, {bad} problems")
sys.exit(1 if bad else 0)
