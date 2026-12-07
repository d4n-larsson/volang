# Implementation Plan: Schema migrations

**Branch**: `074-schema-migrations` (work on `main`, as for the specs before) | **Date**: 2026-12-07 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/074-schema-migrations/spec.md`

## Summary

A program keeps numbered SQL files in named sets under `migrations/`; they are part of the program, as
its source is, and a built executable carries them. One call per database applies the missing ones.

- **Files** (story 1): `src/migrations.c` finds `migrations/SET/NNNN_name.sql` beside the entry file,
  reads them under `check`, `run`, `test` and `build`, and takes them from the
  payload (record kind 6) in a built executable (R1, R2). `migrations.named("store")` gives the set, with
  no effect (R3).
- **Apply** (story 1): `std.sqlite` and the postgres package each get `migrate`, `migrate_to`,
  `migration_status` and `take_over`; the comparison of a set with its rows is one pure function in
  `std.migrations` both call (R4). A file runs in its own transaction under the database's lock, its row
  inserted in the same transaction, the lock taken again per file (R6, R7); errors are text whose first
  word is the kind (R5). SQLite runs a file with a new builtin, `__sql_script`; Postgres with a
  simple-query message (R8). The bookkeeping table is `vo_migrations` (R9).
- **Check** (story 2): E0126 to E0129 for names, numbering, content and the set named; a SQLite set is
  applied to a scratch database by `vo check`, its first failure E0323 in the file (R10). `vo impact`
  lists added, edited and removed migration files (R11).
- **Test** (story 3): the test calls `migrate` itself (Q2, R12).
- **Status and takeover** (stories 4, 5): `migration_status` changes nothing; `take_over` notes files
  1..N; recipes for kvitter and match-lobby (R15).
- **Record** (story 6): `script` is a recorded `sql` event naming the file; Postgres is in its TCP
  recording already (R13).

| Part | File | What |
|---|---|---|
| Sets | `src/migrations.c` (new, about 450 lines) | finding and reading sets, the payload records, the checks (E0126 to E0129), the scratch run of a SQLite set, `__migration_set`, registering a file for a diagnostic, the impact roles' paths |
| Build | `src/build.c` | payload record kind 6 written and read |
| SQLite | `src/sqlite_rt.c`, `src/check_sqlite.c` | `__sql_script` (statements in turn, the authorizer refusing transactions, `line N:` errors, the `script` event), `__sql_wait` (the connection's busy limit); the checker marks a set as SQLite from a migration call |
| Builtins | `src/vo.h`, `src/check_expr.c`, `src/check_effects.c`, `src/rt_call.c` | `__migration_set` (130), `__sql_script` (131), `__sql_wait` (132); `B_LAST`, `B_COUNT` 132 |
| Impact | `src/query.c` | the three migration roles, text and JSON |
| Library | `std/migrations.vo` (new, about 120 lines), `std/sqlite.vo` (about 130 lines) | [contracts/migrations.md](contracts/migrations.md) |
| Catalog | `docs/errors.md`, the error catalog in the binary | E0126 to E0129 with examples and fixes |
| Postgres | `~/dev/priv/vo-postgres` (its own repository, 0.6.0) | `wire.simple_query`, its round trip, the four operations, the advisory lock; tests on the scripted peer and on a throwaway server (R14) |
| Docs | `docs/reference.md` (R16), `site/docs/guide/` (the databases page: files, `main`, tests, status, takeover, kvitter's recipe), `docs/roadmap.md`, `CHANGELOG.md`, `docs/stability.md` (a new std module) | FR-018 |
| Tests | `tests/migrations.py` (new; groups sqlite, check, build, concurrent, status, replay, speed; `--quick` in `make test`), `tests/cases/migrations/` (golden), a `vo impact` case | [quickstart.md](quickstart.md) |
| Example | `examples/match-lobby/` | `migrations/lobby/0001_initial.sql`; `create table if not exists` gone; takeover at start of a database made by 0.16.0 (SC-008) |

## Technical Context

**Language/Version**: C (C11, freestanding, no libc) and vo.

**Primary Dependencies**: none new (SQLite is vendored already; Postgres is the package's).

**Storage**: the program's own databases; the toolchain adds the table `vo_migrations` to a database only
when the program migrates it.

**Testing**: golden cases for the checks and for the library under `vo test` on in-memory databases;
`tests/migrations.py` for files on disk, built executables, concurrency, status, takeover, replay and
timing; the package's tests on its scripted peer and, outside quick runs, on a throwaway `postgres:17.12`
container (never kvitter's); `make quick AREA=migrations` between edits, `make test` once per change, the
stress build and the interval-1 stress run for the new C; the gate only when asked.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64.

**Project Type**: compiler toolchain with its standard library, and one package in its own repository.

**Performance Goals**: SC-004 (up-to-date `migrate` and `migration_status` under 50 ms with 31 files);
the check of a SQLite set adds milliseconds to `vo check`.

**Constraints**: programs without `migrations/` behave as before (no table, no check, no output change);
no static buffer over 64 KiB (migration files are not in the fixed file table, R2); no new effect or
grant; the reference within 15,200 tokens.

**Scale/Scope**: about 750 lines of C (migrations 450, SQLite 150, impact 60, the rest 90), 250 lines of
vo in std, about 200 in the package, about 700 lines of tests, the example's change.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | The schema is plain SQL files in the place an agent expects, one call in `main`, the same call in a test; every mistake an agent makes with migrations (a repeated number after a merge, a gap, an edited applied file, a bad statement) is a check error or an `impact` line before it is a failed deploy. | Pass |
| II. Machine-readable feedback | Four new codes with catalog entries and fixes where one exists (the next free number for a repeat); E0323 reused in files; errors are kind-first texts; `vo impact --json` roles. | Pass |
| III. Determinism | Files are part of the program (hashed, carried in the build); SQLite reads no clock (no time in its rows, R9); each SQLite script is a recorded event; Postgres answers are in the TCP recording. | Pass |
| IV. Test-first | Golden cases and `tests/migrations.py` groups per story before the code; the example's tests apply its set. | Pass |
| V. Single source of truth, minimal surface | One comparison in `std.migrations` for both engines; the operations sit in the module that owns the database, with that module's error convention; files beside the entry file; the existing E0323 and recording reused; no generic database abstraction. | Pass |
| VI. Backend network services | Write: the schema lives with the program. Review: `vo impact` shows an edited applied migration. Operate: `vo build` carries them, a deploy is one start, `migration_status` for readiness, the lock for many instances. | Pass |
| Implementation constraints | C11 freestanding, no new syscalls, no static buffer over 64 KiB, no new vendored code; the stress and instrumented builds run the new C. | Pass |

Re-checked after Phase 1: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/074-schema-migrations/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/migrations.md
├── checklists/requirements.md
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
src/
├── migrations.c         # new: sets, checks, payload, the builtin
├── build.c, sqlite_rt.c, check_sqlite.c, query.c, vo.h, check_expr.c, check_effects.c, rt_call.c
std/
├── migrations.vo        # new
└── sqlite.vo            # the four operations
tests/
├── migrations.py        # new
└── cases/migrations/    # golden cases
examples/
└── match-lobby/         # SC-008
~/dev/priv/vo-postgres/  # the package's four operations (its own repository)
```

**Structure Decision**: one new C file for the sets and their checks, as spec 064 added `spec.c` for
`vo.spec`; one new std module for what both engines share.

## Order of work

1. `src/migrations.c`: finding and reading sets, E0126 to E0128, `__migration_set`, `std.migrations`
   (`named`, E0129, `missing`): the files half of story 2 and the base of story 1.
2. `__sql_script`, `__sql_wait`, the four SQLite operations, the bookkeeping table, the lock: story 1 on
   SQLite; story 3's tests on `open_memory`.
3. The scratch run of a SQLite set in `vo check` (E0323 in files); `vo impact`'s roles: story 2.
4. Payload records in `vo build`: story 1, scenario 6.
5. `migration_status`, `take_over`: stories 4 and 5; recording of `script`: story 6.
6. The postgres package (0.6.0) and its real-server group: SC-001 to SC-003 on Postgres.
7. Docs, the example, timing, ARM64 and RISC-V, results.

## Complexity Tracking

No violations.
