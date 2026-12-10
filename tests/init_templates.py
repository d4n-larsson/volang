#!/usr/bin/env python3
"""Spec 096 (FR-003, FR-004, FR-007, SC-001..003): every template of `vo init` makes a project that works.

For each template in templates/list, in a fresh temporary directory:
  - `vo init NAME` exits 0 and writes exactly the template's files, byte for byte;
  - `vo check`, `vo test` and `vo fmt --check` pass on src/main.vo, and `vo effects --update` changes nothing;
  - web: its .vo files are at most 150 lines, and (without --quick) a run on a free port answers
    GET /health with 200 and stops on SIGTERM with status 0 (8080 may be taken on this machine).
Then the refusals leave the directory as it was: files that exist (T0016) and an unwritable src/ (T0009,
after data/.gitignore was written: the rollback removes it and data/).

  init_templates.py [--quick]
"""
import http.client
import os
import signal
import socket
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")  # runs $VO_BIN natively or under qemu
TEMPLATES = os.path.join(ROOT, "templates")
SLOW = 20 if any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64")) else 1
problems = []


def vo(cwd, *args):
    return subprocess.run([VO, *args], cwd=cwd, capture_output=True, text=True, timeout=120 * SLOW)


def tree(top):
    """Every file (path -> bytes) and directory (path -> None) under top, relative to it."""
    out = {}
    for d, dirs, files in os.walk(top):
        for name in dirs + files:
            p = os.path.join(d, name)
            out[os.path.relpath(p, top)] = None if os.path.isdir(p) and not os.path.islink(p) else (
                os.readlink(p) if os.path.islink(p) else open(p, "rb").read())
    return out


def expect(ok, what):
    if not ok:
        problems.append(what)
    return ok


def run_web(d):
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    for f in ("src/main.vo", "src/vo.effects"):
        p = os.path.join(d, f)
        text = open(p).read()
        open(p, "w").write(text.replace("8080", str(port)))
    proc = subprocess.Popen([VO, "run", "src/main.vo"], cwd=d, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        status = None
        deadline = time.time() + 20 * SLOW
        while time.time() < deadline and proc.poll() is None:
            try:
                c = http.client.HTTPConnection("127.0.0.1", port, timeout=5 * SLOW)
                c.request("GET", "/health")
                status = c.getresponse().status
                c.close()
                break
            except OSError:
                time.sleep(0.1)
        expect(status == 200, f"web: GET /health answered {status}")
    finally:
        proc.send_signal(signal.SIGTERM)
        try:
            out, err = proc.communicate(timeout=20 * SLOW)
        except subprocess.TimeoutExpired:
            proc.kill()
            out, err = proc.communicate()
    expect(proc.returncode == 0, f"web: stopped with {proc.returncode}: {err.decode()[-500:]}")


def main():
    quick = "--quick" in sys.argv[1:]
    names = [l.split()[0] for l in open(os.path.join(TEMPLATES, "list")) if l.strip()]
    dirs = sorted(n for n in os.listdir(TEMPLATES) if n != "list")
    expect(sorted(names) == dirs, f"templates/list names {names}, templates/ holds {dirs}")
    for name in names:
        want = tree(os.path.join(TEMPLATES, name))
        with tempfile.TemporaryDirectory() as d:
            p = vo(d, "init", name)
            if not expect(p.returncode == 0, f"{name}: vo init exited {p.returncode}: {p.stderr}"):
                continue
            expect(tree(d) == want, f"{name}: the files written differ from templates/{name}")
            for args in (("check", "src/main.vo"), ("test", "src/main.vo"), ("fmt", "--check", "src"),
                         ("effects", "--update", "src/main.vo")):
                p = vo(d, *args)
                expect(p.returncode == 0, f"{name}: vo {' '.join(args)} exited {p.returncode}: {p.stdout}{p.stderr}")
            expect(tree(d) == want, f"{name}: vo effects --update changed the project")
            if name == "web":
                lines = sum(open(os.path.join(d, "src", f)).read().count("\n")
                            for f in os.listdir(os.path.join(d, "src")) if f.endswith(".vo"))
                expect(lines <= 150, f"web: {lines} lines of vo, more than 150 (SC-003)")
                if not quick:
                    run_web(d)
    # the refusals leave the directory as it was (US4)
    with tempfile.TemporaryDirectory() as d:
        os.makedirs(os.path.join(d, "src"))
        open(os.path.join(d, "src", "vo.effects"), "w").write("mine\n")
        before = tree(d)
        p = vo(d, "init", "web")
        expect(p.returncode == 65 and tree(d) == before, f"exists: exit {p.returncode}, or the directory changed")
    if os.geteuid() != 0:  # (root writes anyway)
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, "src"))
            os.chmod(os.path.join(d, "src"), 0o555)
            before = tree(d)
            p = vo(d, "init", "web")
            os.chmod(os.path.join(d, "src"), 0o755)
            expect(p.returncode == 74 and tree(d) == before,
                   f"unwritable: exit {p.returncode}, or the directory changed: {sorted(tree(d))}")
    for p in problems:
        print("FAIL", p)
    print(f"init_templates: {len(names)} templates, {len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
