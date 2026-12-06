# Implementation Plan: Rooms with state and a tick loop

**Branch**: `073-rooms-with-state` (work on `main`, as for the specs before) | **Date**: 2026-12-06 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/073-rooms-with-state/spec.md`

## Summary

Spec 071's server holds conversations and hands each message to a free worker. A room is a second kind
of row beside them: the server keeps its state as bytes and hands one event at a time to a free worker,
with the state; the worker returns the next state.

- **Give** (story 1): `websocket.with_rooms(on_message, on_room)` wraps the message function and
  registers the room closure for the next server; every serve form that takes a message function serves
  rooms unchanged (R3). The state type is `S: json`, checked by the checker (R2); a fingerprint catches a
  room opened with another type (R4).
- **Hold** (story 1): `open_room`, `join_room`, `leave_room`, `close_room`, `set_tick` are operations
  answered by the server (R7). The server keeps each room's state as its transfer form, one string per
  room (R1). A member's messages stay in its own queue (spec 071's back-pressure) with arrival stamps;
  the room takes them in order with its own events (R5).
- **Call** (story 1): a room call is request kind 3; the worker decodes the state, calls `on_room`,
  encodes the result; the server keeps it if the call succeeded and it fits, else the state stays (R8).
- **Tick** (story 2): one pending tick per room; a tick due while one is pending or running is skipped
  and counted; the poll waits until the next tick; ticks carry their time in the call text (R6).
- **Bound and stop** (story 3): 64 KiB per state and 1,024 rooms by default (R13); `room_failed`,
  `room_closed`, `http_rooms_open` (R10); at a stop with a teardown each room gets one closing call in
  spec 072's end-call window, members none (R9).
- **Test and record** (story 4): `scripted_room`, `room_state`, `room_opened` on spec 071's registry
  (R11); a room call is a recorded block carrying its state, so a replay needs no room table (R12).

| Part | File | What |
|---|---|---|
| Rooms | `src/rooms.c` (new, about 500 lines) | the table, events, ticks, readiness, operations 16 to 25, the limits, the records, the gauge, the registry's rooms |
| Conversations | `src/held_ws.c` | `hw_room`; stamps in queue entries; members off the ready list; a member's end as the room's `gone` event; members at the stop |
| Workers and the stop | `src/serve_workers.c` | request kind 3; dispatch by stamp among requests, deliveries and rooms; answers; a worker lost in a room call; closing calls in the end-call window; the poll's deadline at the next tick; the room closure in a worker and in replay |
| Builtins | `src/vo.h`, `src/check_expr.c`, `src/check_effects.c`, `src/rt_call.c`, `src/task.c` | `__serve_rooms` (128), `__room_state` (129) with the type fingerprint; `B_COUNT` 129 |
| Loop and operations | `src/serve.c` | ops 16 to 25 (server, worker, outside a server, under test, recorded); the `stopped` record's `rooms`, `rooms_cut_off` |
| Recording | `src/replay.c`, `src/vo.h` | event 45 |
| Library | `std/websocket.vo` (about 220 lines) | [contracts/rooms.md](contracts/rooms.md) |
| Docs | `docs/reference.md` (R15), `site/docs/guide/events.md` (a turn-based match in a room with a turn clock, a real-time room with a fixed tick, when to keep state in the database), `docs/security.md` (the limits), `docs/roadmap.md`, `CHANGELOG.md` | FR-018 |
| Tests | `tests/rooms.py` (new; `--quick` in `make test`; its programs inside it), `tests/cases/rooms/` (golden), a step case for the stop with rooms | [quickstart.md](quickstart.md) |
| Example | `examples/match-lobby/` | SC-007: each match a room (state: heap, turn, idle ticks), a 30 s turn clock, the `matches` table gone, the closing call saving an interrupted match |

## Technical Context

**Language/Version**: C (C11, freestanding, no libc) and vo.

**Primary Dependencies**: none new.

**Storage**: none (a room's state lives in the server process; the example's database keeps results).

**Testing**: golden cases for the library under `vo test` (the registry, the operations' answers, E0328
for a state type that holds a function); `tests/rooms.py` drives real servers for order, state after
failures, ticks and skipped counts, bounds, the stop, replays and timing; `make quick AREA=rooms` between
edits, `make test` once per change, the stress build and the interval-1 stress run for the C changes;
the gate only when asked. SC-004's pause bound is measured as on 2026-12-05, with a temporary build that
times each collection (not committed).

**Target Platform**: Linux x86-64, ARM64, RISC-V 64.

**Project Type**: compiler toolchain with its standard library.

**Performance Goals**: SC-002 (answers under 5 ms median, 50 ms p99, 200 rooms × 5 members × 5 messages
a second), SC-003 (195 to 200 ticks of 50 ms in 10 s), SC-004 (300 rooms × 4 KiB × 50 ms ticks: no gap
over 100 ms, pauses under 10 ms), SC-006 (300 closing calls within 5 s of a stop).

**Constraints**: existing programs and held conversations without rooms behave as before (stamps added
to queue entries change nothing observable); no static buffer over 64 KiB; the server process never runs
program code and never decodes a state; the reference within 15,200 tokens.

**Scale/Scope**: about 750 lines of C (rooms 500, workers 150, the rest 100), 220 lines of vo, about
900 lines of tests, the example's change.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | A room is one function with one `match` on a flat event variant, returning the next state; kinds of room are a variant the agent already writes. No locks, no transactions per message, no timers to manage: the tick is an event like a message. | Pass |
| II. Machine-readable feedback | E0328 for a state type that cannot cross (an existing code); `RoomError` values; two log records with fixed fields; one recording event (an addition, schema unchanged). | Pass |
| III. Determinism | One call per room at a time in stamp order; ticks carry their time in the recorded call text; each call's text carries its state, so a replay is the recording run again. | Pass |
| IV. Test-first | Golden cases and `tests/rooms.py` groups per story before the code; the example's tests on scripted rooms. | Pass |
| V. Single source of truth, minimal surface | Rooms reuse held conversations, topics, the transfer form, the operations' channel, the end-call window and `T: json`; one wrapper instead of new serve forms; one function and one state type per server (Q1). | Pass |
| VI. Backend network services | Write: a match or a board is the obvious code. Review: what a room may reach is the room function's effects, declared and checked through the message function's. Operate: bounded state per room and rooms per server, two records, a gauge, closing calls at the stop. | Pass |
| Implementation constraints | C11 freestanding, no new syscalls, no static buffer over 64 KiB, no vendored code; the stress and instrumented builds run the new C. | Pass |

Re-checked after Phase 1: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/073-rooms-with-state/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/rooms.md
├── checklists/requirements.md
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
src/
├── rooms.c              # new: rooms in the server process
├── held_ws.c            # membership, stamps, members' ends
├── serve_workers.c      # room calls, dispatch, the stop, the room closure
├── serve.c, replay.c, task.c, vo.h, check_expr.c, check_effects.c, rt_call.c
std/
└── websocket.vo         # rooms
tests/
├── rooms.py             # new
└── cases/rooms/         # golden cases
examples/
└── match-lobby/         # SC-007
```

**Structure Decision**: one new C file for the rooms' table and its logic, as spec 071 added
`held_ws.c` beside `held.c`.

## Order of work

1. Builtins and the transfer of a state (`__room_state`, the fingerprint); the library's types,
   `with_rooms`, `open_room` and the operations under `vo test` (the registry): the test half of story 4.
2. `rooms.c`: the table and operations in the server; membership and stamps in `held_ws.c`; request kind
   3, dispatch and answers: story 1.
3. Ticks and the poll's deadline: story 2.
4. Limits, records, the gauge, the stop's closing calls: story 3.
5. Recording and replay; one worker: story 4.
6. Docs, the example, timing, ARM64 and RISC-V, results.

## Complexity Tracking

No violations.
