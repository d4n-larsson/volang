---

description: "Task list for vo-lang spec 073: rooms with state and a tick loop"
---

# Tasks: Rooms with state and a tick loop

**Input**: Design documents from `specs/073-rooms-with-state/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R15), data-model.md, contracts/rooms.md, quickstart.md

**Tests**: REQUIRED (constitution IV). Each story's golden cases and its group in `tests/rooms.py` land
first and fail before its code.

**Organization**:
- Setup: the two builtins, the new C file, the test script and quick area.
- Foundation: the library (`std/websocket.vo`), the state's transfer with its fingerprint, the
  operations under `vo test` (the registry). After it, a room function can be tested with no server.
- US1 (P1) a room keeps its state between messages: the table, membership, stamps, room calls.
- US2 (P1) time passes in a room: ticks.
- US3 (P1) bounded and stopped in order: limits, records, the gauge, the closing calls.
- US4 (P2) test, record and replay; one worker.
- Polish: docs, the example, speed, three architectures, `make test`, results.

## Format: `[ID] [P?] [Story] Description`

## Conventions

- **Signatures, events, errors, records**: contracts/rooms.md and data-model.md; decisions: research.md
  R1 to R15. Verbatim: a room's name "1 to 200 bytes, no CR, LF or NUL", unique among open rooms; a tick
  period "0 (none) or 10 to 3,600,000 ms"; the state "64 KiB" by default, "1,024 to 1,048,576" bytes with
  `with_rooms_limited`; rooms "1,024" by default, "1 to 4,096"; a conversation is in at most one room;
  the state's bytes start with an 8-byte fingerprint of the type's name (FNV-1a of `ty_name(S)`).
- **Nothing changes without rooms**: held conversations in no room are delivered as spec 071 says; the
  stamps added to queue entries are not observable. `held_ws`, `held`, `teardown`, `serve_workers_steps`
  cases and `tests/held_ws.py --quick`, `tests/teardown.py --quick` pass unchanged after every phase.
- **C code**: rooms in `src/rooms.c`, membership in `src/held_ws.c`, calls and dispatch in
  `src/serve_workers.c`, operations in `src/serve.c` (`held_ws_op`); models: spec 071's delivery (kind 1,
  `hw_take`, `hw_delivered`, `sw_deliver`), its operations (`hw_op`, `sw_held_op`), spec 072's end-call
  window and counts. Every heap pointer held across an allocation is rooted; after each C task
  `make STRESS=1` and `tests/run.sh --stress 1 tests/cases/rooms`.
- **No static buffer over 64 KiB**: room data are parallel static arrays of 4,096 entries.
- **The server process never decodes a state** (R1): it stores, measures and forwards bytes.
- **Golden cases** live flat in `tests/cases/rooms/`, need no network and have a `.code` file; accept with
  `--accept` and review the diff. Everything that needs a server is in `tests/rooms.py`, whose programs
  are strings inside it.
- **Every wait is bounded in tests**, scaled by `SLOW` (qemu, the stress build) and capped below the
  10 s time limit of a call; free ports, never 8080.
- **Doc comments**: every exported item has one with examples in the form `#     EXPR is VALUE`;
  private functions have none. No spec numbers on the site.
- **Shortcuts are marked** with a `ponytail:` comment where they are built: the scan for the oldest
  ready room (T011).
- `make quick AREA=rooms` between edits; `make test` once, in T028; the gate is not run. Never two
  suites at once.

---

## Phase 1: Setup

- [X] T001 Add the builtins in `src/vo.h`, `src/check_expr.c`, `src/check_effects.c`, `src/rt_call.c` (`B_COUNT` and `B_LAST` 129, the static assert's first term): `__serve_rooms(f, state_bytes, rooms)` (128; a function argument whose effects become the caller's, typed as `__serve_held`; `EF_SERVE`) calling `rt_serve_rooms(void *f, long bytes, long rooms)`; `__room_state(op, x)` (129; typed loosely, its result the expected type, as `__worker`) calling `rt_room_state(long op, long x, Node *call)`. Stubs in `src/serve_workers.c` and `src/task.c`.
- [X] T002 [P] Create `src/rooms.c` (header comment from research R1, R5 to R10; `#include "vo.h"`) and add it to `Makefile` wherever `src/held_ws.c` is listed.
- [X] T003 [P] Create `tests/rooms.py` after `tests/teardown.py` (`--quick`, `--group NAME`, `--demo`; `start`, `stop`, `records`, `stopped`, `lines_of`, `wait_lines`, `Client` from `held_ws`); area `rooms` in `tools/quick.sh` (`tests/rooms.py --quick`, `tests/cases/rooms`, the `held_ws` and `serve_workers_steps` cases; `src/rooms.c` and `tests/rooms.py` map to it) and `"rooms.py --quick"` in `make test`'s scripts in `Makefile`.

---

## Phase 2: Foundation (the library, the state's transfer, the registry)

**Goal**: every item of the contract exists; under `vo test` rooms are registered and a room function can be driven with scripted rooms.

- [X] T004 [P] Golden cases in `tests/cases/rooms/` (fail until T007): `state_test` (a room function on a variant state `Game`: `scripted_room("m1", [a, b])`, calls with `joined`, `message`, `tick { at_ms: 50, skipped: 2 }`, `gone`, `closing(RoomEnd.closed)`, each next state checked; what was published to `m1` read with `held_published`), `ops_test` (`open_room` registers the room and its first state, read by `room_opened`; `join_room`, `leave_room`, `set_tick`, `close_room` change `room_state`; a name in use is `err(taken)`, a name of 0 or 201 bytes or with LF and a tick of 5 or 3,600,001 ms are `err(invalid(..))`, an op on a closed room is `err(gone)`), `outside.vo` (no server, not under test: `open_room` is `err(gone)`), `func_state.vo` (`with_rooms` with a state record holding a function: `vo check` E0328; `.code` 1).
- [X] T005 Add to `std/websocket.vo` per the contract: `Room`, `RoomEvent`, `RoomEnd`, `RoomError`, `RoomState`, `room_error_text`, `with_rooms`, `with_rooms_limited` (validate the limits in vo; build the room closure: decode the call text, `__room_state(2, ...)` for the state, call `on_room`, `__room_state(1, ...)` for the result, answer as `deliver` does; `__serve_rooms(closure, bytes, rooms)`; return `on_message`), `open_room`, `join_room`, `leave_room`, `close_room`, `set_tick` (validation in vo, then `__serve_hold` ops 16 to 20), `scripted_room`, `room_state`, `room_opened` (ops 21 to 25), each with its doc comment and examples.
- [X] T006 `rt_room_state` in `src/task.c` (R4): op 1 encodes a value of the frame's type argument `S` with `task_encode` after an 8-byte FNV-1a fingerprint of `ty_name(S)`; op 2 checks the fingerprint (R0007 naming both types when it differs) and decodes with `task_decode`. `S` is the first type argument of the frame (as `w_types` reads them).
- [X] T007 The registry's rooms in `src/rooms.c` (R11): rooms registered by `scripted_room` and `open_room` (name, members, tick, open, the first state's bytes), reset with spec 071's registry; ops 16 to 25 under `vo test` in `held_ws_op_now` (`src/serve.c`); outside a server and not under test every op answers `gone`. Accept T004's cases; `make quick AREA=rooms`; `tests/std_names.py`.

**Checkpoint**: room functions are testable with no server; nothing else changed.

---

## Phase 3: User Story 1 - A room keeps its state between messages (P1) 🎯 MVP

**Goal**: rooms in the server; members' messages, joins, leaves and ends become room calls, one at a time, in order, with the state kept between them.

**Independent Test**: `python3 tests/rooms.py --group state`.

- [X] T008 [P] [US1] Write `COUNTER` inside `tests/rooms.py` (`websocket.serve_held` with workers from an argument and `with_rooms(on_message, on_room)`; `GET /join/{room}` holds on `lobby` with the user as text; the message function opens the named room on "open NAME" with state `Count { n: 0, seen: list[str] }` and the sender as member, joins it on "join NAME"; the room function adds one per message and sends `n` back, records joins and leaves, fails on "fail", stops with a runtime error on "crash", closes on "close", prints `room NAME EVENT n` for each call) and fill group `state` (fails until T012): story 1's independent test (two clients, 500 messages each interleaved, every message seen once, in order per sender, final count 1,000); scenarios 1 to 7 (join calls before messages; a failing and a crashing call keep the state, `room_failed` each; closing returns members to the message function; a member's end is one `gone` call with its reason; a conversation in no room goes to the message function); a member moved to another room (a `left` then a `joined`); a second room with the same name is `err(taken)`.
- [X] T009 [US1] The table in `src/rooms.c` (data-model.md): `rm_*` arrays; `rm_open(name, tick, members, state, *why)`, `rm_join`, `rm_leave`, `rm_close`, `rm_set_tick`; operations 16 to 20 in `hw_op` (`src/held_ws.c`) calling them; events queued with stamps (`sv_stamp()`); a room is a topic (members get it in `h_topics` through spec 071's join, and leave it).
- [X] T010 [US1] Membership in `src/held_ws.c` (R5): `hw_room[HELD_MAX]`; each queue entry gains its arrival stamp; a member row is never on the ready list (`hw_mark_ready` and `hw_ready_oldest` skip it); a member's end queues the room's `gone` event (with spec 071's end lines) instead of an end item, and the row is freed after that call; leaving a room puts the row back on the ready list if it has messages.
- [X] T011 [US1] Room calls in `src/serve_workers.c` and `src/rooms.c` (R8): `rm_ready_oldest(&stamp)` (`ponytail:` a scan over open rooms and their members' heads) in the hand-out loop beside requests and deliveries; `rm_take(row)` builds the call text (data-model.md) taking the oldest of the room's own head, its pending tick and its members' head messages; request kind 3; `w->rooming` like `w->delivering`; the answer: 1 and the next state (stored), 0 and the error (`room_failed`); a worker lost in a room call (both branches) fails the call; one call per room at a time.
- [X] T012 [US1] The room closure: `rt_serve_rooms` keeps the closure and limits for the next server (as `rt_serve_held`), `rt_serve_workers` moves them; `worker_run` runs kind 3 through the closure as kind 1 runs deliveries; closing (R9): after the closing call the row is freed, its members leave its topic and return to the ready list. Group `state` passes; `make STRESS=1` and the stress run.

**Checkpoint**: the MVP: turn-based games and lobbies without a database round trip per message.

---

## Phase 4: User Story 2 - Time passes in a room (P1)

**Goal**: ticks at the room's period, skipped not queued, in order with messages.

**Independent Test**: `python3 tests/rooms.py --group ticks`.

- [X] T013 [P] [US2] Add to `COUNTER` "tick MS" (the room function calls `set_tick`) and a tick handler counting ticks and skipped ticks in the state, with "slow MS" making the next calls sleep; fill group `ticks` (fails until T014): story 2's independent test (50 ms for 10 s × SLOW: 195 to 200 ticks, none overlapping, messages handled between); scenarios 2 to 5 (calls slower than the period skip ticks and the next tick carries the count, nothing queued; setting and clearing the period; ticks and messages in the order they came due; an empty room still ticks).
- [X] T014 [US2] Ticks in `src/rooms.c` and `src/serve_workers.c` (R6): `rm_next_tick`, the pending tick (time from the `now_ms` clock, stamp, skipped count), `rm_tick_due(now)` called each round; the serving loop's wait ends at the earliest `rm_next_tick` (as `sv_wake_at`); the next tick at the next multiple of the period after a late one. Group `ticks` passes; `make STRESS=1` and the stress run.

---

## Phase 5: User Story 3 - Bounded, logged, stopped in order (P1)

**Goal**: the limits, the fingerprint check, the records and the gauge, the closing calls at the stop.

**Independent Test**: `python3 tests/rooms.py --group bounds --group stop`.

- [X] T015 [P] [US3] Fill groups `bounds` and `stop` (fail until T017): a state grown past 64 KiB (and past a `with_rooms_limited` of 1,024 bytes) fails the call with the size and the limit, the next call gets the last good state; the 1,025th room is `err(full)` (and the 3rd under a limit of 2); a room opened with another state type fails its first call with R0007 naming both types; `room_closed` with its fields for `closed`, `stopping` and `cut_off`; `http_rooms_open` counts open rooms; a stop with a teardown gives each of 50 rooms one `closing(stopping)` call before any teardown and members no end call, `stopped` has `rooms` and `rooms_cut_off`; with slow closing calls and `--drain 3` the rest are cut off; without a teardown no closing call.
- [X] T016 [US3] Limits, records and the gauge in `src/rooms.c` and `src/serve_workers.c` (R10, R13): the state limit checked on the answer (and on `open_room`'s state), the room limit on open; `room_failed`, `room_closed`; the gauge beside `http_conversations_open`.
- [X] T017 [US3] The stop (R9) in `src/serve_workers.c`, `src/rooms.c`, `src/held_ws.c`: with a teardown, every open room queues its closing event (`stopping`); member rows are closed with 1001 and freed with their room (no end item); closing calls are handed out in spec 072's end-call window and count as outstanding there; at the window's end rooms not reached are freed and counted (`room_closed` with `cut_off`); `sv_stopped`'s counts gain `rooms`, `rooms_cut_off` (only with a room function); without a teardown rooms are freed with no call. Groups `bounds` and `stop` pass; `make STRESS=1` and the stress run.
- [X] T018 [P] [US3] Step case `tests/cases/serve_workers_steps/rooms_stop/`: a room with two members opened through a route, the stop with a teardown that prints `bye`: one closing line from the room function before the two `bye` lines, exit 0 (with `--log-level warn`).

---

## Phase 6: User Story 4 - Test, record and replay (P2)

**Goal**: recordings of servers with rooms replay offline; one worker gives the same results. (The test half was Phase 2.)

**Independent Test**: `python3 tests/rooms.py --group replay --group one`.

- [X] T019 [P] [US4] Fill groups `replay` and `one` (fail until T020): `vo run --record` of `COUNTER` under a scripted load (opens, joins, messages, ticks with skipped counts, a failing call, a close, an end), then `vo replay` with the network off: same stdout and exit status (sorted lines, as `held_ws.py` compares); `--workers 1` gives the same room calls and states as 2 workers.
- [X] T020 [US4] Event 45 `room_call` in `src/vo.h` and `src/replay.c` (names, checks, `EVK_LAST` 45); `worker_run` writes it at the start of a room call's block (as `EVK_HELD_DELIVERY`) through `sw_hold`'s ordered path; room operations recorded as `held_op` events (names `open`, `join`, `leave`, `close`, `tick`) and replayed without a table; `sw_replay` runs the room closure on a `room_call` block in its turn. Groups `replay` and `one` pass.

---

## Phase 7: Polish

- [X] T021 [P] `docs/reference.md` (R15): the `std.websocket` row names rooms; the same number of words cut elsewhere; `tests/ref_examples.py` and `tests/doc_examples.py` pass; `tests/cases/doc/all.out` and `all_json.out` accepted.
- [X] T022 [P] `site/docs/guide/events.md`: a section on rooms: a turn-based match in a room with a turn clock by tick, a real-time room with a fixed tick publishing snapshots, the closing call saving the match, and when to keep state in the database instead (large, or that must outlive the process). No spec numbers. `tests/site_examples.py` passes.
- [X] T023 [P] `docs/security.md` (the limits; a room's state is the program's), `docs/roadmap.md` (the 073 section and status row; the gap row removed; what is next), `CHANGELOG.md`, a line under spec 071's assumption "No state per room" pointing to spec 073.
- [X] T024 [P] `examples/match-lobby/` (SC-007): each match a room (`open_room` when two players are paired; state: heap, turn, idle ticks; a 1 s tick; a player idle for 30 ticks loses); the `matches` table and its queries go; the closing call saves an interrupted match; tests on scripted rooms; `sim.py` unchanged in what it checks; README; re-record `recordings/demo.jsonl`; 500 players, 250 matches.
- [X] T025 [P] Group `speed` in `tests/rooms.py` (outside `make test`): SC-002 (200 rooms × 5 members × 5 messages a second: median and p99 from message to answer), SC-003 (ticks counted with and without messages), SC-004 (300 rooms × 4 KiB × 50 ms ticks for a minute on 4 workers: the largest gap between a room's ticks; the longest collector pause measured with a temporary timing build, not committed), SC-006 (300 closing calls at a stop within 5 s).
- [ ] T026 The feature's golden cases, the step case and `tests/rooms.py --quick` on ARM64 and RISC-V under qemu.
- [X] T027 The stress build: `tests/rooms.py --quick` with `VO_BIN` absolute and `VO_GC_STRESS=1`; `tests/run.sh --stress 1 tests/cases/rooms`.
- [X] T028 `make test` once; then `specs/073-rooms-with-state/results.md` with each SC as met or not and how it was measured, and the spec's status set to Implemented.

## Notes from the implementation

- T026 (ARM64 and RISC-V) was not run before the release asked for; it is open.
- SC-004's pause bound was not met (15.4 ms against 10 ms); ticks were not skipped. See results.md.
- The room function got its own effect parameter; the call text is `bytes`; a member moved between
  rooms gets its two calls side by side (the spec's edge case changed); the example's modules are
  `matches.vo` and `notify.vo`; `main` types `on_message` and `on_room` with `let`s.
- The stress build found an unrooted message text in `rm_take`; a review found eight more problems
  (results.md), all fixed, with a test where one could be written.

## Dependencies

- Setup (T001–T003) → Foundation (T004–T007) → US1 (T008–T012) → US2 (T013–T014) and US3 (T015–T018).
- US3's stop (T017) needs spec 072's window (in place) and US1.
- US4 (T019–T020) needs US1; its tick part needs US2.
- Polish needs everything; T024 needs US1 to US3.

## Parallel opportunities

- T002 and T003 beside T001.
- T004 beside T005–T007.
- T008 beside T009–T012; T013 beside T014; T015 and T018 beside T016–T017; T019 beside T020.
- T021 to T025 beside each other.

## Implementation strategy

1. **MVP**: through T012: rooms with state, no ticks yet.
2. **Real-time**: through T014.
3. **Operable**: through T018.
4. **Complete**: recording, docs, the example, speed, other architectures, results.
