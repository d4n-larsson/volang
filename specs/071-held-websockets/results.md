# Results: WebSocket conversations the server holds

Built on `main` (working tree) on x86-64, 2026-12-05.

## What changed

| File | Change |
|---|---|
| `src/held_ws.c` (new) | conversation rows: ids with generations, reading and spec 063's frame rules in C, pings and the closing exchange, the message queue with back-pressure, the ready list, ends, operations, failures, the log records, the test registry |
| `src/held.c` | a kind per row (stream or conversation); a row is free by its kind, so a conversation's row outlives its socket until its end is delivered; conversation rows read and ticked through `held_ws.c` |
| `src/serve_workers.c` | `TW_HOLD_WS`, `TW_HELD_OP`; deliveries as a second kind of work (the request pipe's third word), handed out by arrival stamp against requests; the delivery closure in the worker and in replay; a worker lost while delivering |
| `src/serve.c`, `src/replay.c`, `src/vo.h`, `src/check_expr.c`, `src/check_effects.c`, `src/rt_call.c` | `__serve_held`; operations 5 to 15 of `__serve_hold` (registry, worker, outside a server, recorded and replayed); stamps shared with requests; events `held_accept`, `held_delivery`, `held_op` |
| `std/websocket.vo` | `HoldOptions`, `HeldId`, `HeldConversation`, `Incoming`, `Ending`, `HeldError`, `HeldAccept`, `HeldState`; `ws_hold`, `send_to`, `publish_held`, `publish_held_except`, `join_topic`, `leave_topic`, `close_held`, `serve_held` (and `_background`, `_bytes`, `_bytes_background`), the test readers |
| `std/web.vo` | `serve_app_held`, `serve_app_held_background` |
| `tests/held_ws.py` (new), `tests/cases/held_ws/` (7 cases), `tests/cases/serve_workers_steps/held_ws_stop/` | the feature's tests |
| `examples/match-lobby/` (new) | SC-008 |
| docs | reference (the `std.websocket` row; 15,200 of 15,200 tokens, words cut from rows that list examples), guide page "Events", security, roadmap, changelog, pointers in specs 063 and 070 |

## Tests run

| Run | Result |
|---|---|
| `tests/held_ws.py` (hold, rooms, care, hostile, background, replay, one), `--quick` | 7 groups, 247 cases, 0 failures |
| the full groups `care` (the 25 s ping, the 60 s silence, a client that only reads for 65 s) and `replay` (100 recordings) | 0 failures |
| `tests/held_ws.py --quick`, every group, with the stress build (collector at every allocation) | 0 failures |
| `tests/run.sh --stress 1 tests/cases/held_ws` | 7 passed |
| `make quick AREA=held_ws,held,events` | passed (two `web` cases accepted: `std/web.vo` line numbers in traces moved by one) |
| ARM64 and RISC-V under qemu | the golden cases of `held_ws` and `held` (11), the two stop step cases and `tests/held_ws.py --quick` (247 cases): 0 failures on each |
| `make test` | 1,567 golden cases, 310 and 446 step cases, 79 of 80 scripts passed. The one that failed, `const_records.py`, does not write out a constant of another module (`game.start_heap` in the example); the example now reads it through `game.start()`, and the script passes alone. `make test` stops at a failed script, so its last two steps were run by hand after it: every example checks, tests and replays; `diff_engines.py` 1,000 programs, 0 disagreements |

The stress build found one unrooted value (the fields of the `held_failed` record) and, by being slow,
a rule that was wrong: pings went only to conversations nothing was written to, so a client that only
read a busy conversation was dropped after 60 s. Pings now go to a client not heard from for 25 s, and
the check runs while output waits too.

## After review

A review of the code found these, each fixed, with a test in group `care` where one could be written:

- the queue of a conversation's waiting messages let go of what was taken only once it was empty, so a
  queue that is never empty grew without end; it now copies what remains once half was taken;
- those queues were bounded per conversation only; all together now take at most a quarter of the
  memory limit (`care/memory`: 8 clients send 3.6 MiB each under `--max-memory 16`; before, R0006);
- a client that half-closed while not read made the serving process spin: epoll reported the hang-up
  that nothing cleared (100 of 100 clock ticks in a second; now about 0). It is not asked for while
  the client is not read;
- a client not read for more than 60 s, because the workers were slow, was dropped as silent; while not
  read it counts as heard (a client paused for 65 s, full run);
- `close_held` on a client not read waited the 5 s for its close: the client is read again while the
  server waits for its close;
- a held operation in a spec 063 handler as the server stopped could swallow the stop byte, as
  `TW_PUBLISH` once could; the byte is sent again;
- a message function failing after `close_held` cut the closing exchange short;
- `leave_topic` could leave a conversation with no topics; the last is now refused (`invalid`), and
  `examples/match-lobby` and the driver join before they leave;
- `Ending.closed` says it also carries the server's 1002 and 1007 for a client that broke the protocol.

## Success criteria

| | Status | Measured (`tests/held_ws.py --group speed`, development machine) |
|---|---|---|
| SC-001 | met | 2 workers hold 2,000 conversations; one publish reached all 2,000 in 10 ms |
| SC-002 | met | `/health` on one kept connection: 29,400 requests/s with 2,000 idle held, 27,700 with none (106%; 96% in an earlier run) |
| SC-003 | met | about 260 bytes of server memory per idle held conversation (504 KiB for 2,000); through `ws_accept`, about 615 KiB each |
| SC-004 | met | 2,000 held, 100 senders at 10 a second: 4,900 answers of 4,900, 3.3 ms median, 6.5 ms at the 99th percentile (`ws_accept` at 63: 2.9 and 12.5 ms) |
| SC-005 | met | 200 clients in 20 rooms, 10,000 messages, 100,000 deliveries in 10.8 s: each client exactly its room's messages, each sender's in order |
| SC-006 | met, smaller | group `care`: a client that never reads is dropped (`not_reading`) while 9 others get all 400 messages of 10 KiB in order; a client that floods 10,000 messages (full run) is slowed, another is answered meanwhile, memory stays bounded, all are delivered in order; a silent client is dropped after 60 s; each with one end call and one `held_ended` record |
| SC-007 | met | stop with 2,000 held: 0.03 s (0.00 s with none) |
| SC-008 | met | `examples/match-lobby` with 4 workers: 500 simulated players, none refused, 250 matches played to the end; its 14 tests and its recording pass offline |
| SC-009 | met | 100 recordings (chat with holds refused at the bound, moves, failures, ends; the ticker with a background function) replay to their run's output, compared as spec 028's concurrent recordings are |
| SC-010 | met | group `hostile`: spec 063's table of 140 hostile frame sequences gives the close code `ws_accept` gives for each; 24 good ones keep the conversation (or close it as asked); hostile programs (sends to ended and never-given ids, topics and texts at and over every limit, bad close codes, 1 MiB and one byte more, a message function that always fails) get only the contract's error values |
| SC-011 | met | doc examples and site examples pass; the suite on x86-64 as above; the feature's cases on ARM64 and RISC-V |

## Differences from the plan

- Holds and operations are two new control kinds (`TW_HOLD_WS`, `TW_HELD_OP`), not a kind byte in spec
  070's `TW_HOLD`.
- `serve_held` takes a text handler, as `serve_workers` does; `serve_held_bytes` (and its `_background`
  form) were added for `std.web`.
- Ids start at 1; a sent or published message may itself be 1 MiB.
- The ping rule (research R8, above).
- The programs the driver runs are inside it; golden cases are flat files.

## Limits, as built

- One message function per server (`ponytail:` in `std/websocket.vo`).
- The ready list and a publish scan every row (`ponytail:` in `src/held_ws.c`), as spec 070's publish.
- A replay does not run the background function (spec 070).
- No end calls at the stop.
