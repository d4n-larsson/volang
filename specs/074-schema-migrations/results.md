# Results: schema migrations

Measured on the development machine (x86-64) on 2026-12-08 unless noted.

| Criterion | Result | How |
|---|---|---|
| SC-001 kvitter's 31 files give the same schema as `db/migrate.sh` | **Met** | vo-postgres `tests/postgres.py --group kvitter`: a throwaway `postgres:17.12` container, `migrate` into one database and migrate.sh's loop (psql, one transaction per file) into another; `pg_dump --schema-only` without the two bookkeeping tables is identical (2,170 lines: tables, indexes, PL/pgSQL functions, triggers). All 31 files apply in 0.3 s. |
| SC-002 a copy of kvitter's database taken over at 31 | **Met** | same group: `take_over(db, set, 31)` on the database migrate.sh made; `migrate` applies nothing; a 32nd file applies once, then nothing. |
| SC-003 8 processes × 50 repetitions, each file once | **Met** | `tests/migrations.py --group concurrent` (SQLite file: 6 files, 8 processes, 50 repetitions, every call ok, every file one row); vo-postgres `--server --group migrations` with `VO_PG_REPS=50` (the same against Postgres). |
| SC-004 up-to-date `migrate` and `migration_status` under 50 ms | **Met** | `tests/migrations.py --group speed`, 31 files, 200 calls each: 0.10 ms and 0.07 ms a call on SQLite. Not timed on Postgres. |
| SC-005 each mistake of story 2 reported with its code and file | **Met** | golden cases `names` (E0126), `numbering` (E0127), `content` (E0128), `named_argument` (E0129), `sqlite_check` (E0323 at the statement in the file: syntax, schema, `'now'`, `?`); catalog entries with examples. No machine fixes: the fix is renaming or renumbering a file, not an edit. |
| SC-006 tests use the program's schema with no table written in test code | **Met** | `tests/cases/migrations/test_schema` (migrate on `open_memory`, `migrate_to` for a test of migration 2) and `test_missing` (a file removed: the test fails with `table notes has no column named tag`, the other test runs); match-lobby's tests now migrate their in-memory database. |
| SC-007 recordings replay offline | **Met for SQLite; Postgres partly** | `tests/migrations.py --group replay`: runs that apply, apply none, are refused and fail in a file replay to the same output and status with the database removed; a file edited after recording stops with R0014 naming `script` and the file. Postgres: a recorded run replays offline through the TCP recording (checked by hand: two files applied, then status), but that recording keeps only what the server sent, so a file edited since gives different output, not R0014. |
| SC-008 match-lobby on migrations | **Met** | `src/migrations/lobby/0001_initial.sql`; `reset()` migrates before serving and takes over a database made by the 0.16 lobby (checked on the local `data/lobby.db` of the old version: its tables kept, row 1 `taken_over`); tests and the re-recorded `recordings/demo.jsonl` pass offline (`build_examples.py`). |
| SC-009 docs, suites, three architectures, programs without migrations unchanged | **Met** | site and reference examples pass; `tests/cases/migrations` and `tests/migrations.py --quick` pass on ARM64 and RISC-V under qemu, under the stress collector (interval 1) and under ASan/UBSan; the golden and step suites changed only in line numbers of `std/sqlite.vo` and the new module in `vo doc`'s list. |

## What was built

- `src/migrations.c`: sets found beside the entry file, read once by `check_program`, E0126 to E0128,
  E0129 for `migrations.named`, the scratch run of a set that a std.sqlite migration call names
  (E0323 in the file), payload records of kind 6 for `vo build`, `__migration_set` (each file's name,
  text and SHA-256), the impact roles' path test.
- `src/sqlite_rt.c`: `__sql_script` runs a file's statements in turn (the authorizer refuses
  transaction statements while it runs; `?` and `'now'` refused for the whole file), an error is
  `line N: KIND: MESSAGE`; a recorded `sql` event `script` with the file's name and text. `__sql_tx`
  op 4 is the migration lock: `BEGIN IMMEDIATE` waiting up to 60 s. (Planned as a separate
  `__sql_wait` builtin; one more `__sql_tx` operation did the same with less.)
- `std/migrations.vo` (`File`, `Set`, `Applied`, `named`, `missing`) and in `std/sqlite.vo`
  `migrate`, `migrate_to`, `migration_status`, `take_over`.
- `vo impact`: `migration added`, `migration edited`, `migration removed` (text and JSON, with
  `migrations_added` and `migrations_edited` in the summary).
- vo-postgres 0.6.0 (not tagged or pushed): `wire.simple_query`, `exchange.script` (a failure's position
  turned into the file's line; R8's question answered: the server counts from the start of the whole
  text), the four functions in `client.vo` with `pg_advisory_xact_lock(7623198501)` and
  `lock_timeout = '60s'`; groups `migrations` (real server) and `kvitter` (own container).

## Not done, or done differently

- **`?` in a Postgres set** is not E0128 (jsonb's `?` operator is SQL there); `?` is refused only in a
  SQLite set, by the scratch run and at run time.
- **A Postgres failure while a statement runs** (a constraint) has no position from the server, so its
  error names the file without a line.
- **A transaction statement in a Postgres file at run time**: `vo check` refuses it (E0128) and a
  program runs only after its check, so the package does not scan again before sending.
- **The scripted Postgres peer** (`tests/postgres_server.py`) was not taught the simple query: the
  package's migration tests need a real server (`--server`, or the `kvitter` group's own container).
- **The lock's 60 s limit** is not exercised by a test (it would hold a lock for a minute); the busy
  text is produced from SQLite's `busy:` and Postgres's SQLSTATE 55P03.
- **vo-postgres's `move` group** fails against this volang with or without these changes (the
  notes-api comparison); not looked into here.
