# Results

2026-12-30. The package is built as D1 to D8 say, in a folder of its own, `vo-jobs`, beside this repository.

SQLite users would have fetched vo-postgres too, so there are two packages in the one repository (D2), `#sqlite` and `#postgres`, both
with the module `jobs.queue`. That module is one text; a script writes the PostgreSQL form, and the tests check that it is up to date.

## Success criteria

| | Result |
|---|---|
| SC-001 | In a copy of kvitter, `src/jobs.vo` (129 lines) is gone; the other files grew by 3 lines and a migration of 26. All its 161 tests pass, before and after |
| SC-002 | In a copy of vorelay, claiming and retrying are the package's, with 55 lines less, and its 122 acceptance steps pass. **But it is much slower under load**, see below |
| SC-003 | 1,000 random kills with jobs being added, on each database: 10,000 jobs, none lost. 61 ran twice on SQLite, 37 on PostgreSQL |
| SC-004 | SQLite: 260 empty jobs a second one at a time, 737 with four at once. PostgreSQL: 332 and 592 |

FR-001: the same tests, `tests/jobs.py`, pass on both databases. FR-002: besides the random kills, one test for each step kills the
processes while the one on the other side is frozen: after the claim and before the start, during the job, and after the job
but before it is noted. The first two perform the job once, the last twice, as at least once means.

### What differs in kvitter's copy

- Failed jobs are kept, with their error.
- The second retry comes after 4 seconds, not 10: the wait doubles.
- The queue is driven by the loop that listens for the live streams, since that is kvitter's one background function.

### vorelay should keep its own queue

Its acceptance test's load step, 2,000 events to two subscribers each, on the same machine:

| | All 4,000 delivered after | Latency, median | 99th percentile |
|---|---|---|---|
| vorelay's own | 7.3 to 7.6 s | 47 ms | 1.1 s |
| with the package, 24 at once | 12.3 to 19.5 s | 5.5 to 7.9 s | 7.4 to 10.9 s |

Looking at the queue more often (1 or 5 ms in place of 25) did not help, and fewer at once made it slower. The likely reason, which was
not measured by itself: vorelay keeps what it has claimed in memory and notes a whole round of attempts in one write. With the
package each round is a write to claim and one to note, and each attempt writes its own delivery besides, while the
requests write too. SQLite lets one of them write at a time. The README says that work this fast belongs in a table of its own.

## Findings for std (FR-003)

1. **Fixed here: a stop killed workers that had asked `http.stopping()`.** When every process of the program gets the signal, as with
   systemd's default and Ctrl-C, the program's own SIGTERM came as a worker's second one, which ends it. In `src/serve.c`;
   `tests/workers.py` has the test, which the old build fails.
2. **A worker can't start workers** (R0007). So a queue can't run in a worker. kvitter's did, which is why the package has `start`, `step`
   and `stop` besides `run`.
3. **A worker can't finish a wait that is under way when the stop comes**: `time.sleep` and reads end at once. A job is then a failed
   attempt and is tried again. A way to say "until I am done" would save it.
4. **`workers.worker_error_text` gives the whole trace, with values.** The package keeps only its first line, since a payload may be secret.
5. **vo-postgres closes a connection that listens but does not read after 1,000 notifications.** The package listens only while it has
   nothing to do. kvitter's own jobs worker has this problem during a long job.
6. **A type takes one effect argument, and a type can't be given another name.** So a queue over "a database" can't be written once for
   both clients, and one `queue.vo` is made from the other.

## Choices the spec left open

- **A job that takes longer than its lease is ended**, and that is a failed attempt. Otherwise it would run beside its own retry.
- **Every running job has a process and a connection of its own**, so a runtime error or a hang stays in that job.
- **The defaults**: a lease of 60 seconds, 10 attempts, waits from 2 seconds to an hour, one job at a time.
- **An error is kept without NULs and up to 2,000 characters.** PostgreSQL refuses a NUL, and the failure could then never be noted.
- **Metrics**: `queue_metrics()`, for `metrics.metrics_text`.

## Published

2026-12-30, by the user's word: <https://github.com/d4n-larsson/vo-jobs>, version 0.1.0. Both packages were added from there to
empty programs with the commands in its README, and `#postgres` brings vo-postgres along. The site names it in the PostgreSQL
guide, and `README.md` beside vo-postgres (FR-004).
