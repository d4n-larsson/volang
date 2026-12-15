#!/usr/bin/env python3
"""Spec 131: a scoped file access resolves its path once, and each scope root once (then one statx).

  path_cost.py

- cost: under strace -c (skipped without strace), 1,000 fs.read_at calls make at most one readlinkat per
  component of the path per call: none for a home: scope's root (HOME 6 components deep), and for
  "data/x", two.
- relink: the scope's directory replaced by a link mid-run (to another directory with the same file
  name) is followed, as when every root was resolved each time: the second read sees the new file.
"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
failures = []
cases = 0

READS = """import std.fs;

fn main() uses console, file.read("{SCOPE}") {
    let path = {PATH};
    var n = 0;
    for _ in 0..1000 {
        set n = n + count(fs.read_at(path, 0, 5));
    }
    print(str(n));
}

fn count(r: result[bytes]) -> int {
    match r {
        case ok(b) {
            return len(b);
        }
        case err(_) {
            return 0;
        }
    }
}
"""

RELINK = """import std.bytes;
import std.fs;

fn main() uses console, input, file.read("home:svorm/") {
    let path = value_or(fs.home_path("svorm/"), "") + "x";
    print(show(fs.read_bytes(path)));
    match read_line() {
        case ok(_) {
        }
        case err(_) {
        }
    }
    print(show(fs.read_bytes(path)));
}

fn show(r: result[bytes]) -> str {
    match r {
        case ok(b) {
            return trim(bytes.to_text_lossy(b));
        }
        case err(e) {
            return "err " + e;
        }
    }
}
"""


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(name)
        print(f"FAIL {name}: {detail}")


def readlinks(d, src, env):
    with open(os.path.join(d, "p.vo"), "w") as f:
        f.write(src)
    r = subprocess.run(["strace", "-f", "-c", "-e", "trace=readlinkat", VO, "run", "p.vo"], cwd=d,
                       capture_output=True, text=True, env=env, timeout=120)
    calls = 0
    for line in r.stderr.splitlines():
        parts = line.split()
        if parts and parts[-1] == "readlinkat":
            calls = int(parts[3])
    return r.stdout.strip(), calls


def cost(d):
    if not shutil.which("strace"):
        print("path_cost: cost skipped (no strace)")
        return
    home = os.path.join(d, "h", "a", "b", "c", "d", "e")
    os.makedirs(os.path.join(home, "svorm"))
    os.makedirs(os.path.join(d, "data"))
    for f in (os.path.join(home, "svorm", "x"), os.path.join(d, "data", "x")):
        open(f, "w").write("hello\n")
    env = dict(os.environ, HOME=home)
    components = len([c for c in os.path.join(home, "svorm", "x").split("/") if c])
    out, calls = readlinks(d, READS.replace("{SCOPE}", "home:svorm/").replace(
        "{PATH}", 'value_or(fs.home_path("svorm/"), "") + "x"'), env)
    case("cost/home", out == "5000" and calls <= 1000 * components + 100,
         f"printed {out!r}, {calls} readlinkat for 1,000 reads of a {components}-component path")
    out, calls = readlinks(d, READS.replace("{SCOPE}", "data/").replace("{PATH}", '"data/x"'), env)
    case("cost/relative", out == "5000" and calls <= 2000 + 100, f"printed {out!r}, {calls} readlinkat")


def relink(d):
    home = os.path.join(d, "home")
    os.makedirs(os.path.join(home, "svorm"))
    os.makedirs(os.path.join(d, "other"))
    open(os.path.join(home, "svorm", "x"), "w").write("first\n")
    open(os.path.join(d, "other", "x"), "w").write("second\n")
    with open(os.path.join(d, "r.vo"), "w") as f:
        f.write(RELINK)
    p = subprocess.Popen([VO, "run", "r.vo"], cwd=d, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE, text=True, env=dict(os.environ, HOME=home))
    first = p.stdout.readline().strip()
    os.rename(os.path.join(home, "svorm"), os.path.join(d, "moved"))
    os.symlink(os.path.join(d, "other"), os.path.join(home, "svorm"))
    out, err = p.communicate("go\n", timeout=60)
    case("relink/the new directory is read", (first, out.strip(), p.returncode) == ("first", "second", 0),
         f"{first!r} then {out!r} (exit {p.returncode}) {err[:300]}")


def main():
    for group in (cost, relink):
        with tempfile.TemporaryDirectory() as d:
            group(d)
    print(f"path_cost: {cases} cases, {len(failures)} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
