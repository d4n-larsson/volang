#!/usr/bin/env python3
"""Spec 086: file scopes anchored at the home and configuration directories.

  anchored_scopes.py [--quick] [--group NAME]

use     write and read under "config:veamo/" from two start directories; XDG_CONFIG_HOME absolute is
        used, relative is ignored (US1)
escape  under "config:veamo/": a sibling, `..` and an absolute path elsewhere are each R0010, a link
        leading out is an err (spec 112), and nothing is written outside (SC-002; a link swapped after
        the check is refused by
        the same component-by-component walk start-directory scopes use, tests/scope_paths.py)
unset   HOME unset, empty or relative: config_path errs, and a hand-written path under the would-be
        directory is R0010 (FR-008)
home    "home:notes/" with home_path; home and config scopes do not cover each other (US2)
replay  recorded with one HOME, replayed with another and with none: the same output, one `anchor`
        event per anchor (SC-004)
tests   `vo test` leaves the fake HOME and /tmp/vo-test-* as they were, also after a failing and a
        timed-out test (SC-003)
HOME is always a scratch directory: the real home is never used. VO_BIN picks the binary (bin/vo).
"""
import glob
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
SLOW = 20 if any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64", "instrumented")) else 1

failures = []
cases = 0


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(name)
        print(f"FAIL {name}: {detail}"[:600])


def env(home, **extra):
    e = {k: v for k, v in os.environ.items() if k not in ("HOME", "XDG_CONFIG_HOME")}
    if home is not None:
        e["HOME"] = home
    e.update(extra)
    return e


def vo(args, cwd, home, timeout=60, **extra):
    r = subprocess.run([VO] + args, cwd=cwd, env=env(home, **extra), capture_output=True, text=True,
                       timeout=timeout * SLOW)
    return r.returncode, r.stdout, r.stderr


def listing(d):
    out = []
    for root, dirs, files in os.walk(d):
        for n in sorted(dirs + files):
            out.append(os.path.relpath(os.path.join(root, n), d))
    return sorted(out)


STORE = """import std.fs;

effects Storage = file.read("config:veamo/"), file.write("config:veamo/");

fn save(text: str) -> result[void] uses Storage {
    let dir = try fs.config_path("veamo");
    match fs.make_dir(dir) {
        case ok() {
        }
        case err(_) {
        }
    }
    return write_file(try fs.config_path("veamo/session.json"), text);
}

fn main() -> result[void] uses console, Storage {
    try save("{}");
    print(try read_file(try fs.config_path("veamo/session.json")));
    return ok();
}
"""


def write(d, name, text):
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, name), "w") as f:
        f.write(text)


def group_use(w):
    home = os.path.join(w, "home")
    os.makedirs(os.path.join(home, ".config"))
    prog = os.path.join(w, "prog")
    write(prog, "s.vo", STORE)
    os.makedirs(os.path.join(prog, "sub"))
    code, out, err = vo(["run", "s.vo"], prog, home)
    case("use/from the program's directory", code == 0 and out == "{}\n", f"{code} {out} {err}")
    case("use/the file is under HOME/.config", os.path.exists(os.path.join(home, ".config/veamo/session.json")))
    code, out, err = vo(["run", os.path.join(prog, "s.vo")], os.path.join(prog, "sub"), home)
    case("use/from another directory", code == 0 and out == "{}\n", f"{code} {out} {err}")
    case("use/nothing in the start directories", listing(prog) == ["s.vo", "sub"], listing(prog))
    other = os.path.join(w, "xdg")
    os.makedirs(other)
    code, out, err = vo(["run", "s.vo"], prog, home, XDG_CONFIG_HOME=other)
    case("use/XDG_CONFIG_HOME absolute is the configuration directory",
         code == 0 and os.path.exists(os.path.join(other, "veamo/session.json")), f"{code} {err}")
    shutil.rmtree(os.path.join(home, ".config/veamo"), ignore_errors=True)
    code, out, err = vo(["run", "s.vo"], prog, home, XDG_CONFIG_HOME="rel")
    case("use/XDG_CONFIG_HOME relative is ignored",
         code == 0 and os.path.exists(os.path.join(home, ".config/veamo/session.json")), f"{code} {err}")


ESCAPE = """import std.fs;

fn put(p: str) -> result[void] uses file.write("config:veamo/") {
    return write_file(p, "x");
}

fn main() -> result[void] uses console, file.write("config:veamo/") {
    let base = try fs.config_path("veamo");
    let a = args();
    if a[0] == "sibling" {
        try put(try fs.config_path("other/x"));
    } else if a[0] == "up" {
        try put(base + "/../x");
    } else if a[0] == "absolute" {
        try put(a[1]);
    } else if a[0] == "link" {
        try put(base + "/l/x");
    } else {
        try put(base + "/x");
    }
    print("written");
    return ok();
}
"""


def group_escape(w):
    home = os.path.join(w, "home")
    veamo = os.path.join(home, ".config/veamo")
    os.makedirs(veamo)
    outside = os.path.join(w, "outside")
    os.makedirs(outside)
    os.symlink(outside, os.path.join(veamo, "l"))
    prog = os.path.join(w, "prog")
    write(prog, "e.vo", ESCAPE)
    code, out, err = vo(["run", "e.vo", "--", "inside"], prog, home)
    case("escape/inside is written", code == 0 and os.path.exists(os.path.join(veamo, "x")), f"{code} {err}")
    before = listing(w)
    for what, extra in (("sibling", []), ("up", []), ("absolute", [os.path.join(outside, "y")]), ("link", [])):
        code, out, err = vo(["run", "e.vo", "--", what] + extra, prog, home)
        if what == "link":  # spec 112: inside as written, so an err the program can handle
            case("escape/link is an err", code == 1 and "link outside the scope" in err and "written" not in out, f"{code} {out} {err[:300]}")
            continue
        case(f"escape/{what} is R0010", code == 70 and "R0010" in err and "written" not in out, f"{code} {out} {err[:300]}")
    case("escape/nothing written outside", listing(w) == before, set(listing(w)) ^ set(before))


UNSET = """import std.fs;

fn main() -> result[void] uses console, file.write("config:veamo/") {
    print(str(fs.config_path("a") == err(args()[0])));
    match write_file(args()[1], "x") {
        case ok() {
            print("written");
        }
        case err(e) {
            print(e);
        }
    }
    return ok();
}
"""


def group_unset(w):
    prog = os.path.join(w, "prog")
    write(prog, "u.vo", UNSET)
    target = os.path.join(w, "rel/.config/veamo/x")
    for what, home, want in (("unset", None, "unavailable: HOME is not set"), ("empty", "", "unavailable: HOME is not set"),
                             ("relative", "rel", "unavailable: HOME is not an absolute path")):
        code, out, err = vo(["run", "u.vo", "--", want, target], prog, home)
        case(f"unset/{what}: config_path errs", out.startswith("true\n"), f"{code} {out} {err[:300]}")
        case(f"unset/{what}: nothing is granted (R0010)", code == 70 and "R0010" in err, f"{code} {out} {err[:300]}")


HOME_PROG = """import std.fs;

fn main() -> result[void] uses console, file.write("home:notes/") {
    let a = args();
    if a[0] == "notes" {
        try write_file(try fs.home_path("notes/a.txt"), "x");
    } else if a[0] == "other" {
        try write_file(try fs.home_path("other/x"), "x");
    } else {
        try write_file(try fs.config_path("x"), "x");
    }
    print("written");
    return ok();
}
"""


def group_home(w):
    home = os.path.join(w, "home")
    os.makedirs(os.path.join(home, "notes"))
    os.makedirs(os.path.join(home, ".config"))
    prog = os.path.join(w, "prog")
    write(prog, "h.vo", HOME_PROG)
    os.makedirs(os.path.join(prog, "sub"))
    code, out, err = vo(["run", "h.vo", "--", "notes"], prog, home)
    case("home/notes written", code == 0 and os.path.exists(os.path.join(home, "notes/a.txt")), f"{code} {err}")
    code, out, err = vo(["run", os.path.join(prog, "h.vo"), "--", "notes"], os.path.join(prog, "sub"), home)
    case("home/from another directory", code == 0, f"{code} {err}")
    for what in ("other", "config"):
        code, out, err = vo(["run", "h.vo", "--", what], prog, home)
        case(f"home/{what} is R0010", code == 70 and "R0010" in err, f"{code} {out} {err[:300]}")


def group_replay(w):
    a, b = os.path.join(w, "a"), os.path.join(w, "b")
    os.makedirs(os.path.join(a, ".config"))
    os.makedirs(os.path.join(b, ".config"))
    prog = os.path.join(w, "prog")
    write(prog, "s.vo", STORE)
    rec = os.path.join(w, "s.jsonl")
    code, out, err = vo(["run", "--record", rec, "s.vo"], prog, a)
    case("replay/recorded", code == 0 and out == "{}\n", f"{code} {out} {err}")
    text = open(rec).read() if os.path.exists(rec) else ""
    case("replay/one anchor event", text.count('"anchor"') == 1, text[:400])
    for what, home in (("another HOME", b), ("no HOME", None)):
        code, out2, err = vo(["replay", rec], prog, home)
        case(f"replay/{what}: same output", code == 0 and out2 == out, f"{code} {out2} {err[:300]}")
    case("replay/nothing written under the other HOME", listing(b) == [".config"], listing(b))


TESTS = """import std.fs;

effects Storage = file.read("config:veamo/"), file.write("config:veamo/");

fn save() -> result[void] uses Storage {
    match fs.make_dir(try fs.config_path("veamo")) {
        case ok() {
        }
        case err(_) {
        }
    }
    return write_file(try fs.config_path("veamo/s.json"), "{}");
}

test "writes" uses Storage {
    expect(save() == ok());
}

test "fails after writing" uses Storage {
    expect(save() == ok());
    expect(false);
}

test "times out after writing" uses Storage {
    expect(save() == ok());
    while true {
    }
}
"""


def group_tests(w):
    home = os.path.join(w, "home")
    os.makedirs(os.path.join(home, ".config"))
    prog = os.path.join(w, "prog")
    write(prog, "t.vo", TESTS)
    before_home = listing(home)
    before_tmp = sorted(glob.glob("/tmp/vo-test-*"))
    code, out, err = vo(["test", "--timeout", "1", "t.vo"], prog, home, timeout=120)
    case("tests/ran (one pass, one failure, one timeout)", code != 0 and "writes" in out + err, f"{code} {out[-300:]} {err[-300:]}")
    case("tests/the fake HOME is unchanged", listing(home) == before_home, listing(home))
    case("tests/no test home left in /tmp", sorted(glob.glob("/tmp/vo-test-*")) == before_tmp,
         set(glob.glob("/tmp/vo-test-*")) - set(before_tmp))


GROUPS = {"use": group_use, "escape": group_escape, "unset": group_unset, "home": group_home,
          "replay": group_replay, "tests": group_tests}


def main():
    args = sys.argv[1:]
    groups = args[args.index("--group") + 1].split(",") if "--group" in args else list(GROUPS)
    for g in groups:
        with tempfile.TemporaryDirectory() as w:
            GROUPS[g](os.path.realpath(w))
    print(f"anchored_scopes: {len(groups)} groups, {cases} cases, {len(failures)} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
