# Quickstart: validating schema migrations

Prerequisites: `make` (the toolchain), Python 3; for the Postgres scenarios Docker with the
`postgres:17.12` image (already present on the development machine). Never use kvitter's running
containers: every Postgres scenario starts its own throwaway container on a free port.

## 1. A SQLite program brings its database up to date (story 1)

`tests/migrations.py` group `sqlite` writes a program with `migrations/store/0001..0003`, runs it against
a database file twice, adds `0004`, runs it again.

Expected: `0001..0003` applied on the first run, nothing on the second, `0004` alone on the third;
`vo_migrations` has four rows with the files' hashes. An edited `0002` gives `changed: 0002_...`; a
database with a row 5 gives `newer: ...`; a failing statement in `0004` leaves no trace of it and gives
`failed: 0004_... line N: ...`.

## 2. `vo check` (story 2)

`tests/cases/migrations/` golden cases, one per mistake: a repeat, a gap, a malformed name, a stray
file, an empty file, `begin;`, a `?`, an unknown set in `named`, a SQLite schema error in file 3.

Expected: E0126 to E0129 and E0323, each at the file and line.

## 3. Built and moved (story 1, scenario 6)

`vo build` the program of 1, copy the executable alone to a scratch directory, run it there.

Expected: the same applied list; `strace -f -e trace=openat` shows no read under `migrations/`.

## 4. Several processes at once (SC-003)

Group `concurrent`: 8 processes against one SQLite file, 50 repetitions; with `--postgres`, the same
against a throwaway container.

Expected: every file applied exactly once (one row each; a file whose SQL would fail on a second run, such
as `create table`, never fails), every process exits 0.

## 5. Tests on the real schema (story 3)

`tests/cases/migrations/test_schema/`: a test opens `open_memory`, calls `migrate`, inserts into a column
file 2 adds. Removing file 2 makes the test fail with the database's message.

## 6. Status and takeover (stories 4 and 5)

Group `status`: `migration_status` on up-to-date, behind, changed and never-migrated databases; the file's
bytes are unchanged afterwards (hash of the database file before and after).

Group `kvitter` (Postgres, outside `make test`): kvitter's 31 files applied by `migrate` against a fresh
container give the same `pg_dump --schema-only` as `db/migrate.sh` applied to another (SC-001); a third
container prepared by `migrate.sh` is taken over at 31, `migrate` applies nothing, a 32nd file applies
once (SC-002).

## 7. Impact (story 2, scenario 5)

`git diff` of a change that adds `0004` and edits `0002`, piped to `vo impact main.vo --diff -`.

Expected: one `migration added` and one `migration edited` line; `--json` counts 1 and 1.

## 8. Replay (story 6)

Group `replay`: record runs that apply, skip, refuse and fail; replay each with the network off (Postgres
through the TCP recording, SQLite through `sql` events); edit a file and replay again.

Expected: identical output and exit status; the edited file gives R0014 naming the `script` call and the
file.

## 9. The example (SC-008)

`examples/match-lobby`: `vo test`, the recording, and a database made by the 0.16.0 version taken over at
start.

## 10. Timing (SC-004)

Group `speed`: 200 calls of `migrate` and `migration_status` on an up-to-date database with 31 files.

Expected: each under 50 ms on the development machine.
