# Implementation Plan: How long a connection waits for a locked database

**Spec**: [spec.md](spec.md)

## Summary

`src/sqlite_rt.c`: the authorizer catches `PRAGMA busy_timeout = N` (SQLITE_PRAGMA with an argument),
stores N in the connection's slot and answers SQLITE_IGNORE, which SQLite's pragma code treats as "do
nothing" (`sqlite3AuthCheck` → `goto pragma_out`); so SQLite never replaces the handler. Because the
authorizer runs at prepare time and statements are cached per connection, a cached busy_timeout pragma
is prepared again when it runs again (a bit per cache entry in the connection's slot), so the authorizer
sets its limit again. A field per cached statement was the first version: it grew the slot table, which
every collection scans as roots, by 33 KiB (CI's collector stress run of `run/oom_small` then ran past
its time limit twice). The handler gets the slot as its argument, measures the
wait from its first call, and sets `timed_out` at the deadline so `after_sqlite` raises R0009. A value
that is not a whole number 0..600000 is refused (E0323 at check time, parse_sql's err at run time).

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | No new API: the pragma every SQLite user knows does what it says, within vo's rules. | Pass |
| II. Machine-readable feedback | E0323's catalog text names the rule; a new message for it. | Pass |
| III. Determinism | Waiting changes only timing; outcomes (`busy` or not) were already timing-dependent and recorded. `--timeout` is now honored where the pragma used to escape it. | Pass |
| IV. Test-first | `busy_deadline` waited 30 s under `--timeout 1` before; `busy_limit_check` and the negative case passed silently before. | Pass |
| V. Minimal surface | Reference unchanged; `std.sqlite.open`'s doc states the wait and the pragma. | Pass |
| VI. Backend services | Operate: processes sharing a database take a freed lock within a millisecond or two instead of 10, and a service can choose how long a request may wait. | Pass |
