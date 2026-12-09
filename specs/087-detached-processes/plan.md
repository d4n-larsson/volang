# Implementation Plan: Starting a program that outlives the call

**Branch**: `087-detached-processes` | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

## Summary

`process.start_detached(program, arguments, vars)` starts a program in a session of its own through a
double fork, with null standard streams, and returns once it runs; vo never waits for it or kills it.
The grant is the existing `process("NAME")`. `process.inherited(names)` builds `NAME=value` texts from
the environment under the caller's `env` scope (vo code). Under `vo test` nothing starts and
`process.started()` lists what was asked; recordings hold a `detach` event and replay starts nothing.

Decisions in [research.md](research.md) (R1–R6); surface in
[contracts/start-detached.md](contracts/start-detached.md).

## Technical Context

**Language/Version**: C11 freestanding (toolchain); vo (std.process)

**Primary Dependencies**: none new

**Storage**: N/A

**Testing**: golden case `tests/cases/process/detached_test`; new `tests/detached.py` (survive, leaks,
env, errors, replay, opener) with fake programs; `make quick AREA=process`

**Target Platform**: Linux x86-64, ARM64, RISC-V 64

**Project Type**: compiler/toolchain and standard library

**Performance Goals**: a start returns within a few milliseconds (one fork, one exec)

**Constraints**: nothing started in tests or replays; no zombie, no leaked descriptor; reference at
15,200 of 15,200 tokens

**Scale/Scope**: ~100 lines of C, ~25 lines of vo, 1 golden case, 1 script, docs

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One function for "start and go on", named for what differs from `run`; no shell; the same argument shapes as `run`/`run_with`. | Pass |
| II. Machine-readable feedback | Errors as `run`'s (R0007, R0010, `err`); no new codes. | Pass |
| III. Determinism | A start is recorded and replayed without starting; under `vo test` nothing starts and `started()` is deterministic. The started program's own behaviour is outside vo, as for `run`. | Pass |
| IV. Test-first | Golden case and script first, failing (`start_detached` is E0201 today). | Pass |
| V. Minimal surface | No new effect (R2), no `std.desktop` (spec Assumption); three std functions; two builtins. Reference about +8 words, cut elsewhere. | Pass (with cuts) |
| VI. Backend services | Write: a service or tool starts a helper or a notifier without a shell; review: the grant names the program (`process("xdg-open")`) instead of `process("sh")`, which grants anything. | Pass |
| Security | The started program gets no descriptor but /dev/null and nothing from vo's environment unless passed; arguments never pass through a shell. It outlives vo by design: documented in the reference and guide. | Pass |

Re-checked after design: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/087-detached-processes/
├── spec.md, plan.md, research.md, data-model.md, quickstart.md
├── contracts/start-detached.md
└── checklists/requirements.md
```

### Source Code (repository root)

```text
src/process.c        # io_run_detached, rt_run_detached (double fork), the test list
src/replay.c         # EVK_DETACH: names, io_replay's argument comparison
src/vo.h, src/check_expr.c (code L, two builtins), src/rt_call.c, src/check_effects.c (process bit)
src/rt_effects.c or src/testrun.c   # reset the test list at each test's start
std/process.vo       # start_detached, inherited, started
tests/cases/process/detached_test.*   tests/detached.py   Makefile, tools/quick.sh
docs/reference.md, site/docs/guide/files-and-processes.md, CHANGELOG.md
```

**Structure Decision**: no new source files.

## Complexity Tracking

None.
