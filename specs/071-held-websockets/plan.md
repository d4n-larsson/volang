# Implementation Plan: WebSocket conversations the server holds, not a worker

**Branch**: `071-held-websockets` (work on `main`, as for the specs before) | **Date**: 2026-12-05 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/071-held-websockets/spec.md`

## Summary

Spec 070 made the server process hold event streams it only writes to. A held conversation is the same
row in the same table, which the server also reads; a client's message is a small job for a worker,
like a request without HTTP.

- **Accept** (story 1): `ws_hold` checks the handshake in vo as `ws_accept` does, then one control
  message carries the 101 answer, the first frames, the topics and the identifying text to the server,
  which moves the connection into the held table and answers with a new id (R1, R2).
- **Read** (story 1): the server reads held conversations through spec 070's epoll set, puts frames
  together by spec 063's rules (ported to C, same close codes), answers pings, and queues each complete
  message on its row (R3).
- **Deliver** (stories 1, 2): a free worker gets the older of the oldest request and the oldest ready
  conversation; the worker calls a second closure registered by `__serve_held`, which decodes the
  delivery in vo and calls the program's message function. One message per conversation at a time; at
  64 waiting messages or 1 MiB the server stops reading that client (R4).
- **Act** (story 2): send, publish (optionally leaving one out), join, leave and close are control
  messages answered on the asker's socket pair, as spec 070's publish (R5). Ends become a last delivery;
  ids carry a generation and are never reused (R6). A failing message function closes its conversation
  with 1011 (R7).
- **Care** (story 3): pings after 25 s of quiet, drop after 60 s of silence, spec 070's not-reading
  drop, the bound, the stop with 1001, the log records, the gauge (R8, R9).
- **Background, tests, recording** (stories 4, 5): the background function may act as a worker does;
  spec 070's test registry grows conversations; three recording events; the single-process case is
  `serve_held` with one worker (R10, R11, R13).

| Part | File | What |
|---|---|---|
| Table | `src/held.c` | a kind per row; publish compares rows of its kind; the tick and the stop call into `held_ws.c` for conversation rows; `held_add` takes the kind |
| Conversations | `src/held_ws.c` (new, about 450 lines) | ids, reading and frame rules, pings, the closing exchange, the message queue and back-pressure, the ready list, end items, operations, the log records, the test registry's conversations |
| Workers | `src/serve_workers.c` | the kind word in the request pipe; dispatch between requests and deliveries; `TW_HELD_OP`; a worker's answer to a delivery; a worker lost while delivering; the delivery closure in the worker and in replay |
| Loop and builtins | `src/serve.c`, `src/vo.h`, `src/check_expr.c`, `src/check_effects.c`, `src/rt_call.c`, `src/testrun.c` | `__serve_held`; operations 5 to 15 of `__serve_hold` (here, in a worker, under test, in a replay); the gauge's sum |
| Recording | `src/replay.c`, `src/vo.h` | events 39 to 41 |
| Library | `std/websocket.vo` (about 260 lines), `std/web.vo` (2 functions) | [contracts/held-websockets.md](contracts/held-websockets.md) |
| Docs | `docs/reference.md` (the `std.websocket` row, within the budget, R15), `docs/security.md` (the limits), `docs/roadmap.md`, `CHANGELOG.md`, `site/docs/guide/` (the events page: a chat with rooms, a lobby, when to use `ws_accept`), spec 063's assumption marked as superseded for held conversations | FR-024 |
| Tests | `tests/held_ws.py` (new, in `make test` with `--quick`; its programs inside it, as `tests/held.py` keeps its own; `--demo` and `--say` for trying it by hand), `tests/cases/held_ws/` (flat golden cases), a step case under `tests/cases/serve_workers_steps/` for the stop | [quickstart.md](quickstart.md) |
| Example | `examples/match-lobby/` (new) | SC-008: a lobby pairing players into matches of a two-player stone-taking game, chat per match, a simulator, tests and a recording |

## Technical Context

**Language/Version**: C (C11, freestanding, no libc) and vo.

**Primary Dependencies**: none new. `std.web` gains an import of `std.websocket` (no cycle:
`std.websocket` imports `std.http`, `std.bytes`, `std.option`, `std.tcp`).

**Storage**: none (nothing is stored for a topic or a conversation).

**Testing**: golden cases for every answer and error value through the test registry (no network);
`tests/held_ws.py` drives real servers with Python's standard library (`selectors` for 2,000 clients)
for order, counts, rooms, ends, care, the bound, the stop, hostile clients, the background function
and 100 replays; spec 063's hostile frame table against a held route; `make quick AREA=held_ws`
between edits, `make test` once per change, the interval-1 stress run for the C changes; the gate only
when asked.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64.

**Project Type**: compiler toolchain with its standard library.

**Performance Goals**: SC-001 (2,000 conversations, a publish to all within 1 s), SC-002 (ordinary
throughput at least 95% with 2,000 idle), SC-003 (at most 16 KiB per idle conversation; today about
615 KiB), SC-004 (answer under 5 ms median, 50 ms p99 with 1,000 held and 1,000 messages a second),
SC-007 (stop within 1 s more).

**Constraints**: no static buffer over 64 KiB (each new array is 4,096 × 8 bytes); the server process
never waits for a client and reads at most 64 KiB per row per round; at most 1 MiB queued each way per
conversation; reference ≤ 15,200 tokens (at 15,198 now: the new row replaces words, R15); existing
programs compile unchanged (new items only; `ws_accept` and its bound untouched).

**Scale/Scope**: about 750 lines of C (conversations 450, workers 170, table, loop and builtins 80,
recording 50), 300 lines of vo in the library, about 1,200 lines of Python and vo tests, the example.
4,096 held rows per server across streams and conversations.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | A held conversation is written as two plain functions: a handler that accepts (request in, response out, as every handler) and a message function (one `match` on a flat `Incoming`). Rooms are topics an agent already knows from spec 070; ids are a record type, not a bare `int`. The choice between `ws_accept` and `ws_hold` is one sentence: the handler drives the conversation → `ws_accept`; work happens per message → `ws_hold`. | Pass |
| II. Machine-readable feedback | Refusals are the HTTP answers `ws_accept` gives and `HeldError` values; close codes are RFC 6455's as spec 063 uses them; two log records with fixed fields; three recording events (additions, schema version unchanged). No new diagnostic code. | Pass |
| III. Determinism | Deliveries are blocks in arrival order, like requests; every operation's answer is recorded and replayed; no client input or program call is a runtime error. Timing enters through the fixed 25 s, 60 s, 30 s and 5 s only. | Pass |
| IV. Test-first | `tests/held_ws.py` groups and golden cases per story before their code; the hostile frame table runs against the C reader before the reader is wired to deliveries. | Pass |
| V. Single source of truth, minimal surface | One table and one epoll set for both kinds of held rows; frame rules ported once and tested against the same table as the vo reader; 9 functions and 8 types in `std.websocket` (5 of the functions and 2 of the records for tests), 2 functions in `std.web`, 1 builtin. No new effect or syntax. No state per room, presence or history. The single-process case is a worker count, not a third server (R11). | Pass |
| VI. Backend network services | Write: a chat room is a handler and a message function; a lobby is `join_topic` and `leave_topic`. Review: `uses serve` on every operation; who may join what is decided in the accepting handler and in the program's use of ids, both visible. Operate: a bound, the gauge, one record per conversation and per failure, a stop that does not wait for clients, workers that stay free between messages. | Pass |
| Implementation constraints | C11 freestanding, no new syscalls (epoll and `prlimit64` exist since spec 070), no static buffer over 64 KiB, no vendored code; the instrumented build and the stress build run the new C. | Pass |

Re-checked after Phase 1: unchanged. Two points the design changed in the spec, both recorded there:
the single-process case is `serve_held` with one worker (R11, FR-021), and the 4,096 table rows are
shared by held streams and held conversations (R9, FR-016).

## Project Structure

### Documentation (this feature)

```text
specs/071-held-websockets/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/held-websockets.md
├── checklists/requirements.md
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
src/
├── held.c               # the table: a kind per row
├── held_ws.c            # new: conversations in the table
├── serve_workers.c      # deliveries, operations, the delivery closure
├── serve.c, replay.c, vo.h, check_expr.c, check_effects.c, rt_call.c, testrun.c
std/
├── websocket.vo         # ws_hold, the operations, serve_held, the test readers
└── web.vo               # serve_app_held, serve_app_held_background
tests/
├── held_ws.py           # new; the programs it runs are inside it
└── cases/held_ws/       # golden cases
examples/
└── match-lobby/         # new
```

**Structure Decision**: the existing layout; one new C file, because the conversation code (reading,
frames, queues, operations) is as large as the whole of `held.c` and is used only by its rows.

## Order of work

1. The kind column in `held.c`; `held_ws.c` with hold, reading and the frame rules, pings and the
   closing exchange; `ws_hold` and `__serve_hold` op 5 in a worker; the hostile table against a held
   route (no deliveries yet: messages are counted and dropped).
2. The queue, the ready list, the kind word, dispatch, the delivery closure, `serve_held`: story 1.
3. Operations (`TW_HELD_OP`), ends and ids, failures: story 2.
4. Care: back-pressure, the 60 s silence, not reading, the bound, the stop, the log, the gauge, a worker
   lost while delivering: story 3.
5. The background function's operations: story 4.
6. The test registry, then recording and replay: story 5.
7. `std.web`'s two functions, docs, the example, ARM64 and RISC-V runs, results.

## Complexity Tracking

No violations.
