# Feature Specification: vo-jobs, a package for background jobs

**Created**: 2026-12-30

**Status**: Implemented 2026-12-30 ([results](results.md))

**Input**: finding 15 of `docs/reports/feedback-std-sweep-2026-12-13.md`. kvitter has a job queue on PostgreSQL
(`src/jobs.vo`, 129 lines), and vorelay has one on SQLite (`src/jobs.vo` and `src/deliver.vo`). Both keep work that
must not be lost, retry it later and survive a restart.

The code lives in a repository of its own, `vo-jobs`, as `vo-postgres` does (spec 049). This spec is here because it may
show what std or packages lack. Nothing in volang changes unless it does.

How it serves Principle VI: it doesn't enter the core. It is a package, as the principle says for this case.

## Decisions for review

- **D1. The queue is a table in the program's own database**, and `jobs.add` runs in the caller's transaction. So the
  letter is sent only if the order was saved. This is why it isn't a queue service or a file of its own.
- **D2. One package, two modules**: `jobs.sqlite` and `jobs.postgres`, with the same names and rules. What doesn't touch
  the database (when to retry, what a job is) is shared. If a program that uses only SQLite must also fetch
  `vo-postgres`, they become two packages; the plan finds out first.
- **D3. At least once.** A job is claimed for a time (`lease_ms`) before it runs. If the process dies, the job is due
  again when that time has passed. So a job can run twice, and the documentation begins with that.
- **D4. A job is a kind, a payload and a due time**: `add(db, kind, payload, due_ms)`. The payload is text; the program
  uses `json.encode` and `from_json`, and gives one function that matches on the kind. No registry of handlers.
- **D5. Retries** wait `workers.backoff_ms`, with a given largest number of tries. After the last, the job is kept as
  `failed` with its last error, not deleted. (kvitter logs and deletes it today.) `failed`, `retry_failed` and
  `drop_failed` list and handle them. Jobs that succeed are deleted.
- **D6. The worker is a function the program starts**, in `serve_app_background` or a program of its own:
  `run(db, options, perform)`. It stops between jobs when `http.stopping()` turns true. On PostgreSQL it is woken by
  `LISTEN`; on SQLite it looks once a second.
- **D7. Tables come as migrations** for the program's own `std.migrations` set, so the package never changes a schema by
  itself.
- **D8. Out of scope:** priorities, schedules like cron, jobs that depend on others, and a web page. `add` with a due
  time covers "later"; a job that adds the next one covers "every night".

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Work is neither lost nor done too early (Priority: P1)

1. **Given** a transaction that adds a job and then fails, **then** the job never runs.
2. **Given** a transaction that commits, **then** the job runs, also if the server is restarted in between.
3. **Given** a process killed in the middle of a job, **when** the lease has passed, **then** another run does the job.
4. **Given** two workers and 1,000 jobs that all succeed within their lease, **then** each runs exactly once.

### User Story 2 - What fails is retried, then kept (Priority: P1)

1. **Given** a job that fails twice and then succeeds, **then** it runs three times, with the waits between them growing.
2. **Given** a job that fails every time, **then** it is listed as failed with its last error, and `retry_failed` makes
   it due again.

### User Story 3 - The operator can see the queue (Priority: P2)

1. **Given** a running worker, **then** metrics show the jobs waiting, the age of the oldest due one, and the runs that
   succeeded and failed for each kind.

### Edge Cases

- **A job that takes longer than its lease**: it may be run by another worker too. `run` should end each job before its
  lease does. `workers.with_deadline` runs the function in another process, which can't share an open database
  connection, so the plan decides between a connection of its own for each job and a longer lease set by the program.
- **A job that stops the program with a runtime error**: it counts as a try, so it can't run for ever.
- **A kind the program no longer knows**: `perform` gives an `err`, and the job ends as failed.
- **The database is away**: the worker waits and connects again.
- **SQLite with several writing processes**: adding waits its turn for the lock as other writes do.
- **Payloads**: they lie in the database as text. The documentation says not to put secrets there, or to seal them
  (spec 150).

## Requirements *(mandatory)*

- **FR-001**: D1 to D7, with the same tests run on both databases.
- **FR-002**: The tests kill real processes at each step between claiming and finishing a job.
- **FR-003**: Whatever the package has to work around in vo is written into this spec's results, as findings for std.
- **FR-004**: A README with a complete example, and the package named beside `vo-postgres` where the site lists packages.

## Success Criteria *(mandatory)*

- **SC-001**: In a copy of kvitter, `src/jobs.vo` is replaced by the package and its tests of jobs pass. Failed jobs that
  are now kept are the only difference.
- **SC-002**: In a copy of vorelay, the queue's claiming and retrying are replaced. What stays is its own table of
  deliveries and attempts. If that isn't possible without more code than before, the results say why.
- **SC-003**: In 1,000 random kills under load, no job is lost, on either database.
- **SC-004**: The worker handles at least 200 empty jobs a second on SQLite and on a local PostgreSQL.

## Assumptions

- One database is shared by all workers. Clocks: PostgreSQL's own; on SQLite the program's, which is one machine.
- The user creates the repository, and nothing is published before they say so.
