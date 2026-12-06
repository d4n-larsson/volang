# Implementation Plan: Teardown, cleanup when a server stops

**Branch**: `072-server-teardown` (work on `main`, as for the specs before) | **Date**: 2026-12-06 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/072-server-teardown/spec.md`

## Summary

Today a worker exits when its request pipe closes at the stop, the background process is killed, and
held conversations are freed without an end call. This plan adds an orderly end for each of them,
turned on by one wrapper around the setup.

- **Give** (story 1): `http.with_teardown(setup, teardown)` returns a setup; when it succeeds in a
  process, it registers `teardown(state)` there (`__serve_teardown`). Every serve form keeps its
  signature (R1). A worker's ready message says it has one; the server then applies the stop's cleanup
  (R3).
- **Run** (story 1): at the stop, a worker whose pipe closes runs its teardown inside the recovery point,
  reports `TW_TEARDOWN` and exits; the background process runs it when its function's run ended (R2,
  R7).
- **End** (story 2): with a teardown, the stop ends each held conversation with the new reason
  `stopping` (close 1001, socket closed, waiting messages dropped, end item queued); the end items are
  delivered as other deliveries; `Ending` gains `stopping` (R5).
- **Tell** (story 3): the stop byte goes to every worker and, with a teardown, to the background process
  instead of a kill; `http.stopping()` reads it; the background process's sleep ends on it (R6).
- **Bound** (all): `--drain` bounds the whole stop; with a teardown its last third (at most 10 s) is the
  cleanup share: requests until `D − S`, end calls until `D − S/2`, teardowns until `D` (R4).
- **Report, test, record** (stories 4, 5): `teardown_failed`, new fields on `stopped` only with a
  teardown (R7); `scripted_stopping` for tests (R8); events 42 to 44, teardown blocks replayed like
  setup blocks (R9).

| Part | File | What |
|---|---|---|
| Workers and the stop | `src/serve_workers.c` (about 220 lines) | the teardown at end of file in `worker_run`; `TW_READY`'s byte, `TW_TEARDOWN`; the stop byte to all; the windows and cut-offs of R4; the background process told and waited for, its teardown; counts; teardown blocks in recordings and in `sw_replay` |
| Record and plain serve | `src/serve.c` | `sv_stopped`'s new fields and level; `stopping()` in plain `serve` |
| Conversations | `src/held_ws.c`, `src/held.c` | the `stopping` end; `held_close_all` with the cleanup flag |
| Sleep | `src/rt_effects.c` | poll the pair in the background process of a server with a teardown |
| Builtins | `src/vo.h`, `src/check_expr.c`, `src/check_effects.c`, `src/rt_call.c` | `__serve_teardown`, `__serve_stopping` (126, 127) |
| Recording | `src/replay.c`, `src/vo.h` | events 42 to 44 |
| Tests' flag | `src/testrun.c` | `scripted_stopping`, reset per test |
| Library | `std/http.vo` (3 functions), `std/websocket.vo` (`Ending.stopping`, `ending_of`) | [contracts/teardown.md](contracts/teardown.md) |
| Docs | `docs/reference.md` (R12, within the budget), `site/docs/guide/operating.md` ("Stopping": the teardown, the share, the record), `site/docs/guide/events.md` (the stop's end, the background function's loop), `docs/roadmap.md`, `CHANGELOG.md` (the `Ending` break under "What may stop or change a program written for 0.14.0") | FR-015 |
| Tests | `tests/teardown.py` (new, `--quick` in `make test`; its programs inside it), `tests/cases/teardown/` (golden), step cases under `tests/cases/serve_workers_steps/` for the stop with a teardown, the chat program in `tests/held_ws.py` gains the `stopping` arm | [quickstart.md](quickstart.md) |
| Example | `examples/match-lobby/` | SC-007: teardown, `Ending.stopping`, an `interrupted` table, `sim.py --stop-after` |

## Technical Context

**Language/Version**: C (C11, freestanding, no libc) and vo.

**Primary Dependencies**: none new.

**Storage**: none (the example's SQLite table only).

**Testing**: golden cases for the library under `vo test` (the wrapper, `stopping`, the stop's end in a
message function, E0401 on a 0.14.0 `match`); `tests/teardown.py` drives real servers through stops
(signals, timings, counts, files the teardowns write, records, replays); step cases for exact stop
output; `make quick AREA=teardown` between edits, `make test` once per change, the interval-1 stress
run and the stress build for the C changes; the gate only when asked.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64.

**Project Type**: compiler toolchain with its standard library.

**Performance Goals**: SC-002 (2,000 end calls that each update a row, the stop within 5 s), SC-003
(a sleeping background function returns within 100 ms of the signal), SC-005 (a server without a
teardown stops within 50 ms of today's time, record unchanged).

**Constraints**: the stop never exceeds `--drain` (plus the process exits); without a teardown, output,
records and timing as today (existing step cases unchanged); no static buffer over 64 KiB; reference
≤ 15,200 tokens; the one accepted break is `Ending.stopping` (E0401 with its fix).

**Scale/Scope**: about 350 lines of C (workers and the stop 220, the rest 130), 40 lines of vo in the
library, about 800 lines of Python and vo tests, the example's change.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One wrapper an agent writes where it already writes the setup; the teardown is a plain function with the setup's result; the background function's loop is `while not http.stopping()`. One rule to learn: give a teardown and the stop cleans up; give none and nothing changes. | Pass |
| II. Machine-readable feedback | `teardown_failed` and the `stopped` fields are fixed JSON; the `Ending` break is E0401 with a machine-applicable fix; no new diagnostic code; three recording events (additions, schema version unchanged). | Pass |
| III. Determinism | `stopping()` is an input, recorded and replayed; teardowns and end calls are recorded blocks, replayed in order; timing enters only through `--drain` and its fixed share. | Pass |
| IV. Test-first | Golden cases and `tests/teardown.py` groups per story before their code; step cases pin today's stop output first, so the no-teardown path is shown unchanged. | Pass |
| V. Single source of truth, minimal surface | 3 functions (`with_teardown`, `stopping`, `scripted_stopping`) and one variant case; no serve form duplicated (R1); the end call reuses spec 071's end item; the notice reuses spec 063's stop byte; the limit reuses `--drain`. No new effect, flag or syntax. | Pass |
| VI. Backend network services | Write: per-worker cleanup has a place. Review: the teardown's effects are declared and checked through the setup's; what runs at the stop is in one wrapper call. Operate: the stop stays within the grace period whatever the program does, and its record says what each step did. | Pass |
| Implementation constraints | C11 freestanding, no new syscalls (`poll`, `recvfrom` with `MSG_PEEK` exist), no static buffer over 64 KiB, no vendored code; the instrumented and stress builds run the new C. | Pass |

Re-checked after Phase 1: unchanged. Two design results went back into the spec: the background
process runs the teardown too, also before a restart (R2, FR-003); SC-007's wording follows the
example's tables (R13).

## Project Structure

### Documentation (this feature)

```text
specs/072-server-teardown/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/teardown.md
├── checklists/requirements.md
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
src/
├── serve_workers.c      # the teardown, the notice, the windows, the counts, replay
├── serve.c              # the stopped record; stopping() in plain serve
├── held_ws.c, held.c    # the stopping end
├── rt_effects.c         # the sleep's early end
├── replay.c, vo.h, check_expr.c, check_effects.c, rt_call.c, testrun.c
std/
├── http.vo              # with_teardown, stopping, scripted_stopping
└── websocket.vo         # Ending.stopping
tests/
├── teardown.py          # new
└── cases/teardown/      # golden cases
examples/
└── match-lobby/         # SC-007
```

**Structure Decision**: the existing layout, no new C file: the stop's code lives in the loop it
changes.

## Order of work

1. Step cases that pin today's stop (with and without held conversations and a background function),
   so the no-teardown path can be shown unchanged.
2. The builtins, `with_teardown`, the worker's teardown at end of file, `TW_READY`'s byte,
   `TW_TEARDOWN`, the windows without end calls: story 1.
3. The `stopping` end and its delivery during the stop; `Ending.stopping`: story 2.
4. The stop byte to all, `stopping()`, the background process told, waited for and its teardown, the
   sleep: story 3.
5. `teardown_failed`, the `stopped` fields: story 4.
6. `scripted_stopping`, events 42 to 44, teardown blocks in replay: story 5.
7. Docs, the example, ARM64 and RISC-V runs, results.

## Complexity Tracking

No violations.
