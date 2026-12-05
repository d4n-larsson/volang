# Quickstart: checking held WebSocket conversations

Prerequisites: `make` built `build/vo`; Python 3 for the test drivers. Examples serve on a port other
than 8080 on the development machine. The interface is in
[contracts/held-websockets.md](contracts/held-websockets.md).

## 1. A chat room that costs no worker (story 1)

The chat program inside `tests/held_ws.py`: `websocket.serve_held` with 2 workers; `GET /room/{name}`
holds the conversation on topic `room:{name}` with the user's name as its text; the message function
publishes each text message to the conversation's topics, leaving out the sender; `GET /health`
answers `ok`.

```sh
python3 tests/held_ws.py --demo &                        # starts the chat program, prints its port
python3 tests/held_ws.py --say PORT '/room/a?user=ann' & # a line client: stdin out, messages in
python3 tests/held_ws.py --say PORT '/room/a?user=bo' &
curl localhost:PORT/health                               # answers while both are open
```

Expected: a line typed in one client appears in the other once; a third client in `/room/b` sees
nothing; `curl` answers at once with any number of conversations open.

## 2. The driver (stories 1 to 4, the success criteria)

```sh
python3 tests/held_ws.py --quick          # between edits and in make test
python3 tests/held_ws.py                  # adds 2,000 conversations, the 20-room run, 100 replays
python3 tests/held_ws.py --group speed    # outside CI: SC-002, SC-003, SC-004, SC-007
```

Groups: `hold` (FR-001 to FR-004), `rooms` (FR-005 to FR-013, SC-005: order per sender, counts,
leaving out, join and leave, sends by id, stale ids, end calls), `care` (FR-014 to FR-020, SC-006:
pings, silence, not reading, flooding, too large, the bound, the stop, a worker killed while
delivering, the log records, the gauge; the 60 s and 30 s waits run in the full run only), `hostile` (SC-010: spec 063's
table against a held route, and hostile programs), `background` (story 4), `replay` (FR-023, SC-009),
`speed`.

Expected: every group 0 failures; `speed` prints the measured numbers beside the criteria (today's
baseline: 63 conversations, about 615 KiB each, 2.9 / 12.5 ms echo).

## 3. Tests without a network (story 5)

```sh
build/vo test tests/cases/held_ws/        # golden cases: held_accepted, held_sent, held_published,
                                          # held_state, every refusal and error value
```

## 4. A lobby that moves players into matches (story 2, SC-008)

```sh
cd examples/match-lobby
../../bin/vo test src/main.vo                       # pairing, moves, end of a match, a dropped player
../../bin/vo run src/main.vo &                      # serves on 8093
python3 sim.py --players 500 --port 8093            # 250 matches played to the end, none refused
../../bin/vo replay recordings/demo.jsonl           # a saved session, offline
```

## 5. All three architectures, and the collector

```sh
make quick AREA=held_ws
make test
tests/run.sh --stress 1 tests/cases/held_ws         # the C changes under the collector at interval 1
VO_GC_STRESS=1 python3 tests/held_ws.py --quick     # with the stress build
```

and the feature's cases under qemu for ARM64 and RISC-V.
