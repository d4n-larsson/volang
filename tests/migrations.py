#!/usr/bin/env python3
"""Spec 074: schema migrations on database files, in processes and built executables.

  migrations.py                every group but speed
  migrations.py --quick        what `make test` runs (fewer repetitions)
  migrations.py --group NAME   one group: sqlite, concurrent, build, status, takeover, replay, speed

Each group writes a program and its migrations/store/ set to a scratch directory and runs it with
an operation as its argument (migrate, status, to N, take N, ro-migrate); the program prints
`ok [NAMES]` or `err TEXT`. The bookkeeping table is read with Python's sqlite3.
"""
import hashlib
import os
import shutil
import signal
import sqlite3
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN") or os.path.join(ROOT, "bin", "vo")
QUICK = "--quick" in sys.argv
STRESS = bool(os.environ.get("VO_GC_STRESS"))
cases = 0
failures = []

PROGRAM = r"""import std.sqlite;
import std.migrations;

fn show(r: result[list[str]]) -> int uses console {
    match r {
        case ok(names) {
            print("ok [" + join(names, ", ") + "]");
            return 0;
        }
        case err(e) {
            print("err " + e);
            return 1;
        }
    }
}

fn run(db: sqlite.Database[uses file.read, file.write], op: str, n: int) -> int uses console, file.read, file.write {
    let s = migrations.named("store");
    if op == "status" {
        return show(sqlite.migration_status(db, s));
    }
    if op == "to" {
        return show(sqlite.migrate_to(db, s, n));
    }
    if op == "take" {
        match sqlite.take_over(db, s, n) {
            case ok() {
                print("ok");
                return 0;
            }
            case err(e) {
                print("err " + e);
                return 1;
            }
        }
    }
    return show(sqlite.migrate(db, s));
}

fn main() uses console, file.read("./"), file.write("./") {
    let a = args();
    var n = 0;
    if len(a) > 1 {
        match parse_int(a[1]) {
            case ok(v) {
                set n = v;
            }
            case err(_) {
            }
        }
    }
    if a[0] == "ro-migrate" or a[0] == "ro-status" {
        match sqlite.open_readonly("app.db") {
            case ok(db) {
                if a[0] == "ro-status" {
                    exit(show(sqlite.migration_status(db, migrations.named("store"))));
                }
                exit(show(sqlite.migrate(db, migrations.named("store"))));
            }
            case err(e) {
                print("err " + e);
                exit(1);
            }
        }
    }
    match sqlite.open("app.db") {
        case ok(db) {
            exit(run(db, a[0], n));
        }
        case err(e) {
            print("err " + e);
            exit(1);
        }
    }
}
"""

FILES = {
    "0001_notes.sql": "create table notes (id integer primary key, body text not null);\n",
    "0002_tags.sql": "alter table notes add column tag text;\ncreate index notes_tag on notes (tag);\n",
    "0003_seen.sql": "create table seen (note integer not null references notes (id));\n",
}


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(name)
        print(f"FAIL {name}" + (f": {detail}" if detail else ""))


def write_program(d, files=FILES, main=PROGRAM):
    os.makedirs(os.path.join(d, "migrations", "store"), exist_ok=True)
    open(os.path.join(d, "main.vo"), "w").write(main)
    for name, text in files.items():
        open(os.path.join(d, "migrations", "store", name), "w").write(text)


def run(d, *args, exe=None, timeout=60):
    cmd = [exe] + list(args) if exe else [VO, "run", "--timeout", "0", "main.vo", "--"] + list(args)
    p = subprocess.run(cmd, cwd=d, capture_output=True, text=True, timeout=timeout)
    return p.returncode, p.stdout.strip(), p.stderr.strip()


def rows(d):
    db = sqlite3.connect(os.path.join(d, "app.db"))
    try:
        return db.execute("select set_name, number, name, sha256, how from vo_migrations order by number").fetchall()
    except sqlite3.OperationalError:
        return None
    finally:
        db.close()


def tables(d):
    db = sqlite3.connect(os.path.join(d, "app.db"))
    try:
        return sorted(r[0] for r in db.execute("select name from sqlite_schema where type = 'table'"))
    finally:
        db.close()


def sha(text):
    return hashlib.sha256(text.encode()).hexdigest()


def group_sqlite(d):
    write_program(d)
    r = run(d, "migrate")
    case("sqlite: first run applies 1 to 3", r[:2] == (0, "ok [0001_notes.sql, 0002_tags.sql, 0003_seen.sql]"), r)
    want = [("store", i + 1, n, sha(t), "run") for i, (n, t) in enumerate(FILES.items())]
    case("sqlite: rows with hashes", rows(d) == want, rows(d))
    r = run(d, "migrate")
    case("sqlite: second run applies none", r[:2] == (0, "ok []"), r)
    open(os.path.join(d, "migrations/store/0004_pins.sql"), "w").write("create table pins (note integer);\n")
    r = run(d, "migrate")
    case("sqlite: a fourth file alone", r[:2] == (0, "ok [0004_pins.sql]"), r)
    # an edited applied file
    p2 = os.path.join(d, "migrations/store/0002_tags.sql")
    open(p2, "a").write("-- later\n")
    r = run(d, "migrate")
    case("sqlite: edited is changed", r[:2] == (1, "err changed: 0002_tags.sql was edited after it was applied"), r)
    open(p2, "w").write(FILES["0002_tags.sql"])
    # a newer database
    db = sqlite3.connect(os.path.join(d, "app.db"))
    db.execute("insert into vo_migrations values ('store', 5, '0005_x.sql', 'h', 'run')")
    db.commit()
    r = run(d, "migrate")
    case("sqlite: newer", r[:2] == (1, "err newer: the database has 0005_x.sql, which this program does not"), r)
    db.execute("delete from vo_migrations where number = 5")
    db.commit()
    db.close()
    # read-only: nothing to apply succeeds; something to apply is the database's readonly error
    r = run(d, "ro-migrate")
    case("sqlite: read-only, up to date", r[:2] == (0, "ok []"), r)
    open(os.path.join(d, "migrations/store/0005_more.sql"), "w").write("create table more (x);\n")
    r = run(d, "ro-migrate")
    case("sqlite: read-only, behind", r[0] == 1 and r[1].startswith("err failed: 0005_more.sql line 1: readonly:"), r)
    os.remove(os.path.join(d, "migrations/store/0005_more.sql"))
    # a file over 1 MiB is refused by vo check (E0128), so an executable does not carry data by accident
    big = os.path.join(d, "big")
    write_program(big, files={"0001_data.sql": "insert into t values (1);\n" * 50000})
    p = subprocess.run([VO, "check", "main.vo"], cwd=big, capture_output=True, text=True)
    case("sqlite: a file over 1 MiB is E0128", p.returncode == 65 and "E0128" in p.stdout + p.stderr and "1 MiB" in p.stdout + p.stderr,
         (p.stdout + p.stderr)[-300:])
    # migrate_to
    e = os.path.join(d, "to")
    write_program(e)
    r = run(e, "to", "2")
    case("sqlite: migrate_to 2", r[:2] == (0, "ok [0001_notes.sql, 0002_tags.sql]"), r)
    r = run(e, "to", "9")
    case("sqlite: migrate_to past the last", r[:2] == (1, "err error: no file number 9 in store"), r)
    # an empty set creates the table
    f = os.path.join(d, "empty")
    write_program(f, files={})
    r = run(f, "migrate")
    case("sqlite: an empty set", r[:2] == (0, "ok []") and rows(f) == [], (r, rows(f)))
    # killed inside a long file: no row, the next run applies it
    g = os.path.join(d, "killed")
    write_program(g, files={"0001_big.sql": "create table big (n integer);\ninsert into big with recursive c(n) as "
                            "(select 1 union all select n + 1 from c where n < 50000000) select n from c;\n"})
    p = subprocess.Popen([VO, "run", "--timeout", "0", "main.vo", "--", "migrate"], cwd=g,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    time.sleep(1.5)
    p.send_signal(signal.SIGKILL)
    p.wait()
    case("sqlite: killed mid-file leaves no row", rows(g) in (None, []) and "big" not in tables(g), (rows(g), tables(g)))
    open(os.path.join(g, "migrations/store/0001_big.sql"), "w").write("create table big (n integer);\n")
    r = run(g, "migrate")
    case("sqlite: the next run applies it", r[:2] == (0, "ok [0001_big.sql]"), r)


def group_concurrent(d):
    files = {f"{i:04d}_t{i}.sql": f"create table t{i} (x integer);\ninsert into t{i} values ({i});\n" for i in range(1, 7)}
    reps = 5 if QUICK or STRESS else 50
    bad = 0
    for rep in range(reps):
        e = os.path.join(d, str(rep))
        write_program(e, files=files)
        if rep == 0:
            subprocess.run([VO, "check", "main.vo"], cwd=e, capture_output=True)
        ps = [subprocess.Popen([VO, "run", "--timeout", "0", "main.vo", "--", "migrate"], cwd=e,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) for _ in range(8)]
        outs = [(p.wait(timeout=120), p.stdout.read().strip(), p.stderr.read()) for p in ps]
        applied = []
        for code, out, _ in outs:
            if code != 0 or not out.startswith("ok ["):
                bad += 1
                continue
            applied += [n for n in out[4:-1].split(", ") if n]
        if sorted(applied) != sorted(files) or [r[1] for r in rows(e)] != list(range(1, 7)):
            bad += 1
            print(outs, rows(e))
        shutil.rmtree(e)
    case(f"concurrent: 8 processes x {reps}: each file once, every call ok", bad == 0, f"{bad} bad")


def kinds(path):
    """The record kinds of a built executable's payload (src/build.c: the trailer, then u64 kind, u64 length)."""
    data = open(path, "rb").read()
    off = int.from_bytes(data[-48:-40], "little")
    end = off + int.from_bytes(data[-40:-32], "little")
    out = []
    while off < end:
        k, n = int.from_bytes(data[off:off + 8], "little"), int.from_bytes(data[off + 8:off + 16], "little")
        out.append(k)
        off += 16 + n
    return out


def group_build(d):
    write_program(d)
    exe = os.path.join(d, "app")
    p = subprocess.run([VO, "build", "-o", exe, "main.vo"], cwd=d, capture_output=True, text=True)
    case("build: builds", p.returncode == 0, p.stderr)
    away = os.path.join(d, "away")
    os.mkdir(away)
    shutil.copy(exe, away)
    r = run(away, "migrate", exe=os.path.join(away, "app"))
    case("build: applies from the executable", r[:2] == (0, "ok [0001_notes.sql, 0002_tags.sql, 0003_seen.sql]"), r)
    case("build: the same rows", rows(away) == [("store", i + 1, n, sha(t), "run") for i, (n, t) in enumerate(FILES.items())])
    if shutil.which("strace"):
        os.remove(os.path.join(away, "app.db"))
        p = subprocess.run(["strace", "-f", "-e", "trace=openat", os.path.join(away, "app"), "migrate"], cwd=away,
                           capture_output=True, text=True)
        case("build: nothing opened under migrations/", "migrations/" not in p.stderr)
    plain = os.path.join(d, "plain")
    os.mkdir(plain)
    open(os.path.join(plain, "main.vo"), "w").write('fn main() uses console {\n    print("hi");\n}\n')
    subprocess.run([VO, "build", "-o", "hi", "main.vo"], cwd=plain, capture_output=True)
    case("build: no migrations, no kind-6 record", 6 not in kinds(os.path.join(plain, "hi")))
    case("build: kind-6 records with migrations", kinds(exe).count(6) == 3, kinds(exe))


def group_status(d):
    write_program(d)
    r = run(d, "status")
    case("status: never migrated: every file", r[:2] == (0, "ok [0001_notes.sql, 0002_tags.sql, 0003_seen.sql]"), r)
    case("status: no table created", rows(d) is None)
    run(d, "to", "1")
    before = hashlib.sha256(open(os.path.join(d, "app.db"), "rb").read()).hexdigest()
    r = run(d, "status")
    case("status: behind", r[:2] == (0, "ok [0002_tags.sql, 0003_seen.sql]"), r)
    after = hashlib.sha256(open(os.path.join(d, "app.db"), "rb").read()).hexdigest()
    case("status: the file unchanged", before == after)
    r = run(d, "ro-status")
    case("status: on a read-only database", r[:2] == (0, "ok [0002_tags.sql, 0003_seen.sql]"), r)
    run(d, "migrate")
    r = run(d, "status")
    case("status: up to date", r[:2] == (0, "ok []"), r)
    open(os.path.join(d, "migrations/store/0001_notes.sql"), "a").write("-- x\n")
    r = run(d, "status")
    case("status: changed", r[:2] == (1, "err changed: 0001_notes.sql was edited after it was applied"), r)


def group_takeover(d):
    write_program(d, files={"0001_lobby.sql": "create table if not exists players (name text primary key);\n"
                                              "create table if not exists matches (id integer primary key);\n"})
    db = sqlite3.connect(os.path.join(d, "app.db"))
    db.execute("create table if not exists players (name text primary key)")
    db.execute("create table if not exists matches (id integer primary key)")
    db.execute("insert into players values ('ada')")
    db.commit()
    db.close()
    r = run(d, "take", "1")
    case("takeover: notes file 1", r[:2] == (0, "ok") and [x[4] for x in rows(d)] == ["taken_over"], (r, rows(d)))
    r = run(d, "migrate")
    case("takeover: then nothing to apply", r[:2] == (0, "ok []"), r)
    open(os.path.join(d, "migrations/store/0002_rating.sql"), "w").write("alter table players add column rating integer;\n")
    r = run(d, "migrate")
    case("takeover: a file 2 applies once", r[:2] == (0, "ok [0002_rating.sql]"), r)
    r = run(d, "take", "1")
    case("takeover: refused the second time", r[:2] == (1, "err refused: store already has applied migrations"), r)
    r = run(d, "take", "9")
    case("takeover: past the last file", r[:2] == (1, "err error: no file number 9 in store"), r)
    db = sqlite3.connect(os.path.join(d, "app.db"))
    case("takeover: the data kept", db.execute("select name from players").fetchall() == [("ada",)])
    db.close()


def group_replay(d):
    def record(where, name, *args):
        rec = os.path.join(where, name)
        p = subprocess.run([VO, "run", "--timeout", "0", "--record", rec, "main.vo", "--"] + list(args), cwd=where,
                           capture_output=True, text=True)
        return rec, (p.returncode, p.stdout)

    def replay(name, rec, want):
        db = os.path.join(os.path.dirname(rec), "app.db")
        if os.path.exists(db):
            os.remove(db)
        p = subprocess.run([VO, "replay", rec], cwd=os.path.dirname(rec), capture_output=True, text=True)
        case(f"replay: {name}", (p.returncode, p.stdout) == want, (p.returncode, p.stdout, p.stderr, want))

    write_program(d)
    applies = record(d, "applies.jsonl", "migrate")
    none = record(d, "none.jsonl", "migrate")
    replay("applies", *applies)
    replay("applies none", *none)
    tags = os.path.join(d, "migrations/store/0002_tags.sql")
    run(d, "migrate")
    open(tags, "a").write("-- x\n")
    refused = record(d, "refused.jsonl", "migrate")
    case("replay: the refused run is refused", refused[1][0] == 1 and "changed:" in refused[1][1], refused)
    replay("refused", *refused)
    open(tags, "w").write(FILES["0002_tags.sql"])
    e = os.path.join(d, "failing")  # 0001 fails on a database whose notes table exists already
    write_program(e)
    db = sqlite3.connect(os.path.join(e, "app.db"))
    db.execute("create table notes (x)")
    db.commit()
    db.close()
    failing = record(e, "rec.jsonl", "migrate")
    case("replay: the failing file fails", failing[1][0] == 1 and
         failing[1][1].startswith("err failed: 0001_notes.sql line 1: table notes already exists"), failing)
    replay("fails in a file", *failing)
    open(os.path.join(d, "migrations/store/0001_notes.sql"), "a").write("-- edited after recording\n")
    p = subprocess.run([VO, "replay", applies[0]], cwd=d, capture_output=True, text=True)
    case("replay: an edited file is R0014 naming it", "R0014" in p.stderr and "0001_notes.sql" in p.stderr, p.stderr)


TIMED = r"""import std.sqlite;
import std.migrations;

fn main() uses console, clock, file.read("./"), file.write("./") {
    match sqlite.open("app.db") {
        case ok(db) {
            let s = migrations.named("store");
            let t0 = now_ms();
            for _ in 0..200 {
                match sqlite.migrate(db, s) {
                    case ok(_) {
                    }
                    case err(e) {
                        print(e);
                    }
                }
            }
            let t1 = now_ms();
            for _ in 0..200 {
                match sqlite.migration_status(db, s) {
                    case ok(_) {
                    }
                    case err(e) {
                        print(e);
                    }
                }
            }
            print(str(t1 - t0) + " " + str(now_ms() - t1));
        }
        case err(e) {
            print(e);
        }
    }
}
"""


def group_speed(d):
    files = {f"{i:04d}_t{i}.sql": f"create table t{i} (x integer, y text);\ncreate index t{i}_x on t{i} (x);\n"
             for i in range(1, 32)}
    write_program(d, files=files)
    run(d, "migrate")
    open(os.path.join(d, "main.vo"), "w").write(TIMED)
    code, out, err = run(d)
    try:
        m, s = (int(x) / 200 for x in out.split())
    except ValueError:
        case("speed: runs", False, (out, err))
        return
    print(f"speed: up-to-date migrate {m:.2f} ms, migration_status {s:.2f} ms (31 files)")
    case("speed: each under 50 ms", m < 50 and s < 50)


GROUPS = {"sqlite": group_sqlite, "concurrent": group_concurrent, "build": group_build, "status": group_status,
          "takeover": group_takeover, "replay": group_replay}
OUTSIDE = {"speed": group_speed}


def main():
    args = sys.argv[1:]
    names = list(GROUPS)
    if "--group" in args:
        names = [a for i, a in enumerate(args) if i and args[i - 1] == "--group"]
    with tempfile.TemporaryDirectory() as d:
        for n in names:
            sub = os.path.join(d, n)
            os.mkdir(sub)
            (GROUPS.get(n) or OUTSIDE[n])(sub)
    print(f"migrations: {len(names)} groups, {cases} cases, {len(failures)} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(line_buffering=True)
    sys.exit(main())
