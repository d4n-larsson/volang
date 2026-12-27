# Results: totals that follow their rows

## The search SC-004 asks for, 2026-12-27

**Decision: the spec waits. None of voke, kvitter, vopodium and voledger has a place that would use it.**

A text search for `fold`, `sum` and hand-kept totals, outside the files under `tests/`, found no total over
many rows in memory that change one at a time. The closest:

| Place | Why not |
|---|---|
| `voke/src/sched.vo:281`, the next command to finish | A minimum over the commands running at once, a handful; in the simulation that tests the scheduler |
| `voke/src/report.vo:282`, the command running longest | The same handful |
| `vopodium/src/stats.vo:116`, bets in all | The users were just read from SQLite for the same page: nothing is kept between requests |

These programs keep their rows in SQLite or PostgreSQL and aggregate there, where D9 already says `SUM` is the
right tool. None of them uses rooms with state, the case the spec had in mind.

**Start again when** a program keeps thousands of rows in memory, changes them one at a time and reads a total
after each change.
