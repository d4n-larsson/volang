# Implementation Plan: Event streams the server holds, not a worker

**Branch**: `070-held-streams` (work on `main`, as for the specs before) | **Date**: 2026-11-30 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/070-held-streams/spec.md`

## Summary

The server process already owns every connection and already runs the poll loop; a held stream is a
connection it does not give back. Nothing moves between processes except small messages.

- **Subscribe** (story 1): the handler's worker sends one control message with the topics, the
  stream's head and the first events. The server moves the connection from its request table into a
  table of held streams, queues those bytes, and answers one byte. The worker returns its response
  and is free (R1).
- **Publish** (story 1): one control message with the topic and the event as text; the server
  appends it to every held stream with that topic, writes what the sockets take, and answers the
  count. The publisher waits for the count, which orders events and bounds memory (R2).
- **Holding** (story 2): held descriptors sit in one epoll instance that the existing `ppoll` round
  watches as a single descriptor, so idle streams cost ordinary requests nothing (R3). Once a second
  the server passes over the table for the 25 s comment and the 30 s / 1 MiB drop (R5). The table is
  parallel static arrays for 4,096 streams (R4); the descriptor limit is raised at start (R6).
- **Background function** (story 3): one more worker slot that is never given a request: it runs
  the setup, then the function, may publish, and is spawned again with a growing pause when it ends
  (R7).
- **Single-process server and tests** (story 4): `serve` uses the same table between requests (R8);
  under `vo test` subscribes and publishes are remembered in the runtime and read back (R9).
- **Recording** (story 4): two events in the request's block (hold, publish) and the background
  process's output as events; a replay holds nothing and does not run the background function (R10).

| Part | File | What |
|---|---|---|
| Table and fan-out | `src/held.c` (new, about 260 lines) | hold, publish, service (epoll results, the once-a-second pass), drop with its log record, close all, the child's close, the test registry |
| Loop | `src/serve.c` | `sv_round` polls the epoll descriptor and the one-second wake and calls the service; `rt_serve_hold` (the builtin: here, in a worker, under test, in a replay); the gauge's sum; raising the descriptor limit at listen; `sv_child_close` |
| Workers | `src/serve_workers.c` | `TW_HOLD`, `TW_PUBLISH`, `TW_BACK_END`; the background slot, its restart timer and log record; held streams closed at the first stop signal |
| Syscalls | `src/platform/x86_64.h`, `aarch64.h`, `riscv64.h`, `hosted.c` | `epoll_create1`, `epoll_ctl`, `epoll_pwait`, `prlimit64` |
| Recording | `src/replay.c`, `src/vo.h` | events 36 to 38 |
| Wiring | `src/vo.h`, `src/check_expr.c`, `src/rt_call.c`, `src/check_effects.c`, `src/testrun.c` (registry emptied per test), `Makefile`, `tools/quick.sh` (area `held`) | one builtin id; a fourth argument of `__serve_workers` |
| Library | `std/sse.vo` (about 130 lines), `std/http.vo` (`serve_workers_background`), `std/web.vo` (`serve_app_background`) | [contracts/held-streams.md](contracts/held-streams.md) |
| Docs | `docs/reference.md` (rows within the budget), `docs/security.md` (the limits), `docs/roadmap.md` (the broadcast note), `CHANGELOG.md`, `site/docs/guide/` (the events page: notification streams, the relay, when to use `serve_events`), spec 063's assumption marked as superseded for event streams | FR-023 |
| Tests | `tests/held.py` (new, in `make test`), `tests/held/*.vo` (the programs it runs), `tests/cases/held/` (golden cases), a step case under `tests/cases/serve_workers_steps/` for the stop | [quickstart.md](quickstart.md) |

## Technical Context

**Language/Version**: C (C11, freestanding, no libc) and vo.

**Primary Dependencies**: none new. `std.sse` already imports `std.http`.

**Storage**: none (nothing is stored for a topic).

**Testing**: golden cases for every answer and error value through the test registry (no network);
`tests/held.py` drives real servers with Python's standard library for order, counts, drops, the
bound, the stop, the background function, hostile clients and 100 replays; `make quick AREA=held`
between edits, `make test` once per change, the interval-1 stress run for the C changes; the gate
only when asked.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64.

**Project Type**: compiler toolchain with its standard library.

**Performance Goals**: SC-001 (1,000 streams, an event to all within 1 s), SC-002 (ordinary
throughput at least 95% with 1,000 idle streams held), SC-006 (stop within 1 s more).

**Constraints**: no static buffer over 64 KiB (the table is arrays of at most 32 KiB); at most
1 MiB queued per stream; the server process never waits for a client; reference ≤ 15,000 tokens;
existing programs compile unchanged (new record and new functions, no changed signature).

**Scale/Scope**: about 520 lines of C (table 260, workers 140, loop and builtin 80, recording 40),
190 lines of vo, 900 lines of Python and vo tests. 4,096 streams per server.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | Two verbs, `subscribe` and `publish`; a handler keeps its shape (request in, response out). The rule for choosing is one sentence: the handler computes the stream → `serve_events`; someone else decides the events → `subscribe`. Nothing reconnects or replays by itself. | Pass |
| II. Machine-readable feedback | Refusals are HTTP answers and `StreamError` values that exist; two log records with fixed fields; recording gains three event kinds (additions, schema version unchanged). No new diagnostic code. | Pass |
| III. Determinism | Hold and publish results are recorded and replayed; the background function's output is recorded. No client input is a runtime error. Timing enters through the fixed 25 s and 30 s only. | Pass |
| IV. Test-first | `tests/held.py` groups and golden cases per story before its code; the hostile group before the table's write path. | Pass |
| V. Single source of truth, minimal surface | 4 functions and 2 records in `std.sse`, 1 function each in `std.http` and `std.web`, 1 internal builtin. No new effect or syntax. No rooms, presence or history. One mechanism for both servers. | Pass |
| VI. Backend network services | Write: a notification stream is two calls. Review: `uses serve` on both; the handler's topic choice is the authorization and is visible in it. Operate: a bound, the gauge, one log record per stream, a stop that does not wait for browsers, a background process that restarts and says so. | Pass |
| Vendored code | None. | Pass |

Re-checked after Phase 1: unchanged. Two points the design changed in the spec, both recorded there:
the maximum bound is 4,096 (R4), and a replay reproduces the background function's output rather
than running it (R10).

## Project Structure

### Documentation (this feature)

```text
specs/070-held-streams/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/held-streams.md
├── checklists/requirements.md
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
src/
├── held.c               # new: the table of held streams
├── serve.c              # the loop, the builtin
├── serve_workers.c      # the messages, the background slot
├── replay.c, vo.h, check_expr.c, check_effects.c, rt_call.c, testrun.c
└── platform/            # four syscall numbers per architecture
std/
├── sse.vo               # subscribe, publish, subscribed, published
├── http.vo              # serve_workers_background
└── web.vo               # serve_app_background
tests/
├── held.py              # new
├── held/                # the programs it runs
└── cases/held/          # golden cases
```

**Structure Decision**: the existing layout; one new C file because the table is used by both
servers and `serve.c` is at 900 lines.

## Order of work

1. Syscalls, `held.c` with hold/publish/service, the builtin in the single-process server, the vo
   functions, the test registry: stories 1 and 4 (tests) work with `http.serve`.
2. `TW_HOLD` and `TW_PUBLISH` in `serve_workers`: story 1 as specified.
3. The care: comment, drops, bound, descriptor limit, stop, log, gauge, forked children: story 2.
4. The background slot: story 3.
5. Recording and replay.
6. Docs, the example, ARM64 and RISC-V runs, results.

Kvitter's move (SC-008) follows a release with this in it and is that repository's work.

## Complexity Tracking

No violations.
