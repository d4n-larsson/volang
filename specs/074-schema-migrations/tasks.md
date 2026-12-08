---

description: "Task list for vo-lang spec 074: schema migrations"
---

# Tasks: Schema migrations

**Input**: Design documents from `specs/074-schema-migrations/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R16), data-model.md, contracts/migrations.md, quickstart.md

**Tests**: REQUIRED (constitution IV). Each story's golden cases and its group in `tests/migrations.py`
land first and fail before its code.

**Organization**:
- Setup: three builtins, the new C file, the test script, the quick area, the catalog entries.
- Foundation: sets found and read, E0126 to E0129, `std.migrations` (`named`, `missing`). After it a
  program can name a set and compare it with rows, with no database.
- US1 (P1) a program brings its database up to date: SQLite's script and wait, the four-step loop, the
  lock, a built executable.
- US2 (P1) mistakes found before the program runs: a SQLite set applied by `vo check`; `vo impact`.
- US3 (P1) tests run on the real schema.
- US4 (P2) status without a change. US5 (P2) takeover. US6 (P2) record and replay.
- Postgres: the same four operations in the `vo-postgres` package, labelled by the story each serves.
- Polish: docs, the example, speed, stress, three architectures, `make test`, results.

## Format: `[ID] [P?] [Story] Description`

## Conventions

- **Names, texts and codes**: contracts/migrations.md; decisions: research.md R1 to R16. Verbatim: a set's
  name `[A-Za-z0-9_]+`; a file's name `[0-9]+_[A-Za-z0-9_]+\.sql`, "numbers 1..n with no gap or repeat"
  (leading zeros ignored); a file "1 byte to 1 MiB"; "at most 4,096 files and 64 MiB over all sets"; the
  lock wait "60 s"; the table `vo_migrations` with key `(set_name, number)` and `how` "`run` or
  `taken_over`"; Postgres's advisory key `7623198501`; payload record kind 6.
- **Where the files are**: `migrations/` beside the entry file only; no ancestor is searched (R1).
- **Nothing changes without `migrations/`**: no table, no check, no output change. Every existing golden
  case and `make quick AREA=sqlite` pass unchanged after every phase.
- **Errors** are `str` texts whose first word is the kind (R5): `changed:`, `newer:`, `failed: NAME line
  N:`, `busy:`, `refused:`, `error:`, and the engine's own.
- **C code**: sets in `src/migrations.c`; SQLite's script and wait in `src/sqlite_rt.c` (models:
  `exec_db`, `tx_db`, `event_ident`, `record`, the replay readers); the checker's hook in
  `src/check_sqlite.c` (model: `sql_literal`, `is_sqlite_fn`); payload records in `src/build.c` (model:
  `K_MANIFEST`). A migration file enters `file_add` only when a diagnostic points into it (R2). Every heap
  pointer held across an allocation is rooted; after each C task `make STRESS=1` and
  `tests/run.sh --stress 1 tests/cases/migrations`.
- **No static buffer over 64 KiB**: the sets' table is allocated, not static.
- **Golden cases** are directories `tests/cases/migrations/NAME/` holding `main.vo` (or `main_test.vo`)
  and `migrations/SET/*.sql`, with `.cmd`/`.code` files as other cases; accept with `--accept` and review
  the diff. Everything needing a database file, processes or a build is in `tests/migrations.py`, whose
  programs and files are written to a scratch directory by the script.
- **Postgres** runs only in throwaway `postgres:17.12` containers on free ports, started and removed by
  the tests; never kvitter's containers or databases. Its work is in `~/dev/priv/vo-postgres`; nothing
  there is tagged or pushed in this spec.
- **Doc comments**: every exported item has one with examples in the form `#     EXPR is VALUE`;
  private functions have none. No spec numbers on the site.
- **Shortcuts are marked** with a `ponytail:` comment where they are built.
- `make quick AREA=migrations` between edits; `make test` once, in T042; the gate is not run. Never two
  suites at once.

---

## Phase 1: Setup

- [x] T001 Add the builtins in `src/vo.h`, `src/check_expr.c`, `src/check_effects.c`, `src/rt_call.c` (`B_COUNT` and `B_LAST` 132, the static assert's first term): `__migration_set(name)` (130; no effect; `result[list[str]]`, the files as name and text pairs in number order) calling `mg_set(Str *name, Node *call)`; `__sql_script(id, name, text)` (131; typed as `__sql_exec`, `result[void]`) calling `sql_prim_script`; `__sql_wait(id, ms)` (132; returns nothing) calling `sql_prim_wait`. Stubs in `src/migrations.c` and `src/sqlite_rt.c`.
- [x] T002 [P] Create `src/migrations.c` (header comment from research R1, R2, R10; `#include "vo.h"`) and add it to `Makefile` wherever `src/spec.c` is listed.
- [x] T003 [P] Create `tests/migrations.py` after `tests/rooms.py` (`--quick`, `--group NAME`; a scratch directory per group; `write_program(dir, main, sets)`, `run(dir, *args)`, `rows(db_path)` reading `vo_migrations` with Python's `sqlite3`); area `migrations` in `tools/quick.sh` (`tests/migrations.py --quick`, `tests/cases/migrations`, the `sqlite` cases; `src/migrations.c`, `std/migrations.vo` and `tests/migrations.py` map to it) and `"migrations.py --quick"` in `make test`'s scripts in `Makefile`.
- [x] T004 [P] Catalog entries E0126 `migration_name`, E0127 `migration_numbering`, E0128 `migration_content`, E0129 `migration_set` in `docs/errors.md` (each with Example and Fixed, as E0123 to E0125), and in the catalog the binary embeds; `tests/catalog.py` passes once T005's cases exist.

---

## Phase 2: Foundation (sets, their checks, `std.migrations`)

**Goal**: a program's sets are found, read and checked; `migrations.named` gives one; `migrations.missing` compares it with rows.

- [x] T005 [P] Golden cases in `tests/cases/migrations/` (fail until T008): `named_test` (`named("store")` of three files: numbers, names, texts, 64-hex hashes; `missing` with no rows, rows 1 to 2, a row with another hash (`err("changed: ...")`), a row 4 past the set (`err("newer: ...")`), a row 2 under another name (`newer`)), `none` (a program with no `migrations/`: output unchanged, no new line), and one case per diagnostic: `bad_set_name` (`migrations/my-set/`), `bad_file_name` (`1-init.sql`, `0001_init.SQL`), `stray_file` (`README.md`; a dot file beside it is skipped), `repeat` (two files numbered 7: one E0127 naming both), `gap` (1, 2, 4: 3 missing), `starts_at_2`, `empty_file`, `begin` (`begin;` in a file), `param` (`?`), `unclosed_quote`, `unclosed_dollar` (`$$` without its end), `unknown_set` (`named("nope")`), `not_literal` (`named(s)` with a variable). Each error case has its `.code` 1.
- [x] T006 Finding and reading sets in `src/migrations.c` (R1, R2): `mg_load(entry)` reads `migrations/` beside the entry file (no ancestor), each set directory, each file; a table of sets allocated on the heap (name; files: number, name, bytes, path); limits "1 MiB" per file, "4,096 files and 64 MiB" in all (E0128 past them); called by the loader for `check`, `run`, `test`, `build` and `impact` once the entry is known; under a built executable (T014) it never reads the disk. `mg_diag(file, start, end, code, text)` registers the file with `file_add` the first time a diagnostic points into it.
- [x] T007 The checks for every set in `src/migrations.c` (R10): E0126 (a set name not `[A-Za-z0-9_]+`, a file name not `[0-9]+_[A-Za-z0-9_]+\.sql`, any other entry; dot files skipped), E0127 (a repeat names both files; a gap names the missing number; numbers start at 1), E0128 (an empty file; over 1 MiB; an unclosed `'...'`, `"..."`, `/* */` or `$tag$` body; a statement whose first word is `begin`, `commit`, `rollback`, `savepoint`, `release` or `start transaction`, not `end`; a `?` outside quotes and comments). A scanner of about 80 lines for quotes, comments and `$tag$` bodies (`ponytail:` Postgres `begin atomic` bodies are not split-aware).
- [x] T008 `std/migrations.vo` (new, contract): `File`, `Set`, `Applied`, `named` (calls `__migration_set`, parses each number from the name, hashes with `crypto.sha256` and `bytes.to_hex`), `missing` (data-model.md's rules: newer, changed, else applied; the missing in order); `mg_set` in `src/migrations.c` answers from the table; E0129 in the checker for a call of `std.migrations`' `named` whose argument is not a string literal or constant, or names no set (model: `sql_literal`). Doc comments with examples; `docs/stability.md` lists the module; accept T005's cases; `make quick AREA=migrations`; `tests/std_names.py`; `tests/catalog.py`.

**Checkpoint**: sets are part of a program and checked; nothing reaches a database yet.

---

## Phase 3: User Story 1 - A program brings its database up to date (P1) 🎯 MVP

**Goal**: on SQLite, `migrate` and `migrate_to` apply the missing files, each in its own transaction with its row, under the lock; a built executable carries its sets.

**Independent Test**: `python3 tests/migrations.py --group sqlite --group concurrent --group build`.

- [x] T009 [P] [US1] Fill group `sqlite` in `tests/migrations.py` (fails until T012): story 1's independent test (three files, two runs, a fourth file); scenarios 1 to 5 (the order and the rows with hashes; nothing on a second run; a failing second statement in a file leaves none of that file, the earlier files applied, nothing after tried, `failed: NAME line N: ...`; an edited applied file is `changed: NAME ...` and nothing applied; a row 5 the program lacks is `newer: ...`); a set with no files creates the table and applies nothing; `open_readonly` with nothing to apply succeeds and with something gives `readonly: ...`; a process killed (SIGKILL) inside a long file leaves no row and the next run applies the file; `migrate_to(db, s, 2)` stops after 2, a number past the last is `error: no file number N in SET`.
- [x] T010 [US1] `sql_prim_script` in `src/sqlite_rt.c` (R8): the scanner's `'now'` and parameter rules on the whole text (the messages of `sql(...)`); each statement prepared from SQLite's tail pointer and stepped to its end; while a script runs the authorizer refuses `SQLITE_TRANSACTION` and `SQLITE_SAVEPOINT` with a message naming the statement; an error becomes `line N: KIND: MESSAGE`, N from the failing statement's start plus `sqlite3_error_offset`; `after_sqlite` per statement (the time limit, refusals); the recorded `sql` event, op `script`, with `"file"` and `"sql"` in its identity (contract's Recording).
- [x] T011 [US1] `sql_prim_wait` in `src/sqlite_rt.c` (R7): a busy limit per slot in ms (default 5,000, today's fixed limit), read by the busy handler through its user argument; a replayed connection ignores it; not recorded.
- [x] T012 [US1] `migrate` and `migrate_to` in `std/sqlite.vo` (R6, contract): set the wait to 60,000 ms; loop: `transaction`'s begin (write lock), `create table if not exists vo_migrations (...)` (contract's SQLite form), read the set's rows ordered by number, `migrations.missing`; on its err roll back and return it; when nothing is missing or the target is reached commit and return the names; else `__sql_script` the next file and insert its row (`how` `run`), commit, loop; a busy begin becomes `busy: another process held the migration lock for 60000 ms`; restore the wait on every path. Doc comments with examples on `open_memory`. Group `sqlite` passes; `make STRESS=1` and the stress run.
- [x] T013 [P] [US1] Fill group `concurrent` (SC-003): 8 processes started together against one database file, 50 repetitions, a set whose files fail if run twice (`create table`); every file one row, every process exits 0 with the files it applied, the union of the lists is every file once.
- [x] T014 [US1] Payload records in `src/build.c` and `src/migrations.c` (R2, contract): `cmd_build` writes each file as a kind-6 record (`SET/NAME`) and its kind-4 bytes; `app_register` hands kind 6 to `mg_add_app(path, bytes)`; with a payload, `mg_load` takes only those. Fill group `build`: the program of `sqlite` built, copied alone to a scratch directory and run there gives the same applied list; `strace -f -e trace=openat` shows nothing opened under `migrations/`; an executable built from a program with no `migrations/` has no kind-6 record.

**Checkpoint**: the MVP: a SQLite service migrates itself at start, also as one executable.

---

## Phase 4: User Story 2 - Mistakes are found before the program runs (P1)

**Goal**: `vo check` applies a SQLite set to a scratch database; `vo impact` names migration changes.

**Independent Test**: `tests/run.sh tests/cases/migrations` and the `impact` cases.

- [x] T015 [P] [US2] Golden cases (fail until T017): `sqlite_schema` (file 3 makes an index on a table no file creates: E0323 at file 3's line and column), `sqlite_syntax` (a typo in the second statement of file 2), `sqlite_now` (`default (datetime('now'))`: E0323 with the `'now'` message), `sqlite_twice` (two calls name the set: one report), `via_variable` (the set passed through a `let`: no E0323, run time reports it), `postgres_like` (a set named only by `named` with `$$` bodies: no SQLite check, the common rules only); and in `tests/cases/migrations/impact/` a program with a `.cmd` running `vo impact main.vo --diff FILE` on diffs that add 0004, edit 0002 and remove 0003 (text and `--json`).
- [x] T016 [US2] The SQLite check in `src/check_sqlite.c` and `src/migrations.c` (R10): a call of `std.sqlite`'s `migrate`, `migrate_to`, `migration_status` or `take_over` whose set argument is written `migrations.named(LITERAL)` (or a constant) marks the set SQLite; after the program is checked each marked set is applied once, in order, to a fresh scratch in-memory connection (`sql_check_script` in `src/sqlite_rt.c`, the authorizer and scanner rules of T010); the first failure is E0323 at the statement's place in the file (`mg_diag`), schema errors included.
- [x] T017 [US2] `vo impact` in `src/query.c` (R11): diff files under the program's `migrations/` get roles `migration added` (old side `/dev/null`), `migration edited`, `migration removed` (new side `/dev/null`), the last two with the note "(a database that applied it refuses this program)"; printed after the requirements; `--json` roles `migration_added`, `migration_edited`, `migration_removed` and counts `migrations_added`, `migrations_edited`. Accept T015's cases.

---

## Phase 5: User Story 3 - Tests run on the real schema (P1)

**Goal**: a test gets the program's schema with the same call as `main`; nothing is applied unasked.

**Independent Test**: `tests/run.sh tests/cases/migrations/test_schema tests/cases/migrations/test_missing`.

- [x] T018 [P] [US3] Golden cases: `test_schema` (`main_test.vo`: a test opens `open_memory`, calls `sqlite.migrate(db, migrations.named("store"))`, inserts into a column file 2 adds, reads it back; a second test opens its own database and finds it empty before migrating; a test of migration 2 itself with `migrate_to(db, s, 1)`, rows inserted, then `migrate` and the rows checked), `test_missing` (the same test with file 2 absent fails with the database's message; the other tests run).
- [x] T019 [US3] Make `vo test` load the sets (T006's loader call in test mode, `src/loader.c`) and accept T018's cases; nothing is applied to a database a test opens unless it calls an operation (R12).

---

## Phase 6: User Story 4 - The operator checks without changing anything (P2)

**Goal**: `migration_status` reports up to date, the missing files, or the error, and changes nothing.

**Independent Test**: `python3 tests/migrations.py --group status`.

- [x] T020 [P] [US4] Fill group `status` (fails until T021): up to date (`ok([])`), behind (the two missing names), changed and newer (the same texts as `migrate`), never migrated (every file; no `vo_migrations` created); the database file's SHA-256 is the same before and after each call; no lock held (a second process's `migrate` proceeds at once).
- [x] T021 [US4] `migration_status` in `std/sqlite.vo`: no transaction, no wait change; `vo_migrations` looked up in `sqlite_master` first (absent: every file missing); else the rows and `migrations.missing`. Doc comment with examples. Group `status` passes.

---

## Phase 7: User Story 5 - An existing database is taken over (P2)

**Goal**: `take_over` notes files 1..N as applied without running them.

**Independent Test**: `python3 tests/migrations.py --group takeover`.

- [x] T022 [P] [US5] Fill group `takeover` (fails until T023): a database whose tables came from `create table if not exists` (match-lobby's two tables); `take_over(db, s, 1)` adds row 1 with `how` `taken_over` and runs nothing; `migrate` then applies nothing; a file 2 added applies once; a second `take_over` is `refused: SET already has applied migrations`; `take_over(db, s, 9)` past the last file is `error: no file number 9 in SET`.
- [x] T023 [US5] `take_over` in `std/sqlite.vo`: in one transaction under the lock, create the table if missing, refuse when the set has rows, insert rows 1..N with the files' hashes and `how` `taken_over`. Doc comment with examples. Group `takeover` passes.

---

## Phase 8: User Story 6 - Record and replay (P2)

**Goal**: recordings of runs that migrate replay offline; a changed file is a replay mismatch naming it.

**Independent Test**: `python3 tests/migrations.py --group replay`.

- [x] T024 [P] [US6] Fill group `replay` (fails until T025): `vo run --record` of programs that apply files, apply none, are refused (`changed`), and fail in a file; `vo replay` of each with the database file removed: the same stdout and exit status; one file edited after recording: R0014 naming the `script` call and the file.
- [x] T025 [US6] The `script` event's replay reader in `src/sqlite_rt.c` (beside `exec`'s: the identity compared byte for byte, the outcome returned without SQLite); `sql_prim_wait` a no-op on a replayed connection (T011). Group `replay` passes.

---

## Phase 9: Postgres (the `vo-postgres` package, `~/dev/priv/vo-postgres`)

**Goal**: the same four operations on Postgres, with the advisory lock and the simple query.

**Independent Test**: `python3 tests/postgres.py --group migrations` in the package; the real-server group against a throwaway container.

- [ ] T026 (not done: the package tests migrations against a real server; see results.md) [P] [US1] In the package's `tests/postgres_server.py`: the simple query (`Q`: several statements, a script that fails at a position), `set local lock_timeout`, `pg_advisory_xact_lock`, `to_regclass`; group `migrations` in `tests/postgres.py` (fails until T028): the order, the rows, a failing file's `failed: NAME line N: ...` from the position, `changed`, `newer`, `busy` (SQLSTATE 55P03).
- [x] T027 [US1] `wire.simple_query(text)` in `src/wire.vo` and its round trip in `src/exchange.vo` (every result until ReadyForQuery; the first ErrorResponse with its position); in `src/statement.vo` a check that a script's quotes, comments and `$$` bodies are closed and that no statement starts a transaction (R8).
- [x] T028 [US1] `migrate` and `migrate_to` in `src/client.vo` (R6, R7, contract): per file `begin`; `set local lock_timeout = '60s'`; `select pg_advisory_xact_lock(7623198501)`; `create table if not exists vo_migrations (...)` (contract's Postgres form); the rows; `migrations.missing`; the file by simple query; its row (`how` `run`); `commit`; the error position turned into a line of the file; 55P03 becomes `busy: ...`. Doc comments. Group `migrations` passes.
- [x] T029 [US4] `migration_status` (`to_regclass('vo_migrations')` first; no transaction) and `take_over` in `src/client.vo`, with the package tests for both.
- [x] T030 [US1] A real-server group in the package's `tests/postgres.py` (`--real`, outside its quick run): starts `postgres:17.12` in Docker on a free port and removes it after. SC-001: kvitter's 31 files (copied from `~/dev/priv/kvitter/db/migrations/`) applied by `migrate` to one database and by `migrate.sh`'s loop (psql in the container) to another give the same `pg_dump --schema-only` (with `vo_migrations` and `schema_migrations` left out). SC-002: the second database taken over at 31; `migrate` applies nothing; a 32nd file applies once. SC-003: 8 processes × 50 repetitions on a fresh database.
- [x] T031 (the replay checked by hand; see results.md) [US6] A recording of a Postgres migration (the scripted peer) replays offline through the TCP recording; the package's README gains a "Migrations" section; its version becomes 0.6.0 with `vo 0.17.0` in its manifest (no tag, no push).

---

## Phase 10: Polish

- [x] T032 [P] `docs/reference.md` (R16): the `std.sqlite` row names the four operations and `std.migrations`' `named`; the same number of words cut elsewhere (budget 15,200 tokens); `tests/ref_examples.py` and `tests/doc_examples.py` pass; `tests/cases/doc/all.out` and `all_json.out` accepted.
- [x] T033 [P] Site: a section "Schema migrations" in the SQLite part of `site/docs/guide/` (find the page that documents `std.sqlite`) and in `site/docs/guide/postgres.md`: the files, the call in `main`, a test, `migration_status` for readiness, the takeover, kvitter's recipe (R15: move the files to `src/migrations/kvitter/`, `take_over(db, set, 31)` once). No spec numbers. `tests/site_examples.py` passes.
- [x] T034 [P] `docs/roadmap.md` (the 074 section and status row; the gap row removed; what is next), `CHANGELOG.md`, `docs/stability.md` (if T008 did not).
- [x] T035 [P] `examples/match-lobby/` (SC-008): `src/migrations/lobby/0001_initial.sql` with its two tables; `store.vo`'s `create table if not exists` statements go; at start, when the tables exist and the set has no rows, `take_over(db, s, 1)`, then `migrate`; tests migrate `open_memory`; README; re-record `recordings/demo.jsonl`; a database made by the 0.16.0 version is taken over and kept.
- [x] T036 [P] Group `speed` in `tests/migrations.py` (outside `make test`): SC-004, 200 calls each of `migrate` and `migration_status` on an up-to-date database with 31 files: each under 50 ms.
- [x] T037 Re-check the edge cases of spec.md against the built behaviour and add a test in `tests/migrations.py` or `tests/cases/migrations/` for any not yet covered.
- [x] T038 The stress build: `tests/migrations.py --quick` with `VO_BIN` absolute and `VO_GC_STRESS=1`; `tests/run.sh --stress 1 tests/cases/migrations`.
- [x] T039 The feature's golden cases and `tests/migrations.py --quick` on ARM64 and RISC-V under qemu.
- [x] T040 `make lint`; `make instrumented` for the new C (or its migrations area under ASan and UBSan).
- [x] T041 Programs without migrations behave as before: the whole golden suite and `tests/diff_engines.py` unchanged (inside `make test`).
- [x] T042 `make test` once; then `specs/074-schema-migrations/results.md` with each SC as met or not and how it was measured, and the spec's status set to Implemented.

## Dependencies

- Setup (T001–T004) → Foundation (T005–T008) → US1 (T009–T014).
- US2 (T015–T017) needs the foundation; its SQLite check (T016) needs T010's rules.
- US3 (T018–T019) needs US1 (T012).
- US4 (T020–T021) and US5 (T022–T023) need US1's loop; they are independent of each other.
- US6 (T024–T025) needs T010.
- Postgres (T026–T031) needs the foundation (`std.migrations`) and mirrors US1, US4, US5; T030 needs Docker.
- Polish needs everything; T035 needs US1 and US5.

## Parallel opportunities

- T002, T003, T004 beside T001.
- T005 beside T006–T008.
- T009 and T013 beside T010–T012; T015 beside T016–T017; T018, T020, T022, T024 beside their code.
- The Postgres phase (another repository) beside Phases 4 to 8.
- T032 to T036 beside each other.

## Implementation strategy

1. **MVP**: through T014: SQLite services migrate themselves, also as one built executable.
2. **Safe to change**: through T019: the checks, `vo impact`, tests on the real schema.
3. **Operable**: through T025: status, takeover, replay.
4. **Postgres**: T026–T031, kvitter's files on a real server.
5. **Complete**: docs, the example, speed, stress, other architectures, results.
