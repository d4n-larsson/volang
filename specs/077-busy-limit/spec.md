# Feature Specification: How long a connection waits for a locked database

**Feature Branch**: `077-busy-limit`

**Created**: 2026-12-07

**Status**: Implemented (2026-12-07; not released)

**Input**: found building a webhook relay in vo: request workers and delivery workers (separate
processes) share one SQLite file. vo's busy handler retried every 10 ms for at most 5 s. A commit holds
the lock for a few milliseconds, so most of each 10 ms wait was idle, and under load some requests waited
past 5 s and answered 500. `pragma busy_timeout = 8000` "worked", but replaced vo's handler with
SQLite's own, which knows nothing of `--timeout`: a program run with `--timeout 1` waited 30 s.

## User Scenarios & Testing

### User Story 1 - Waiting for a lock (Priority: P1)

**Independent Test**: `tests/cases/sqlite/busy_limit` (a limit of 400 ms waits a moment, 0 not at all,
a negative limit is refused), `busy_deadline` (a 30 s limit under `--timeout 1` ends at 1 s with R0009),
`busy_limit_check` (`vo check` refuses a limit that is not whole milliseconds from 0 to 600000).

**Acceptance Scenarios**:

1. **Given** a connection, **When** another holds the lock, **Then** a statement retries after 1, 2, 4
   and 8 ms, then every 10 ms, until 5 s have passed, then gives `err("busy: ...")` (as before, sooner
   to take a lock just let go).
2. **Given** `pragma busy_timeout = MS` on a connection, **When** it waits, **Then** it waits up to MS
   ms (0: not at all); vo's handler stays in place.
3. **Given** `--timeout`, **When** a wait would pass the deadline, **Then** the run ends with R0009 at
   the statement, whatever the limit.
4. **Given** `pragma busy_timeout = X` where X is not a whole number from 0 to 600000, **When** it is
   checked or parsed, **Then** E0323 (or parse_sql's err) says what it takes.
5. **Given** a cached statement `pragma busy_timeout = MS`, **When** it runs again after another limit
   was set, **Then** it sets MS again.

## Requirements

- **FR-001**: vo's busy handler is the only one; `pragma busy_timeout` sets its limit per connection.
- **FR-002**: the handler's steps are 1, 2, 4, 8, then 10 ms; the default limit stays 5 s.
- **FR-003**: a wait never passes `--timeout`'s deadline; reaching it is R0009.
