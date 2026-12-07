# Results: how long a connection waits for a locked database

- `tests/cases/sqlite/busy_limit`: 400 ms waits "a moment", 0 "at once", `-1` refused by parse_sql.
- `tests/cases/sqlite/busy_deadline`: a 30 s limit under `--timeout 1` ends at 1.0 s with R0009 (exit
  124). Before: the pragma replaced vo's handler and the run waited 30 s, then went on.
- `tests/cases/sqlite/busy_limit_check`: `1.5` and `600001` are E0323 at check time.
- `tests/cases/sqlite/locked` (the default 5 s) unchanged.
