# Results: SQLite in WAL mode

- `tests/cases/sqlite/wal`: `journal mode: wal`; PATH-wal and PATH-shm while open; a reader during a
  write sees 1 row, a second writer is busy, after the commit the reader sees 2; the last close leaves
  only the database.
- `tests/cases/sqlite/wal_tasks`: five processes, four writing 50 rows each and one reading 50 times:
  no failure, 200 rows, 0.6 s.
- `tests/sqlite_scope.py`: 36 cases; WAL allowed, nothing outside `data/` changes, the directory pragmas
  still refused.
- Eight processes inserting 300 rows each into one file, each insert its own transaction: rollback
  journal 24.3 s with 15 inserts failing busy after 5 s; WAL 8.5 s, none failing.
- `tests/cases/sqlite_steps/wal_readonly`: a program with only `file.read` reads three rows a writer
  left in the log (no one keeps the index: SQLITE_READONLY_CANTINIT, the log read directly) and cannot
  write; a task whose function may only read reads beside a writer that keeps the index (mapped
  read-only) and sees each new row. Before the read-only fallback (a first version of this spec): R0010
  naming PATH-wal.
- Instrumented build (ASan, UBSan): both cases clean.
