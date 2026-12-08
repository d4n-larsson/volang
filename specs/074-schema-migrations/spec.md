# Feature Specification: Schema migrations

**Feature Branch**: `074-schema-migrations`

**Created**: 2026-12-07

**Status**: Implemented ([results](results.md))

**Input**: User description: "Schema migrations. Today (vo 0.16.0) a program's tables change by hand or
by a script outside the program. kvitter, the largest vo program, keeps 31 SQL files in db/migrations/
and applies them with a shell loop over psql: a schema_migrations table, each file once, in name order,
each in one transaction together with its row; a file once applied is never edited, a change is a new
file; some files hold many statements, functions with $$ bodies and triggers. The match-lobby example
creates its tables with `create table if not exists`, which never changes a table that exists. None of
this is checked by vo check, seen by vo impact or the effects record, applied in vo test (tests build
their schema by hand in open_memory, or not at all), or recorded and replayed. Add migrations for
std.sqlite and the postgres package alike: a program keeps numbered SQL files with it; vo check checks
them (the numbering: no gaps, no duplicates; for SQLite each statement's syntax, as sql("...") is
checked); vo build carries them in the executable so a deployed program needs no files beside it; the
program brings a database up to date with one call (at start, in setup, or in a command of its own):
each file not yet applied, in order, in its own transaction with a row in a table vo keeps (its number,
name, content hash and when), and says what it applied; a file already applied whose content has changed
stops it (naming the file), and so does a database that has a file the program does not (a newer program
applied it); several processes or instances starting together apply each file once (a lock in the
database); a check-only call says whether the database is up to date without changing it (for readiness
and deploy scripts); vo test applies the files to each fresh database a test opens, so tests run on the
real schema; record and replay keep what was applied; the effects are the database's own (no new grant).
Existing programs that never call it behave as today; kvitter's table of applied files can be taken over.
Out of scope: down migrations and rollback, generating migrations from a schema difference, an ORM or
schema description language, data migrations written in vo (SQL only), moving between engines, online
schema changes without locks, migrations for databases other than SQLite and Postgres."

Background: the roadmap (2026-12-07) names schema migrations next. Specs 070 to 073 finished what a live
service keeps in memory; what every service with a database still does outside vo is change its tables.

What kvitter does today, and what it shows a migration tool must do:
- 31 files, `0001_initial.sql` to `0031_...sql`, 454 lines, applied by `db/migrate.sh` as the database's
  superuser before the program starts. A file is many statements: tables, indexes, functions in
  PL/pgSQL with `$$` bodies, triggers that call `pg_notify`.
- Each file runs once, in name order, in one transaction with its row in `schema_migrations (name,
  applied_at)`. The rule "a file applied is never edited" is a comment in the script, kept by discipline.
- The program does not know which schema it needs. A deploy that forgets the script starts a program
  against old tables, and the failure shows up as a query error on the first request that touches them.

What match-lobby does: `create table if not exists` at start. That is correct exactly once; the first
change to a column needs a migration the program has no way to write.

What the tests do: every test that touches a database writes its schema again, by hand, in an in-memory
database. The schema the tests run on and the one production runs on are two texts that can drift.

What this spec must keep:
- **Every existing program** compiles and behaves as before; a program that never asks for migrations
  sees no new table, no new check and no change in its output.
- **Principle III**: a recording of a run that applied migrations replays to the same output and exit
  status offline.
- **Principle II**: migrations need no new grant. Changing a database's schema is something the program
  can already do with the effects its database was opened with; this spec gives that an order.
- **Principle VI**: it is for the backend service that owns its database.

## User Scenarios & Testing *(mandatory)*

Personas: the **author** (an AI coding agent or a developer writing a vo service), the **reviewer** (a
human reading the change), the **operator** (who deploys and runs it).

### User Story 1 - A program brings its database up to date (Priority: P1)

The author keeps the schema as numbered SQL files with the program and has the program apply the missing
ones itself, so a deploy is "start the new program", with nothing to run beforehand and nothing to forget.

**Why this priority**: it is the feature. Everything else (checks, tests, takeover) makes this one call
safe to rely on.

**Independent Test**: a program with three migration files and a SQLite database file; the first start
applies all three and reports them; the second applies none; a fourth file added and the program started
again applies only the fourth. The same against Postgres with the postgres package.

**Acceptance Scenarios**:

1. **Given** a program with a set `store` of migration files 1 to 3 and an empty database, **When** it
   calls the up-to-date operation for `store`, **Then** files 1, 2 and 3 are applied in that order, each in its own
   transaction, each noted with its number, name, content hash and time, and the call returns the three
   names.
2. **Given** the same database, **When** the program starts again, **Then** nothing is applied and the
   call returns an empty list.
3. **Given** a file whose second statement fails, **When** it is applied, **Then** none of that file's
   statements stay (its transaction is rolled back), the files before it stay applied, nothing after it
   is tried, and the error names the file, the statement's line in it and the database's message.
4. **Given** a file applied earlier whose text has since been edited, **When** the program calls the
   up-to-date operation, **Then** nothing is applied and the error names the file and says it changed
   after it was applied.
5. **Given** a database on which a newer program applied file 5, **When** a program with files 1 to 4
   calls the up-to-date operation, **Then** nothing is applied and the error says the database is newer
   than the program, naming file 5.
6. **Given** the program built with `vo build` and copied alone to another machine, **When** it starts,
   **Then** it applies its migrations from the executable, with no files beside it.
7. **Given** four server workers and two instances starting at the same moment against one empty
   Postgres database, **When** each calls the up-to-date operation, **Then** each file is applied exactly
   once, the others wait and then see it applied, and every call succeeds.

---

### User Story 2 - Mistakes are found before the program runs (Priority: P1)

The author (often an agent) adds a migration and gets the mistake from `vo check`, the way it gets a type
error, instead of from a failed deploy.

**Why this priority**: an agent that writes migrations will write the duplicate number, the gap and the
typo; a migration that fails in production fails during a deploy, the worst place.

**Independent Test**: one program, one broken migration directory per mistake; `vo check` reports each
with a code, the file and a fix where one exists, and passes once the directory is right.

**Acceptance Scenarios**:

1. **Given** two files numbered 7, **When** `vo check` runs, **Then** it reports both by name with one
   error.
2. **Given** files 1, 2 and 4, **When** `vo check` runs, **Then** it reports that 3 is missing.
3. **Given** a file whose name does not follow the numbering rule, **When** `vo check` runs, **Then** it
   reports the file and the expected form.
4. **Given** a SQLite migration with a syntax error in its third statement, **When** `vo check` runs,
   **Then** it reports the file and the statement's line with SQLite's message, as for `sql("...")`.
5. **Given** a change that edits or removes a migration file that existed in the base revision, **When**
   `vo impact` compares the two revisions, **Then** it reports the file as an edited migration, which a
   database that applied it will refuse; a file added after the last one is reported as a new migration.

---

### User Story 3 - Tests run on the real schema (Priority: P1)

A test that touches the database gets the same schema as production, built by the same files, so the
tests check the program against the tables it will really meet.

**Why this priority**: today the schema is written twice (files for production, by hand in tests) and
the two drift; that is the gap that lets a passing suite ship a program whose queries fail.

**Independent Test**: a program whose migrations add a column in file 2; a test that inserts into that
column passes; removing file 2 makes `vo test` fail on that test with the database's message.

**Acceptance Scenarios**:

1. **Given** a program with migrations and a test that opens a fresh in-memory SQLite database,
   **When** the test runs, **Then** one line in the test, the same up-to-date call `main` makes, on the
   database it opened, gives it the schema the program's migrations build; a test that does not make the
   call gets an empty database, as today.
2. **Given** the same test run twice, **When** it runs, **Then** each run starts from a database with all
   migrations applied and nothing else.
3. **Given** a migration that fails, **When** `vo test` runs, **Then** each test that needs the schema
   fails with the file, the statement's line and the message, and the other tests run.
4. **Given** a test that checks a migration itself (data present before file 5, the program's view after),
   **When** it asks to bring a database up to a given number only, **Then** files up to that number are
   applied, and the rest when it asks again.

---

### User Story 4 - The operator checks without changing anything (Priority: P2)

The operator, a deploy script or a readiness probe asks whether a database is up to date for this
program, and what is missing, without applying anything.

**Why this priority**: some deploys apply migrations in a separate step, with a separate role, before the
new program takes traffic; they need the same rules without the change.

**Independent Test**: against databases with all, some and changed migrations, the check-only operation
returns up to date, the list of missing files, and the changed file, and the database's tables are
unchanged afterwards.

**Acceptance Scenarios**:

1. **Given** an up-to-date database, **When** the check runs, **Then** it reports up to date and changes
   nothing.
2. **Given** a database missing files 4 and 5, **When** the check runs, **Then** it reports those two by
   name and changes nothing.
3. **Given** a database with a changed or unknown file, **When** the check runs, **Then** it reports the
   same error the up-to-date operation would, and changes nothing.
4. **Given** a database that has never had migrations, **When** the check runs, **Then** it reports every
   file as missing and creates no table.

---

### User Story 5 - An existing database is taken over (Priority: P2)

A service whose tables exist already (made by hand, by `create table if not exists`, or by a script like
kvitter's) moves to vo's migrations without running its old files again.

**Why this priority**: the two programs that need this most (kvitter, match-lobby) both have databases
that exist; without a takeover the feature is only for new services.

**Independent Test**: a copy of kvitter's database with its 31 rows in `schema_migrations`; after the
takeover, the up-to-date operation applies nothing, and a new file 32 is applied once.

**Acceptance Scenarios**:

1. **Given** a database with no vo bookkeeping and a program with files 1 to 31, **When** the author takes
   it over up to file 31, **Then** files 1 to 31 are noted as applied (with their current hashes and a
   mark that they were taken over, not run) and nothing is run.
2. **Given** a database that already has vo's bookkeeping, **When** a takeover is asked, **Then** it is
   refused and nothing changes.
3. **Given** a takeover up to 31 on a database whose tables do not match files 1 to 31, **When** later
   files run, **Then** their failures are reported as in story 1; the takeover trusts the operator and
   says so in its documentation.

---

### User Story 6 - Record and replay (Priority: P2)

A recording of a run that applied migrations replays offline to the same output, as every other database
call does.

**Why this priority**: Principle III; a program that migrates at start would otherwise be one that cannot
be replayed at all.

**Independent Test**: record a run against Postgres that applies two files and serves a request; replay
it with the network off; the output and exit status match.

**Acceptance Scenarios**:

1. **Given** a recorded run that applied files, **When** it is replayed, **Then** the same files are
   reported applied and the run's output and exit status match, with no database.
2. **Given** a replay of a program whose migration files changed after the recording, **When** it is
   replayed, **Then** it stops with the replay mismatch error naming the first file that differs.

---

### Edge Cases

- **A set with no files**: the up-to-date operation applies nothing and creates vo's
  bookkeeping table (so the next program's files are noted from 1).
- **A statement that cannot run in a transaction** (Postgres `create index concurrently`, `vacuum`): the
  file fails with the database's message; such statements are out of scope.
- **A file that commits or rolls back itself** (`begin`, `commit` in the text): refused by `vo check` for
  SQLite and by the operation for Postgres before anything of that file runs, naming the statement.
- **An empty file**: an error in `vo check` (a migration with nothing to do is a mistake).
- **A process killed in the middle of a file**: the database's transaction is rolled back; the next start
  applies the file again from its start.
- **The lock waits too long** (another instance is applying a slow migration): the call waits up to a
  limit, then fails naming the lock, without applying anything.
- **A read-only database** (`sqlite.open_readonly`): the up-to-date operation fails with the database's
  read-only error when there is something to apply, and succeeds when there is nothing; the check works.
- **Line endings and a final newline**: the content hash is over the file's bytes exactly as kept with the
  program; a file re-saved with other line endings is a changed file (the check says so).
- **Two programs sharing one database**: each set's rows are its own, so two programs (or one program's
  two sets) may share a database only with different set names; the same set name with different files
  is refused as an unknown or changed file, which is the intended answer.
- **A migration file name in a language other than ASCII**: the numbering rule allows letters, digits and
  `_` after the number; anything else is a `vo check` error.
- **Very large files** (a data load of many MiB): allowed up to a size limit per file, which `vo check`
  enforces so that a program's executable does not carry data by accident.

## Requirements *(mandatory)*

### Functional Requirements

**The files**

- **FR-001**: A program MAY keep migration files in named sets: a directory `migrations/` beside its entry
  file, holding one directory per set (a set's name: letters, digits and
  `_`). A file's name is a number, `_`, and a name of letters, digits and `_`, with
  the extension `.sql` (kvitter's `0001_initial.sql` is valid as it is). Numbers start at 1 and increase
  by 1 with no gaps or repeats; leading zeros are allowed and ignored.
- **FR-002**: A program MAY have several sets, one per database it owns (a Postgres store and a SQLite
  cache, say). Each set is numbered, checked, applied and recorded on its own; every operation names its
  set, and a set name that does not exist is a `vo check` error when the name is written in the call and
  a run-time error otherwise. A set is used with one engine; the plan decides how `vo check` learns which
  (from the calls that name it, or from the set).
- **FR-003**: The migration files are part of the program: `vo check`, `vo test`, `vo run` and `vo build`
  read them as they read its source, and an executable made by `vo build` carries them and uses its own
  copy. Reading them needs no effect and no grant.
- **FR-004**: A file holds one or more statements of the database's SQL, including statements with quoted
  bodies (Postgres `$$ ... $$`, SQLite triggers with `begin ... end`), and comments. A file has a size
  limit (the plan sets it; at least 1 MiB).

**Checking**

- **FR-005**: `vo check` MUST report, each with an error code, a catalog entry, the file and, where one
  exists, a fix: a repeated number, a missing number, a malformed name, an empty file, a file over the
  size limit, and a file that begins or ends a transaction itself.
- **FR-006**: For a migration set used with SQLite, `vo check` MUST check each statement's syntax as it
  checks `sql("...")`, reporting the file and the statement's line. A set used with Postgres is checked
  for the rules of FR-005 and that its statements are complete (quotes, `$$` bodies and comments closed);
  its SQL is checked by the database when the file runs.
- **FR-007**: `vo impact` MUST report a migration file that a change edits or removes, compared with the
  base revision, as an edited migration, separately from added ones; `--json` gives the same.

**Applying**

- **FR-008**: The program MUST be able to bring a database up to date with one call, for a `std.sqlite`
  database and for a `postgres` package database, needing only that database's effects. The call applies
  every file not yet applied, in number order, each in its own transaction together with its row in the
  bookkeeping table, and returns the names of the files it applied, in order.
- **FR-009**: The bookkeeping table MUST hold, per applied file, its set's name, its number, name, the SHA-256 of its
  content and whether it was run or taken over; for Postgres also when it was applied (the server's
  time). A SQLite database in vo cannot read the clock (spec 026), so its rows hold no time; the numbers
  give the order (research R9). Its name is fixed and documented,
  chosen not to clash with kvitter's `schema_migrations`.
- **FR-010**: Before applying anything the call MUST compare the database's rows with the program's files
  and stop, applying nothing, when a file applied has another hash now (naming it) or when the database
  has a number the program does not (naming the highest such file and saying the database is newer).
- **FR-011**: A file that fails MUST leave nothing of itself in the database, leave earlier files applied,
  stop the call, and give an error naming the file, the line of the statement that failed and the
  database's message.
- **FR-012**: Calls from several processes or instances at once on one database MUST apply each file
  exactly once: one call holds a lock in the database while it compares and applies, the others wait for
  it (up to 60 s) and then find the files applied.
- **FR-013**: The call MAY be asked to stop after a given number (apply up to N), for tests and for
  operators who apply in steps.
- **FR-014**: A check-only call MUST report, with the same comparison as FR-010, whether the database is
  up to date, the files missing, or the error the up-to-date call would give, and MUST change nothing in
  the database (no table created, no lock left).

**Takeover**

- **FR-015**: The program MUST be able to take over a database that has no bookkeeping table, up to a
  given number: files 1 to N are noted as applied, marked as taken over, without running them. On a
  database that has the table, a takeover is refused and changes nothing.

**Tests, record and replay**

- **FR-016**: In `vo test`, a test that needs the program's schema MUST get it on a fresh in-memory
  SQLite database with one line: the same up-to-date call `main` makes, naming the set. Nothing is
  applied to a database a test opens unless the test asks; every test opens its own.
- **FR-017**: The calls of FR-008, FR-013, FR-014 and FR-015 MUST be recorded and replayed as the
  database's other calls are (spec 026 for SQLite, the TCP recording for Postgres); a replay whose
  migration files differ from the recording's stops with the replay mismatch error.
- **FR-018**: The documentation (reference, the guide page on databases, `vo doc`) MUST show the files,
  the one call in `main`, the check, the takeover and a test, with examples that run in the suite.

**Compatibility**

- **FR-019**: A program with no migration directory MUST behave as before: no table created, no check
  added, the same output for every existing case.
- **FR-020**: `examples/match-lobby` MUST replace its `create table if not exists` with migrations, and a
  takeover recipe for a database like kvitter's MUST be documented and tested against a copy of its
  schema.

### Key Entities

- **Migration file**: a numbered SQL file kept with the program; its number, name, content and hash.
- **Migration set**: a named directory of the program's files for one database, in number order; part
  of the program as its source is. A program has zero or more.
- **Bookkeeping table**: in each database, one row per applied file: the set's name, number, name, hash,
  applied time, run or taken over.
- **Up-to-date call / check-only call / takeover**: the three operations on a database and a set.
- **Migration error**: changed file, unknown (newer) file, failed file with line and message, lock
  timeout, refused takeover.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: kvitter's 31 files (454 lines, functions and triggers included) apply to an empty Postgres
  database through the up-to-date call with the same resulting schema (tables, columns, indexes,
  functions, triggers) as `db/migrate.sh` produces, compared by the database's own schema dump.
- **SC-002**: A copy of kvitter's existing database is taken over up to 31; the next up-to-date call
  applies nothing; a 32nd file is then applied once.
- **SC-003**: 8 processes calling the up-to-date operation at the same moment against one database
  (SQLite file and Postgres alike), over 50 repetitions, apply each file exactly once, and every call
  succeeds.
- **SC-004**: On an up-to-date database the up-to-date call and the check take under 50 ms each on the
  development machine (a program pays for it at every start).
- **SC-005**: Each mistake of story 2 (repeat, gap, malformed name, empty file, transaction statement,
  SQLite syntax) is reported by `vo check` with its code and file; an agent given only the report fixes it
  in one edit in the cases with a fix.
- **SC-006**: A program whose tests use the program's schema through FR-016 has no table written in test
  code; removing a migration that a test needs makes that test fail with the file and message.
- **SC-007**: 20 recordings of runs that applied, skipped, refused and failed migrations replay offline to
  their run's output and exit status.
- **SC-008**: `examples/match-lobby` runs on migrations, its tests and recording pass offline, and an
  existing match-lobby database made by the old `create table if not exists` is taken over and kept.
- **SC-009**: Every doc example passes; the full suite passes on x86-64 and the feature's cases on ARM64
  and RISC-V; programs without migrations behave as before.

## Assumptions

Decided with the user on 2026-12-07: a program has named migration sets, one per database it owns, and
every operation names its set (Q1); a test gets the schema by making the same call as `main`, nothing is
applied to a test's database unasked (Q2).

- **Up, never down**: a mistake in an applied file is fixed by a new file, as kvitter already does;
  rollback files double what must be reviewed and are rarely run before they are needed.
- **SQL only**: a change that needs program logic (re-hashing a column, splitting a field) is done by the
  program after the migration, or by SQL; migrations written in vo are out of scope.
- **One engine per set**: a set is written for SQLite or for Postgres; the same file for both is not a
  goal.
- **The lock is the database's own**: SQLite's write lock for a file database, an advisory lock for
  Postgres; no lock service outside the database.
- **The program applies, by default, in `main` before serving**; doing it in a worker's setup is allowed
  (the lock makes it safe) but documented as the slower place.
- **Postgres support lives in the `postgres` package** (its own repository, `vo-postgres`); the core gives
  the files to the program and the rules (numbering, hashing, comparison) shared by both engines, so the
  two behave the same.
- **Names are chosen in the plan**: the directory's name, the module and functions, the bookkeeping table,
  the error codes and the records.
- Out of scope: down migrations and rollback, generating migrations from a schema difference, an ORM or a
  schema language, data migrations in vo, moving between engines, online schema changes, statements that
  cannot run in a transaction, databases other than SQLite and Postgres, a set used with both engines.
