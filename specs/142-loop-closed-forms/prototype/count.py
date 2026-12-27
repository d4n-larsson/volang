#!/usr/bin/env python3
"""Spec 142 D1: which `for` loops over a range could be a formula. usage: count.py DIR|FILE...

Prints every loop whose body only assigns variables (no branch, call, index, field or block), for a
person to judge against D2, and how many of the others each reason ruled out (the first that applies).
Files with the same content count once. Deliberately generous: it can list too many, not too few."""
import collections, hashlib, os, re, sys

SKIP = {".git", "node_modules", "build", "build-asm", "build-base", "build-stress", "results", ".vo"}
HEAD = re.compile(r"\bfor\s+(\w+)\s+in\s+([^{};\n]*?\.\.[^{};\n]*?)\s*\{")


def clean(s):
    """Strings and comments blanked, so braces and words in them don't count."""
    return re.sub(r'"(?:\\.|[^"\\\n])*"|#[^\n]*', lambda m: '""' if m[0][0] == '"' else "", s)


def body(s, i):
    d, j = 1, i
    while j < len(s) and d:
        d += {"{": 1, "}": -1}.get(s[j], 0)
        j += 1
    return s[i:j - 1].strip()


def reason(b):
    if re.search(r"\b(for|while)\b", b): return "a loop inside (its inner loop counts by itself)"
    if re.search(r"\b(if|match|break|continue|return|try)\b", b): return "a branch"
    if re.search(r"\w\s*\(", b): return "a call"
    if re.search(r"\w\s*\[", b): return "an indexed value"
    if re.search(r"\w\.\w", b): return "a record's field or a float"
    if re.search(r'""|\{|\[', b): return "text, a record or a list"
    if not re.fullmatch(r"(\s*(set|let|var)\s+\w+[^;=]*=[^;]*;)+\s*", b): return "something else than assignments"


def files(p):
    if os.path.isfile(p):
        yield p
    for d, ds, fs in os.walk(p):
        ds[:] = sorted(x for x in ds if x not in SKIP)
        yield from (os.path.join(d, f) for f in sorted(fs) if f.endswith(".vo"))


for p in sys.argv[1:]:
    seen, why, hits, n = set(), collections.Counter(), [], 0
    for f in files(p):
        raw = open(f, encoding="utf-8", errors="replace").read()
        h = hashlib.sha1(raw.encode()).digest()
        if h in seen: continue
        seen.add(h)
        s = clean(raw)
        for m in HEAD.finditer(s):
            n += 1
            b = body(s, m.end())
            r = reason(b)
            if r: why[r] += 1
            else: hits.append(f"  {f}:{s.count(chr(10), 0, m.start()) + 1}: for {m[1]} in {m[2]} {{ {' '.join(b.split())} }}")
    print(f"{p}: {len(seen)} files, {n} loops over ranges, {len(hits)} to judge; ruled out: " + ", ".join(f"{c} {r}" for r, c in why.most_common()))
    print("\n".join(hits)) if hits else None
