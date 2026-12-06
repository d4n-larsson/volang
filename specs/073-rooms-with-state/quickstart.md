# Quickstart: checking rooms with state and a tick loop

Prerequisites: `make` built `build/vo`; Python 3. The interface is in
[contracts/rooms.md](contracts/rooms.md).

## 1. A counting room (story 1)

The program `COUNTER` inside `tests/rooms.py`: `websocket.serve_held` with 2 workers and
`with_rooms(on_message, on_room)`; `GET /join/{room}` holds the conversation and the message function
opens the room on the first message (state: a count), later ones join it; the room function adds one per
message and sends the count back.

```sh
python3 tests/rooms.py --demo            # prints the port
python3 tests/held_ws.py --say PORT /join/a &   # type lines: each answer is the room's count
```

## 2. The driver (stories 1 to 4, the success criteria)

```sh
python3 tests/rooms.py --quick          # between edits and in make test
python3 tests/rooms.py                  # adds 300 rooms ticking for a minute, 50 replays
python3 tests/rooms.py --group speed    # outside CI: SC-002, SC-003, SC-004, SC-006
```

Groups: `state` (one call at a time, in order; failures keep the state; closing; members back to the
message function), `ticks` (rate, skipped counts, set and clear, ticks with messages), `bounds` (the state
limit, the room limit, the type fingerprint, the log and the gauge), `stop` (closing calls before the
teardowns; none without a teardown; cut off at the window), `replay`, `one`, `speed`.

## 3. Golden cases

```sh
make quick AREA=rooms   # tests/cases/rooms/: the room function under vo test (scripted_room, room_state,
                        # room_opened), E0328 for a state type with a function, the operations' errors
```

## 4. The example (SC-007)

```sh
cd examples/match-lobby
../../bin/vo test src/main.vo
../../bin/vo run src/main.vo &
python3 sim.py --players 500 --port 8093     # 250 matches, a room each, a 30 s turn clock
```

## 5. Everything else

`make test` once per change; the stress build and `tests/run.sh --stress 1 tests/cases/rooms` for the
new C; ARM64 and RISC-V for the golden cases and `tests/rooms.py --quick` at the end.
