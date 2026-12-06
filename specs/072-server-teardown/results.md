# Results: teardown, cleanup when a server stops

Built on `main` (working tree) on x86-64, 2026-12-06.

## What changed

| File | Change |
|---|---|
| `std/http.vo` | `with_teardown`, `stopping`, `scripted_stopping` |
| `std/websocket.vo` | `Ending.stopping`; the delivery word `stopping` |
| `src/serve_workers.c` | the teardown in a worker (when the stop's teardown phase tells it) and in the background process (after each run of its function); `TW_READY`'s byte and `TW_TEARDOWN`; the stop byte to every worker and, with a teardown, to the background process instead of a kill; `stopping()`; the stop's windows (requests, end calls, teardowns) and cut-offs; `teardown_failed`; the counts; teardown blocks in recordings and in `sw_replay`; `drained` counts requests only |
| `src/serve.c` | the `stopped` record's new fields and level; `stopping()` in plain `serve` |
| `src/net.c` | a taken connection's wait that reads the stop byte tells the worker (`sw_stop_consumed`) |
| `src/held_ws.c`, `src/held.c` | the `stopping` end (`hw_stop_ending`), `hw_cut_ends`, `held_close_all` with the cleanup flag |
| `src/rt_effects.c` | the background function's sleep ends at the stop |
| `src/replay.c`, `src/vo.h`, `src/check_expr.c`, `src/check_effects.c`, `src/rt_call.c` | builtins 126 and 127; events 42 to 44 |
| `tests/teardown.py` (new), `tests/cases/teardown/` (5 cases), `tests/cases/serve_workers_steps/background_stop/`, `teardown_stop/` | the feature's tests |
| `tests/migrate_058.py`, `tests/doc_conformance.py`, `tests/held_ws.py` | `module_form` leaves a case name alone; doc examples may call a returned function; the chat program's `stopping` arm |
| `examples/match-lobby/` | `with_teardown(store.open_lobby, store.close_lobby)`, `Ending.stopping` (a table `interrupted`), the storage in a module `store`, `sim.py --stop-after`, the recording |
| docs | reference (15,199 of 15,200 tokens), guide pages "Operating" (Cleaning up) and "Events", roadmap, changelog, a pointer in spec 071 |

## Tests run

| Run | Result |
|---|---|
| `tests/teardown.py --quick` (workers, limits, held, background, record, replay, one, taken) | 8 groups, 52 cases, 0 failures |
| `tests/teardown.py` (full: 200 conversations, 50 replays of each program) | 0 failures |
| `tests/teardown.py --quick` on the stress build (collector at every allocation) | 0 failures (after the fix below) |
| `tests/run.sh --stress 1 tests/cases/teardown`; `tests/steps.py tests/cases/serve_workers_steps` | 5 and 17 passed |
| `make quick AREA=teardown,held_ws` | passed |
| ARM64 and RISC-V under qemu | the golden cases (5), the stop's step cases (4) and `tests/teardown.py --quick`: 0 failures on each |
| `make test` | golden, step and fmt cases, 80 of 81 scripts; the one that failed, `spec_identity.py`, compared the new `store.vo` with a build from before spec 064, which lacks `sqlite.row_as`: it now skips programs using a std item that build lacks, and passes. `make test` stops at a failed script, so its last two steps were run by hand: every example checks, tests and replays; `diff_engines.py` 1,000 programs, 0 disagreements |
| `tests/teardown.py --quick` on the stress build, after the review's fixes | 0 failures |

The stress build found one unrooted value: the background process read its setup's result after its
function had run, so on the stress build its teardown never ran.

A review of the code found, each fixed:

- `stopping()` answered false in a handler holding a taken WebSocket: `net.c` read the stop byte off
  the worker's pair to end the handler's wait and dropped it (group `taken`, which fails without the fix);
- a worker ran its teardown whenever its request pipe closed, also on a stop without the cleanup (a
  setup that failed, a signal before any worker was ready), with no limit and nothing reading the
  result; the teardown phase now tells each worker (a header of kind 2), and a pipe that just closes
  ends it as before;
- the flag that writes the held request blocks before the first teardown block was never reset, so a
  program serving twice could record its second stop's teardowns ahead of requests;
- the background process's one early-ending sleep could be used up by its teardown when its function
  returned without sleeping;
- a background process waiting to restart after a failed run was reported as `returned`; one ended at
  the limit now counts in `teardowns_cut_off`;
- `sim.py --stop-after` without `--pid` would have signalled its own process group.

`make test` also found `examples/match-lobby/src/lobby.vo` over 400 code lines once formatted: its
storage moved to a module `store` (tables, opening, closing, the stop's `interrupt`).

## Success criteria

| | Status | Measured (`tests/teardown.py --group timing`, development machine) |
|---|---|---|
| SC-001 | met | 8 workers, 16 requests in flight, 100 stops: every stop has 8 teardown lines, each after the last answered request |
| SC-002 | met | 2,000 held conversations, an end call that writes a line each: the stop took 0.12 s (cleanup 52 ms), 2,000 ends, none cut off |
| SC-003 | met | a background function sleeping 10 s returns when told: cleanup 0 to 2 ms after the signal (5 runs) |
| SC-004 | met | a teardown that never returns, `--drain 5`: the stop ended at the limit, both teardowns counted as cut off |
| SC-005 | met | without a teardown, against the published 0.14.0 binary: the same `stopped` record; median stop 4 ms on both (workers; 20 held conversations) |
| SC-006 | met | 50 recordings of a stop with a teardown and `stopping()`, and 50 with the stop's end calls, replay to their run's output and exit status |
| SC-007 | met | `examples/match-lobby`, 100 simulated players, SIGTERM 2 s in: `waiting` 0, `matches` 0, `interrupted` 50 (every match being played); `stopped` with 4 teardowns, 100 ends, cleanup 393 ms |
| SC-008 | met | doc examples and site examples pass; the suite on x86-64 as above; the feature's cases on ARM64 and RISC-V |

## Differences from the plan

- The stop byte ends one sleep of the background function, not every later one (a function that
  ignored `stopping()` spun until it was ended).
- `drained` counts requests only (deliveries had been counted since spec 071).
- The step case `teardown_stop` hides the `stopped` record (`--log-level warn`): `cleanup_ms` varies.
- No `teardown_none` step case: `shutdown` already pins a stop without a teardown.

## Limits, as built

- The cleanup share is a fixed third of `--drain`, at most 10 s; end calls get at most its first half
  (`ponytail:` in `src/serve_workers.c`).
- A replay runs one teardown (its own setup's), not one per recorded worker.
- A replay does not run the background function, so its teardown is not replayed (spec 070).
