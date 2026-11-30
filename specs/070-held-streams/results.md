# Results: Event streams the server holds

Built on `main` (working tree, not committed) on x86-64, 2026-11-30.

## What changed

| File | Change |
|---|---|
| `src/held.c` (new, 400 lines) | the table of held streams, publish, the epoll service, the once-a-second pass, the log record, the test registry |
| `src/serve.c` | `rt_serve_hold` (`__serve_hold`), the epoll descriptor in `sv_round`, the gauge's sum, streams closed at the stop |
| `src/serve_workers.c` | `TW_HOLD`, `TW_PUBLISH`, `TW_BACK_END`; the background slot with its restart and log record |
| `src/replay.c`, `src/vo.h` | events `serve_hold`, `serve_publish`, `background_output`; descriptions for kinds 34 to 38 |
| `src/check_expr.c`, `check_effects.c`, `rt_call.c`, `testrun.c`, `rt_log.c`, `task.c`, `workers.c`, `platform/*.h` | two builtin ids, four syscall numbers, the registry emptied per test, forked children close held descriptors |
| `std/sse.vo` | `HeldOptions`, `Subscription`, `subscribe`, `publish`, `subscribed`, `published` |
| `std/http.vo`, `std/web.vo` | `serve_workers_background`, `serve_app_background` |
| `tests/held.py` (new), `tests/cases/held/` (4 cases), `tests/cases/serve_workers_steps/held_stop/` | the feature's tests |
| docs | reference (3 rows, 15,168 of 15,200 tokens), guide page "Events", security, roadmap, changelog |

## Tests run

| Run | Result |
|---|---|
| `tests/held.py` (hold, publish, single, care, hostile, background, replay with 100 recordings) | 7 groups, 0 failures |
| `tests/held.py --quick` with the stress build, collector at every allocation | 7 groups, 0 failures |
| `tests/run.sh --stress 1 tests/cases/held` | 4 passed |
| `tests/held.py --quick`, the golden cases and the step case under qemu, ARM64 and RISC-V | 85 cases each, 0 failures |
| `make quick AREA=held,events,serve_workers` | passed |
| `make test` | 74 of 78 scripts passed. The 4 that failed: three shards of `steps.py` (6 cases whose recordings carry the program's fingerprint, which changes with `std/http.vo`; the expected files differ in that one field and were accepted) and `site_examples.py` (an unused import in the new guide example, removed). Each was run again alone and passes; the whole suite was not run a second time. |

The stress run found two unrooted strings (the test registry's topics, the name of a
`background_output` event); both are fixed.

## Success criteria

| | Status | Measured (`tests/held.py --group speed`, development machine) |
|---|---|---|
| SC-001 | met | 2 workers hold 1,000 streams; one publish reached all in 19 to 39 ms |
| SC-002 | met | an ordinary route: 25,100 requests/s with 1,000 idle streams, 24,600 with none (102%; median of 9 half-second runs each, one kept connection) |
| SC-003 | met | about 1 KiB of resident memory per idle stream |
| SC-004 | met | 4 handlers, 100 streams over 10 topics, 100,000 publishes (1,000,000 deliveries) in 3 s: each stream exactly its topic's events, per publisher in order |
| SC-005 | met | 90 readers got 10,000 events, the last within 1 s of the last publish; the 10 that never read were dropped and logged |
| SC-006 | met | stop with 1,000 held: 0.02 s (0.00 s with none) |
| SC-007 | met | group `background`, modes fail, return and crash: every request answered, one record per run, pauses 1, 2, 4 s |
| SC-008 | open | kvitter's move to `subscribe`, `publish` and a relaying background function is that repository's work |
| SC-009 | met | 100 recordings (serve_workers, serve, with a background function) replay to their run's output, compared as spec 028's concurrent recordings are (the same lines) |
| SC-010 | met | group `hostile`: 300 clients of six kinds; the server answers, holds none of them, gauge 0 |
| SC-011 | met | doc examples and site examples pass; the other architectures as above |

## Differences from the plan

- The background function is given by a builtin of its own, `__serve_background(f)`, called before
  `__serve_workers`: a builtin call passes three arguments.
- The descriptor limit is raised by the process that holds the first stream, not at listen: the
  workers, forked before, and the programs they start keep their limit.
- The test programs are in `tests/held.py`, as `tests/events.py` keeps its own.
- No example changed: `examples/live-status` streams a job's progress, which its handler computes
  (`serve_events`).

## Limits, as built

- 4,096 streams per server; a publish scans the table (`ponytail:` in `src/held.c`).
- Under `serve` held streams are serviced between requests only.
- A replay does not run the background function; its output is replayed.
- How much may wait for a client that does not read is 1 MiB beyond what the kernel's socket buffers
  take (about 2 MiB on the development machine), so such a client is dropped after about 3 MiB or 30 s.
- A handler that holds its own conversation (`serve_events`) and publishes while the server stops
  may read past its stop byte; the server sends it again.
