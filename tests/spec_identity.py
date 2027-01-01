#!/usr/bin/env python3
"""Spec 064 (FR-004, SC-006): without a `vo.spec`, a program prints what it printed before the spec.

Every program under tests/cases/spec, tests/cases/annotations, tests/cases/hole, tests/cases/query and
examples/ is copied without its `vo.spec` and run through `check`, `test` and `query specs` (text and
--json) with bin/vo and with a build from before spec 064; stdout, stderr and the exit status must be
equal. Programs that use what the spec newly accepts (`@spec` above a `fn`, `todo(id, what)`) are left
out: the old build refuses them, as are programs using a std item the old build lacks.

The old build is $VO_BEFORE, or build-base/vo-before-064 (a copy of build/vo made at commit 841fbfd:
`git worktree add /tmp/before 841fbfd && make -C /tmp/before && cp /tmp/before/build/vo
build-base/vo-before-064`). Without it the check is skipped, and says so.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NEW = os.path.join(ROOT, "build", "vo")
OLD = os.environ.get("VO_BEFORE", os.path.join(ROOT, "build-base", "vo-before-064"))
# (spec 066: and a doc comment's example line, which `vo test` now runs as a test)
NEW_SYNTAX = re.compile(r'@spec\([^)]*\)\n(?:@[^\n]*\n)*(?:export )?fn |todo\(\s*"[^"]*"\s*,|^ *#     \S', re.M)
COMMANDS = (["check"], ["check", "--json"], ["test"], ["test", "--json"], ["query", "specs"], ["query", "--json", "specs"])


def programs():
    for top in ("tests/cases/spec", "tests/cases/annotations", "tests/cases/hole", "tests/cases/query", "examples"):
        for d, dirs, names in os.walk(os.path.join(ROOT, top)):
            dirs[:] = [x for x in dirs if x not in ("expected", "recordings", ".git")]
            vos = sorted(n for n in names if n.endswith(".vo") and not n.endswith(".expected.vo"))
            if "vo.spec" in names or top != "tests/cases/spec":
                for n in vos:
                    yield d, n


def run(binary, cwd, args):
    p = subprocess.run([binary] + args, cwd=cwd, capture_output=True, stdin=subprocess.DEVNULL, timeout=60)
    # (and the summary's count of files read: it counts the standard library's modules, and std.sqlite
    # imports two more since it gives rows as records)
    # (spec 084: E0329 lists @json among the annotations, and points to option.Option for an optional field)
    def mask(b):
        b = re.sub(rb"\"files\":\d+", b"FILES", re.sub(rb"\"ms\":\d+|\b\d+ms\b", b"MS", b))
        b = re.sub(rb"make it (a list of at most one item|an `option.Option\[T\]`) to make", b"OPTIONAL", b)
        b = re.sub(rb"@default(,| or) @header( or @json)?", b"ANNOTATIONS", b)
        # (spec 165: W0602 names expect_ok)
        b = b.replace(b"`expect`, `expect_eq` or `expect_ok`", b"`expect` or `expect_eq`")
        # (spec 093: R0009 names the default limit and the way out when --timeout was not given)
        return re.sub(rb"(Time limit of \d+ s exceeded)(: each test gets [^\n\"]*|: `vo run` stops [^\n\"]*)?\.", rb"\1.", b)
    return p.returncode, mask(p.stdout), mask(p.stderr)


def main():
    if not os.path.exists(OLD):
        print(f"spec_identity: skipped, no build from before spec 064 at {os.path.relpath(OLD, ROOT)}")
        return 0
    checked = skipped = 0
    problems = []
    for d, name in programs():
        text = open(os.path.join(d, name), encoding="utf-8", errors="replace").read()
        for mod in re.findall(r"^import ([a-z_.]+);", text, re.M):  # and the sibling files it imports
            sibling = os.path.join(d, mod.replace(".", "/") + ".vo")
            if os.path.exists(sibling):
                text += open(sibling, encoding="utf-8", errors="replace").read()
        grouped = re.search(r"^ *case (?:[^{(\n]|\([^)\n]*\))*,", text, re.M)  # (spec 090: grouped arms)
        if NEW_SYNTAX.search(text) or "@json(" in text or grouped:  # (spec 084: @json)
            skipped += 1
            continue
        with tempfile.TemporaryDirectory() as tmp:
            work = os.path.join(tmp, "p")
            shutil.copytree(d, work, ignore=shutil.ignore_patterns("vo.spec", "expected", "recordings"))
            old_check = b"".join(run(OLD, work, ["check", name])[1:])
            # (a std item, field or module added after spec 064; spec 164: @range, @size and @pattern on an Option)
            if any(x in old_check for x in (b"has no item", b"has no field", b"Cannot find `std/", b"this field is `option.Option[")):
                skipped += 1
                continue
            for args in COMMANDS:
                a, b = run(OLD, work, args + [name]), run(NEW, work, args + [name])
                if a != b:
                    a, b = run(OLD, work, args + [name]), run(NEW, work, args + [name])  # (a loaded machine: once more)
                if a != b:
                    problems.append(f"{os.path.relpath(os.path.join(d, name), ROOT)}: `vo {' '.join(args)}` differs")
                    break
        checked += 1
    for p in problems[:20]:
        print("FAIL " + p)
    print(f"spec_identity: {checked} programs, {skipped} use what spec 064 adds, {len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
