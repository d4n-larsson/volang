# Research: Schema migrations

Read before deciding: `src/build.c` (the payload of a built executable), `src/diag.c` (the file table),
`src/check_sqlite.c` and `src/sqlite_rt.c` (literal SQL, the
authorizer, the busy handler, the recording), `src/sqlite_vfs.c` (no clock), `src/query.c` (`vo impact`
from a diff), the `vo-postgres` package (`client.vo`, `exchange.vo`, `wire.vo`, `statement.vo`),
kvitter's `db/migrate.sh` and its 31 files.

## R1. Where the files are

- **Decision**: a directory `migrations/` beside the entry file (only there: no search of ancestor
  directories), holding one directory per set: `migrations/store/
  0001_initial.sql`. A set's name is letters, digits and `_`. A file's name is digits, `_`, a name of
  letters, digits and `_`, and `.sql`. Dot files are skipped (editors' swap files); every other entry in a
  set's directory is E0126, so `0003_x.SQL` or `README.md` is reported, not silently skipped.
- **Rationale**: Q1 chose named sets. Unlike `vo.effects`, no ancestor is searched: `migrations/` is a
  common directory name (other tools' migrations, and `tests/cases/` would hold one), and a program that
  picked up a stranger's directory would apply it to its database. kvitter (entry `src/api.vo`) keeps
  `src/migrations/kvitter/`.
- **Alternatives**: SQL in vo string constants (no `$$` bodies without escaping, no SQL editor support,
  the 64 KiB literal limits); files named in a manifest (one more file to keep in step).

## R2. The files are part of the program, not in the file table

- **Decision**: a new `src/migrations.c` keeps the program's sets (name; files: number, name, bytes). Under
  `vo check`, `run`, `test` and `build` it reads them from disk once the entry is known; `vo build` writes
  each as a new payload record kind 6 (path relative to `migrations/`, bytes), and a built executable
  takes them from there and never reads the disk. A migration file enters the diagnostics' file table
  (`file_add`) only when a diagnostic points into it. Limits: 1 MiB per file, 4,096 files and 64 MiB per
  program.
- **Rationale**: `file_table` is a fixed array of 264 slots (256 `.vo` files and 8 manifests) and a
  larger one breaks the 64 KiB static-buffer rule; a long-lived service may have hundreds of migrations.
  Registering only files with a diagnostic keeps positions (line, column, the editor's link) without a
  slot per file. A payload record of a new kind leaves executables built by 0.16.0 readable (they have
  none) and is refused by an older toolchain as damaged, which is the existing rule for any unknown kind.
- **Alternatives**: every file in the loader's list (the slot limit; every pass that walks the list would
  have to skip them).

## R3. How a program names a set

- **Decision**: `std.migrations` (new module): `migrations.named("store")` gives a `migrations.Set` (its
  name and files). The argument is a literal or a constant, checked by `vo check` (E0129 for a set that
  does not exist or an argument that is neither), as `sql(...)` is (E0324). Reading the files needs no
  effect: they are the program's own, like its source.
- **Rationale**: one checked place where a set name appears; `set` is a statement keyword, so the
  function is `named`.
- **Alternatives**: a string set name in every engine call (the postgres package could not have it
  checked: the checker sees only the package's own call with a parameter).

## R4. The operations live in each engine's module

- **Decision**: `std.sqlite` gets `migrate(db, set)`, `migrate_to(db, set, number)`,
  `migration_status(db, set)` and `take_over(db, set, number)`; the postgres package gets the same four
  names in `postgres.client`. The rules both share (parsing names, the hash, comparing a set with the rows,
  the error texts) are pure functions in `std.migrations`, so both engines behave the same by construction.
- **Rationale**: vo has no interfaces, and a database of each engine is its own type; the module that
  owns the database owns its operations, as `transaction` is in both today.
- **Alternatives**: one `migrations.up_to_date(db, ...)` over a record of functions (an interface written
  by hand for two users; rejected under Principle V).

## R5. Errors are text whose first word says the kind

- **Decision**: `result[list[str]]` (the names applied) with `err` texts that start with a kind:
  `changed: 0003_tags.sql was edited after it was applied`, `newer: the database has 0005_x.sql, which
  this program does not`, `failed: 0004_y.sql line 7: constraint: ...`, `busy: another process held the
  migration lock for 60000 ms`, `refused: store already has applied migrations`, and the engine's own
  errors as they are (`readonly: ...`, `connection: ...`).
- **Rationale**: the convention of `std.sqlite` and the postgres package ("every failure is an err whose
  first word says what kind it is"); `main` and tests fail with a `str`, so a typed error would need
  `map_err` at every call for no gain (tests compare the text).
- **Alternatives**: a `MigrationError` variant (E0412 at every `try` in `main`).

## R6. One algorithm for both engines, a transaction per file

- **Decision**: the up-to-date operation loops: begin a transaction holding the migration lock; create
  the bookkeeping table if missing; read the set's rows; compare (R10's rules: a changed hash or an
  unknown number stops it); if nothing is missing, or the target number is reached, commit and return the
  names applied; else run the next missing file and insert its row, commit, and loop. The status
  operation reads without a lock or a transaction and creates nothing (a missing table means every file
  is missing). The takeover inserts rows 1 to N, marked `taken_over`, in one transaction, and is refused
  when the set has rows.
- **Rationale**: the lock is taken again for each file, so callers starting together interleave safely:
  the one that gets the lock applies the next file, the others find its row and go on; nothing is applied
  twice, no caller waits for the whole run of another (SC-003). Re-reading the rows per file costs one
  query per file, nothing next to the file itself.
- **Alternatives**: one lock for the whole run (simpler to explain, but a crash mid-run and a slow file
  are the same to the waiters; no gain).

## R7. The lock

- **Decision**: SQLite: `BEGIN IMMEDIATE` (what `__sql_tx` already does for a writable database) takes the
  database's write lock; its wait is the connection's busy limit, today a fixed 5 s, which a new builtin
  `__sql_wait(id, ms)` sets per connection (the migration operations set 60 s and restore it). Postgres:
  `set local lock_timeout = '60s'; select pg_advisory_xact_lock(K)` inside each file's transaction, with
  K a fixed, documented 64-bit key, before the table is created (concurrent `create table if not exists`
  races in Postgres). A wait past the limit is `busy: ...`. The limit is a fixed 60 s; another limit per call
  is not built until a program needs it.
- **Rationale**: both are the database's own locks (spec assumption); the advisory key is per database,
  not per set, because two sets migrating at the same moment is rare and per-set keys need a hash of the
  name.
- **Alternatives**: a lock row in the bookkeeping table (a crash leaves it held).
- **Spec change**: FR-012's "settable per call" is dropped (YAGNI); the spec's edge case is updated.

## R8. Running a file

- **Decision**: SQLite: a new builtin `__sql_script(id, name, text)` prepares and steps each statement in
  turn (SQLite's tail pointer), with the authorizer refusing transaction and savepoint statements and the
  scanner's `'now'` and parameter rules applied to the whole text; an error is `line N: KIND: MESSAGE`,
  N from the failing statement's start plus SQLite's error offset. Postgres: a simple-query message (`Q`)
  carries the whole file (the package uses the extended protocol for everything today); the server's
  error position gives the line; before sending, the package's own scanner (`statement.vo`) refuses an
  unclosed quote, comment or `$$` body and a transaction statement.
- **Rationale**: kvitter's files are many statements with `$$` bodies and triggers; SQLite's own parser
  splits SQLite text correctly (trigger bodies included), and Postgres accepts many statements in one
  simple query inside an open transaction.
- **Alternatives**: splitting in vo and sending one statement at a time (a second SQL parser per engine to
  get triggers and `$$` right).
- **To verify in the implementation**: that Postgres's error position in a multi-statement simple query
  counts from the start of the whole text (else the line is reported from the statement's start).

## R9. The bookkeeping table

- **Decision**: `vo_migrations (set_name, number, name, sha256, how)` with key `(set_name, number)`;
  `how` is `run` or `taken_over`; Postgres adds `applied_at timestamptz not null default now()`. kvitter's
  `schema_migrations` is not touched.
- **Rationale**: SQLite in vo cannot read the clock (spec 026 research R6: the VFS refuses it), and
  writing a time from vo would need `clock` on every program that migrates (the spec says no new grant).
  The order of application is the numbers'. Postgres's time is the server's, recorded like any answer.
- **Spec change**: FR-009's "when it was applied" holds for Postgres only; the spec says so.

## R10. Checking

- **Decision**: for every set: E0126 (a name: set, file, other entry), E0127 (numbering: a repeat names
  both files, a gap names the missing number, numbers start at 1), E0128 (content: an empty file, over
  1 MiB, an unclosed quote, comment or `$$` body, a transaction statement, a `?` parameter), E0129 (a
  `named` argument). For a set named by a call of a `std.sqlite` migration operation whose argument is
  written `migrations.named(LITERAL)` (or a constant), `vo check` applies the whole set, in order, to a
  scratch in-memory database, and reports the first failure as E0323 at the statement's place in the
  file: syntax and schema errors alike (the set builds its own schema), the `'now'` rule included. The
  check of a set is done once however many calls name it. A Postgres set gets the rules common to all
  sets; its SQL is the server's to check.
- **Rationale**: running SQLite's own engine on the set catches what an agent gets wrong (a column added
  twice, an index on a table not yet made) before a deploy; it takes milliseconds for kvitter-sized sets.
  The transaction-statement rule for sets of unknown engine skips `end` (SQLite trigger bodies end with
  it).
- **Alternatives**: syntax only, statement by statement (misses schema errors, which are the common
  ones).

## R11. `vo impact`

- **Decision**: a diff entry under the program's `migrations/` directory is listed in its own roles:
  `migration added` (from `/dev/null`), `migration edited` and `migration removed` (a file the base had),
  the last two with the note that a database that applied the file refuses the new program; `--json`
  counts `migrations_added`, `migrations_edited`. Diff files outside the program stay `ignored`.
- **Rationale**: the review question is "does this change an applied migration?", answerable from the
  diff's headers alone.

## R12. Tests

- **Decision**: nothing is applied unless asked (Q2); the documented test opens `sqlite.open_memory()` and
  calls `try sqlite.migrate(db, migrations.named("store"))`. `migrate_to` serves tests of a migration
  itself.

## R13. Record and replay

- **Decision**: SQLite: `__sql_script` is one recorded `sql` event, op `script`, with the file's name and
  text in its identity, so a replay whose file changed stops with R0014 naming the call and file;
  `__sql_wait` changes nothing observable and is not recorded (a replayed connection ignores it).
  Postgres: the TCP recording already holds every message.

## R14. The postgres package

- **Decision**: `vo-postgres` 0.6.0 (needs vo 0.17.0 for `std.migrations`): `wire.simple_query`, an
  `exchange` round trip for it, the four operations in `client.vo`, tests against the scripted peer
  (`tests/postgres_server.py` learns the simple query and an advisory lock) and, outside its quick run, a
  group against a real server in a throwaway `postgres:17.12` container (SC-001 to SC-003, kvitter's
  files).
- **Rationale**: the package lives in its own repository (spec 049); the core provides the files and the
  shared rules.

## R15. Takeover recipes

- **Decision**: documented: kvitter moves `db/migrations/*.sql` to `src/migrations/kvitter/` (beside its entry, `src/api.vo`) unchanged and runs
  `take_over(db, set, 31)` once (a command of its own, or a check at start: no rows in the set and its
  `schema_migrations` has 31 rows); match-lobby, whose tables came from `create table if not exists`,
  takes over at start when its tables exist and its set has no rows. Both are tested (SC-002, SC-008).

## R16. The reference

- **Decision**: the reference is at 15,198 of 15,200 tokens: the migrations row (about 110 tokens) is paid
  for by shortening other rows, as spec 073 did; the guide page on databases carries the full text.
