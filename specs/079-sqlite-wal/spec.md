# Feature Specification: SQLite in WAL mode

**Feature Branch**: `079-sqlite-wal`

**Created**: 2026-12-07

**Status**: Implemented (2026-12-07; not released)

**Input**: found building a webhook relay in vo: request workers (processes) accept events into SQLite,
delivery workers update the same file. In the rollback journal a writer's commit locks out readers and
the other writers for each fsync, so accepts queued behind each other (seconds at the 99th percentile,
an occasional 500), and the relay moved its delivery state to a second, unsynced database to get
throughput. Spec 026 left WAL out ("needs shared memory mapping between processes; the rollback journal
suffices"). In WAL mode readers never wait for the writer, and `synchronous=NORMAL` is safe against
corruption at one fsync per commit.

## User Scenarios & Testing

**Independent Test**: `tests/cases/sqlite/wal` (the mode, PATH-wal and PATH-shm while open, a reader
during a write sees the committed rows, a second writer waits its turn, the last close removes both
files); `tests/cases/sqlite/wal_tasks` (five processes on one database: four write, one reads; no
failure, every row lands); `tests/sqlite_scope.py` (WAL allowed, its files stay in the database's
directory, the two directory pragmas still refused).

**Acceptance Scenarios**:

1. **Given** a database opened for writing, **When** `pragma journal_mode = wal` runs, **Then** the answer
   is `wal` and the database keeps its log in PATH-wal and its index in PATH-shm.
2. **Given** WAL mode, **When** one connection (in this or another process) writes, **Then** others read
   the last committed state without waiting, and a second writer waits (busy handler) or gets `busy`.
3. **Given** WAL mode, **When** the last connection closes, **Then** the log is folded back into the
   database and both files are removed.
4. **Given** PATH-shm or PATH-wal outside the grant (they are always beside the database), **When** they
   are opened, **Then** R0010 names the file, as for a journal.
5. **Given** a crash, **When** the database is opened again, **Then** the first connection to open the
   index resets it (the dead man switch) and SQLite recovers from the log.
6. **Given** `open_readonly` on a WAL database, **When** the program (or the function on the call path)
   has `file.read` for its directory but not `file.write`, **Then** the log and the index are opened
   read-only: beside a writer that keeps the index it is mapped read-only; when no one keeps it, SQLite
   reads the log without it. Writing is `readonly: ...` as for any read-only connection.
