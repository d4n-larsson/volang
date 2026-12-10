# Results: A test's sleep moves the clock of the workers it started

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-10

`src/rt_effects.c`: under a fixed clock, `rt_effects_start` maps one shared page (`map_shared_try`) the
first time, sets the total the owner slept to 0 and notes the owner (`sys_getpid`). `rt_sleep` adds to
the total in the owner and to the process's own counter elsewhere; `rt_now_ms` returns the counter plus
the total. Forked processes inherit the mapping, so workers, the processes their servers start and tasks
all read it. The total is written only by the owner, with relaxed atomics.

| Criterion | Result |
|---|---|
| SC-001 | `workers/clock_moves` (`run --clock-ms 1000`) and `workers/clock_moves_test` (`test`) failed first (the worker read 1001 after the program slept 5 s, and 1 in the test) and pass: 1000, 6001, 6000, 66002, 6001. |
| SC-002 | kvitter's "a token signs in until the password changes" sleeps 1100 ms in the test and gets 401 for the old token and 200 for a new one, against its real server on a real database. |
| SC-003 | The reference is at ~15199 tokens of 15200: its line on `--clock-ms` was rewritten, not lengthened. `make test` passes: 1658 golden cases, 315 steps, 94 scripts, `diff_engines` with 0 disagreements. |

Deviations: none. The spec's reasons for one owner, not one shared counter, held: no golden case of a
program with workers or tasks changed its output.
