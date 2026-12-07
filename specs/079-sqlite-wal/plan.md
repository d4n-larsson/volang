# Implementation Plan: SQLite in WAL mode

**Spec**: [spec.md](spec.md)

## Summary

- Makefile: no `SQLITE_OMIT_WAL`.
- `src/sqlite_vfs.c`: io methods version 2 with `xShmMap`, `xShmLock`, `xShmBarrier`, `xShmUnmap`, as
  SQLite's Unix VFS does them (os_unix.c), simpler because this VFS already locks with open-file-description
  locks (each connection its own lock holder, also inside one process, so os_unix.c's per-process
  bookkeeping is not needed). A main database keeps its name; NAME-shm is checked against both grants
  and opened with `rt_open_file` like any database file; each 32 KiB region is a MAP_SHARED mapping of it;
  the WAL locks are byte ranges from offset 120; the dead man switch (byte 128) is taken exclusive by the
  first opener, who empties a stale index, and then held shared. `__atomic_thread_fence` is the barrier.
  The last connection unlinks NAME-shm (SQLite asks for it).
- `src/sqlite_rt.c`: the authorizer no longer refuses `journal_mode = wal`.
- No new system call: `mmap`, `munmap`, `fcntl` and `ftruncate` were already in the platform layer.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | A standard SQLite pragma works; no vo API. | Pass |
| II. Machine-readable feedback | E0323's text lists two refused pragmas now; golden cases updated. | Pass |
| III. Determinism | Concurrency was already timing-dependent and recorded per call; a replay never reaches SQLite. | Pass |
| IV. Test-first | `sqlite/wal` failed with E0323 before. | Pass |
| V. Minimal surface | Reference unchanged; `std.sqlite`'s docs say how and what a reader needs. | Pass |
| VI. Backend services | Operate: request workers and background processes share one database without readers queuing behind commits. | Pass |
| Security (S1, S3) | NAME-shm and NAME-wal are checked against both grants and opened like the database; the mapping is of that file only; no new system call. `docs/security.md` updated. | Pass |
| Vendored code | Unmodified; one new upstream warning reviewed (`third_party/sqlite/VENDOR.md`). | Pass |
