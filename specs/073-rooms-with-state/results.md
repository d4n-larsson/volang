# Results: rooms with state and a tick loop

Built on `main` (working tree) on x86-64, 2026-12-06.

## What changed

| File | Change |
|---|---|
| `src/rooms.c` (new) | rooms in the server process: the table, events with stamps, ticks (one pending, skipped and counted), readiness, operations 16 to 20, limits, `room_failed`, `room_closed`, `http_rooms_open`, the stop's closing calls and cut-offs |
| `src/held_ws.c` | membership (`hw_in_room`), arrival stamps in queue entries, members off the ready list, topics on joining and leaving, the registry's rooms (ops 16 to 23 under `vo test`) |
| `src/serve_workers.c` | request kind 3 (a room call), dispatch by stamp among requests, deliveries and rooms, answers, a worker lost in a room call, closing calls in spec 072's end-call window, the wait until the next tick, the room closure in replay, `__serve_rooms` |
| `src/task.c` | `__room_state`: a state's transfer form with its type's fingerprint |
| `src/serve.c`, `src/replay.c`, `src/vo.h`, `src/check_expr.c`, `src/check_effects.c`, `src/rt_call.c` | builtins 128 and 129; ops 16 to 20 recorded and replayed; event 45 `room_call`; the `stopped` record's `rooms`, `rooms_cut_off` |
| `std/websocket.vo` | `Room`, `RoomEvent`, `RoomEnd`, `RoomError`, `RoomState`, `room_error_text`, `with_rooms`, `with_rooms_limited`, `open_room`, `join_room`, `leave_room`, `close_room`, `set_tick`, `scripted_room`, `room_state`, `room_opened` |
| `tests/rooms.py` (new), `tests/cases/rooms/` (4 cases), `tests/cases/serve_workers_steps/rooms_stop/` | the feature's tests |
| `tests/teardown.py`, `tests/rooms.py` | `held_ws`'s client imported once, with one slowness factor |
| `examples/match-lobby/` | each match a room (`src/matches.vo`: state, turn clock by tick, the stop saving it), the waiting players in SQLite, `src/notify.vo`, tests on scripted rooms, the recording |
| docs | reference (the `std.websocket` row; 15,198 of 15,200 tokens), guide page "Events" (rooms), security, roadmap, changelog, a pointer in spec 071 |

## Tests run

| Run | Result |
|---|---|
| `tests/rooms.py --quick` (state, ticks, bounds, stop, replay, one) | 6 groups, 0 failures |
| `tests/rooms.py --quick` on the stress build (collector at every allocation), group by group | 0 failures |
| `tests/run.sh --stress 1 tests/cases/rooms` | 4 passed |
| `make quick AREA=rooms,teardown`; `tests/held_ws.py --quick` | passed |
| `make test` | golden, step and fmt cases, every script, every example (checks, tests, replays), `diff_engines.py` 1,000 programs: 0 failures |
| ARM64 and RISC-V under qemu | not run (T026 open) |

The stress build found one unrooted value: the message text a room call carries (`rm_take`). A review of
the code found eight more problems, each fixed: a member joining while its message waited on the ready
list (the count the stop waits on stayed high), topics on joining and leaving a room, two unrooted
values, a 64-member cap that dropped members silently (and a test registry over the 64 KiB rule), rooms
left by a hard stop, the example's player disconnected when `open_room` failed, a pending tick after
`set_tick(room, 0)`, and the stop's counts.

## Success criteria

| | Status | Measured |
|---|---|---|
| SC-001 | met | group `state`: two members, 200 messages (1,000 in the full run) interleaved: every message once, the count 1 to N in call order, each member's in its order; no database |
| SC-002 | met | 200 rooms of 5 members, each member 5 messages a second for 6 s, sends spread over each 0.2 s: 30,000 answers, 1.7 ms median, 4.0 ms at the 99th percentile (a first run that sent all 1,000 at once and read replies only after measured the burst: 20.8 and 71.3 ms) |
| SC-003 | met | group `speed`: a 50 ms tick for 10 s: 200 ticks, 0 skipped, idle and with 20 messages a second |
| SC-004 | half met | 300 rooms of 4 KiB with a 50 ms tick for 60 s on 4 workers: 359,998 tick calls, none skipped (no gap over 100 ms); the longest collection, with a temporary timing build (not committed), 15.4 ms, over the 10 ms bound. A 20 s run that printed every collection over 3 ms with its process: the server process, which holds the 300 states (1.9 MB live), 3 to 5.5 ms; the workers, with about 14 KB live, 3 to 8 ms. The pauses do not follow the rooms' state: a fixed cost per collection or the 1,300 test clients on the same 12-core machine; not investigated further |
| SC-005 | met | groups `state`, `bounds`: a state over the limit, a failing call, a crashing call keep the previous state, one `room_failed` each |
| SC-006 | met | 300 open rooms: 300 closing calls before the teardowns, the stop in 0.03 s; group `stop`: with slow closing calls and `--drain 3` the rest are cut off and counted |
| SC-007 | met | `examples/match-lobby`: 500 simulated players, none refused, 250 matches to the end, no `room_failed`; a stop two seconds in saves the open match in `interrupted_rooms`, no one waiting; 19 tests and the recording pass offline |
| SC-008 | met (quick) | group `replay`: recordings with ticks, failures, an end and a close replay to their run (3 in `--quick`, 50 in the full run) |
| SC-009 | x86-64 met | doc and site examples pass; `make test` passes; programs without rooms behave as before (`held_ws`, `teardown` and every other suite unchanged). ARM64 and RISC-V not run |

Also found while measuring: the test drivers imported `held_ws`'s client, which scaled the slowness
factor a second time on the stress build (every client wait 100 times, not 10, so groups looked hung),
and the counter program's `grow` sent no answer the test then waited for.

## Differences from the plan

- The room function has its own effect parameter (`with_rooms[S, C, H, R]`): one parameter for both
  functions made the message function declare the room function's effects.
- The call text and the answer are `bytes` in vo (a state is not text, and a trace shows bytes escaped).
- A member moved between rooms gets its two calls in the two rooms side by side, not in a fixed order;
  the spec's edge case says so now.
- The example's match module is `matches.vo` (`match` is a keyword) and its send helpers are
  `notify.vo` (both modules use them).
- `main` gives `on_message` and `on_room` typed `let`s: a generic function passed to a generic function
  takes its effect argument from the expected type only.

## Limits, as built

- One room function and one state type per server (Q1).
- The oldest ready room is found by a scan (`ponytail:` in `src/rooms.c`).
- A test's registry room has at most 32 members.
- Rooms live in one server process; a crash or a second signal loses them.
