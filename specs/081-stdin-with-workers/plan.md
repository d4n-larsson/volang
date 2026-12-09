# Implementation Plan: Waiting on standard input and workers at once

**Branch**: `081-stdin-with-workers` (work on `main`, as for the specs before it) | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/081-stdin-with-workers/spec.md`

## Summary

One library function in `std.workers`, `receive_line_or_first(ws, wait)`, gives the next line of
standard input or the first arrival of `receive_first`, whichever comes first, as a new variant
`LineOrArrival[Out]`: `line(result[str])` (what `read_line` gives) or `arrival(Arrival[Out])`.

It is written in vo over one new internal operation, `__worker(8, ws, wait)`, which only *waits*: it
polls standard input together with the workers' control pipes and says which is ready (a line, a
worker, or neither in time). The vo function then calls `read_line()` or `receive_first(ws,
Wait.at_most(0))`, so the line and the message are read, recorded and replayed by the paths that
already do it; the new operation records only its own answer (R1, R2).

- **Which is ready**: a line is ready when the stdin buffer holds a `\n` past the read position or the
  input has ended; the input is checked before the workers (FR-004). When fd 0 is readable the buffer
  is compacted and appended to, so a partial line is kept and is not an event (R3).
- **End of input** is answered once: after the wait has handed it on, the input leaves the wait (R4).
- **Refusals** come from the same place as `read_line`'s: R0007 in a worker, E0511 in a task through the
  function's `uses input` (R5).
- **Replay**: the operation's answer is an `EVK_WORKER` event named `wait`; then `read_line`'s or
  `receive_first`'s own event follows, as recorded (R2).

| Part | File | What |
|---|---|---|
| Runtime | `src/workers.c` | `WO_WAIT_INPUT` (8): `w_wait` also polls fd 0; the answer recorded and replayed |
| Input | `src/rt_io.c`, `src/vo.h` | `stdin_line_ready(node)`: R0007 in a worker, then 1 when a line or the end is buffered; `stdin_more()`: compacts and reads what fd 0 has |
| Library | `std/workers.vo` | `LineOrArrival[Out]`, `receive_line_or_first`; header text |
| Docs | `docs/reference.md` (the `std.workers` row), `site/docs/guide/workers.md` (a section and a loop), `CHANGELOG.md`, `docs/roadmap.md` (the row removed) | |
| Tests | `tests/cases/workers/` (new cases), `tests/workers.py` (timing, CPU, replay), `tests/cases/doc/all*.out` | R6 |

## Technical Context

**Language/Version**: C11 (freestanding, no libc) for the runtime; vo for the library.

**Primary Dependencies**: none new. `ppoll`, `read` already wrapped.

**Storage**: none.

**Testing**: golden cases with a `.in` file (ready input: order and end are deterministic);
`tests/workers.py` for input arriving over time through a pipe (SC-001, SC-003, SC-004) and 100
record/replay runs (SC-002). `make quick AREA=workers` between edits, `make test` once.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64.

**Project Type**: compiler toolchain with its standard library.

**Performance Goals**: an event handled within 20 ms of its arrival; under 10 ms of CPU for 2 s of
waiting; 100,000 lines through the wait at most twice the time of `read_line`.

**Constraints**: `read_line`, `receive_first` and every golden case unchanged; reference within 15,200
tokens (15,171 now: the row may need a few words cut elsewhere).

**Scale/Scope**: about 60 lines of C, 40 of vo, 13 golden cases and 2 step cases, 8 checks in
`tests/workers.py`, a guide section.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first, one form | No syntax. One function for "a line or a worker"; `read_line` stays the form for input alone and `receive_first` for workers alone. The line is `read_line`'s own result, so nothing new to learn about it. | Pass |
| II. Machine-readable feedback | No new code: R0007 and E0511 as for `read_line`, R0007 for a negative wait. | Pass |
| Workflow: C changes | Zero warnings, `make test`, and the full suite under the instrumented build (part of `make gate`). | Pass (planned) |
| III. Determinism | With ready input (a file, a pipe already written) the answer is fixed: the line first, then the workers in list order. Timing enters through a named operation, as `receive_first`'s does, and a recording fixes it. | Pass |
| IV. Test-first | Golden cases and the `tests/workers.py` checks fail before the code. | Pass |
| V. Minimal surface, budget | One function and one variant in an existing module; the reference row grows by a name; a `ponytail:` limit named (R3, a line over 64 KiB). | Pass |
| VI. Backend services | Write and operate: a program driven over a pipe (by a supervisor, a sidecar's parent, an agent sending commands as JSON lines) can take commands while its workers deliver results, and an operator console can sit beside a running service's workers; until now such a program polled or stopped listening. | Pass |

Re-checked after Phase 1: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/081-stdin-with-workers/
├── plan.md
├── research.md          # R1–R6
├── data-model.md
├── quickstart.md
├── contracts/
│   └── workers-input.md
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
src/workers.c, src/rt_io.c, src/vo.h
std/workers.vo
docs/reference.md, site/docs/guide/workers.md, CHANGELOG.md, docs/roadmap.md
tests/cases/workers/ (new cases), tests/workers.py, tests/cases/doc/all*.out
```

**Structure Decision**: no new file; the wait goes where `receive_first`'s waiting is, the buffer
helpers where the buffer is.

## Order of work

1. Golden cases and `tests/workers.py` checks written and failing.
2. `stdin_line_ready`, `stdin_more`; the operation; the vo function and variant.
3. Recording and replay; the refusals.
4. Docs, reference budget, doc outputs; ARM64 and RISC-V cases; `make test`; `make gate` (asked
   first: it is long); results.

## Complexity Tracking

| Rejected | Why |
|---|---|
| Let one worker read standard input and emit its lines | Two processes would share fd 0 and the program's buffer (a fork copies it): bytes read twice or lost, and the recording would hold stdin as a worker's messages. Ending R0007 costs more than it gives. |
| Standard input as a pseudo-worker (`Worker[In, str]`) in `receive_first`'s list | The list is of one type, so every worker would have to send text (FR-002). |
| One C operation that also reads the line or the message | Duplicates `read_line`'s and `receive_first`'s reading, recording and replay; waiting alone reuses all of it. |
