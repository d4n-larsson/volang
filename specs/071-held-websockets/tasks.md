---

description: "Task list for vo-lang spec 071: WebSocket conversations the server holds"
---

# Tasks: WebSocket conversations the server holds, not a worker

**Input**: Design documents from `specs/071-held-websockets/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R16), data-model.md, contracts/held-websockets.md, quickstart.md

**Tests**: REQUIRED (constitution IV). Each story's golden cases and its group in `tests/held_ws.py`
land first and fail before its code.

**Organization**:
- Setup: the builtin's shell, the new C file, the test script and quick area.
- Foundation: the library (`std/websocket.vo`) and the test registry. After it, `ws_hold` and the
  operations work in `vo test` with no server (story 5's test half, as spec 070 did it).
- US1 (P1) a conversation that costs no worker: the kind column, reading frames in the server, the
  hold from a worker, deliveries, send and publish.
- US2 (P1) moving conversations between rooms: join, leave, close, ends, ids, failures.
- US3 (P1) the care: back-pressure, pings, silence, not reading, too large, the bound, the stop, the
  log, the gauge, a worker lost while delivering, hostile clients and programs.
- US4 (P2) the background function's operations.
- US5 (P2) recording and replay, and one worker as the single-process case.
- Polish: `std.web`, the example, docs, three architectures, speed, `make test`, results.

## Format: `[ID] [P?] [Story] Description`

## Conventions

- **Signatures, answers, results, log fields**: contracts/held-websockets.md and data-model.md;
  decisions: research.md R1 to R16. Limits, verbatim: topics "1 to 200 bytes, no CR, LF or NUL",
  "at most 16 per conversation", duplicates counted once; identifying text "at most 1,000 bytes, no
  NUL"; `max_held` "1 to 4096; 0: 1000"; `max_message` "0 means 1 MiB; at most 16777216"; a message
  sent or published "at most 1 MiB as framed"; close reason "at most 123 bytes", codes as
  `close_socket` allows; waiting client messages "64 messages or 1 MiB"; "a ping every 25 s of quiet";
  "60 s without a sign of life" → `client_gone`; queued output "30 s" or "1 MiB" → `not_reading`; the
  closing exchange "at most 5 s"; ids "row + 4,096 × the row's generation", never reused.
- **Names**: no two std modules may export one name (`tests/std_names.py`): the new items are those of
  the contract (`publish_held`, not `publish`; `join_topic`, not `join`).
- **C code**: the table is `src/held.c` (spec 070); conversation code goes in `src/held_ws.c`; the loop
  and the builtin's cases in `src/serve.c` (`rt_serve_hold`); messages, dispatch and the delivery
  closure in `src/serve_workers.c`. Models: `TW_PUBLISH` / `sw_publish` for a message answered on the
  socket pair; `held_add`, `held_send`, `held_flush`, `held_drop`, `held_tick` for rows;
  `rt_serve_background` / `sw_back_next` for a closure given just before `__serve_workers`. Rows do
  not move (a free row has descriptor -1); the epoll event carries the row's index. Every heap pointer
  held across an allocation is rooted; after each C task run `make STRESS=1` and
  `tests/run.sh --stress 1 tests/cases/held_ws`.
- **No static buffer over 64 KiB**: new per-row data are parallel static arrays of 4,096 entries
  (`HELD_MAX`), pointers in arrays of their own.
- **Frame rules are spec 063's**: port `head_problem`, `size_of`, `assemble`, `parse_close`,
  `code_may_be_received` from `std/websocket.vo` exactly (same conditions, same close codes 1002, 1007,
  1009); `utf8_validate` for text. Do not change the vo reader.
- **Library code is vo** in `std/websocket.vo`, reusing `handshake_problem`, `accept_problem`,
  `accept_value`, `frame_head`, `close_payload`, `code_may_be_sent`, `topic_problem`-style checks
  (copy spec 070's topic rule; `std.sse`'s `topic_problem` is private to `std.sse`).
- **Golden cases** live flat in `tests/cases/held_ws/` (as `tests/cases/held/`), need no network (the
  test registry) and a `.code` file; accept with `--accept` and review the diff. Everything that needs
  a server is in `tests/held_ws.py`, whose programs are strings inside it (as `tests/held.py`).
- **No existing golden case may change**, except `tests/cases/doc/all.out` and `all_json.out` and
  recordings whose fingerprint field changes with `std/websocket.vo` (accept only that field).
  `websocket`, `sse`, `held`, `serve_workers` cases, `tests/events.py --quick` and `tests/held.py
  --quick` pass unchanged after every phase.
- **Every wait is bounded in tests**: subprocess timeouts, socket timeouts; free ports, never 8080.
- **Doc comments**: every exported item has one with examples in the form `#     EXPR is VALUE`;
  private functions have none. No spec numbers on the site.
- **Shortcuts are marked** with a `ponytail:` comment naming the ceiling and the way up, where they are
  built: one message function per server (T006); the ready list as a linear scan for the oldest
  (T016); a publish scans every row (T018, as spec 070).
- `make quick AREA=held_ws` between edits; `make test` once, in T045; the gate is not run. Never two
  suites at once.

---

## Phase 1: Setup

- [X] T001 Add the builtin `__serve_held(f)`: `B_SERVE_HELD` (125) and `B_LAST` 125 in `src/vo.h` with `void rt_serve_held(void *f)` declared; the name in `src/check_expr.c` beside `"__serve_background"`, typed as `B_SERVE_BACKGROUND` is (a function argument whose effects become the caller's, result void); `[B_SERVE_HELD] = EF_SERVE` in `src/check_effects.c`; `BU_SERVE_HELD`, its case and the static assert's first term (`BU_SERVE_HELD == B_LAST`) in `src/rt_call.c`; `rt_serve_held` in `src/serve_workers.c` stores the closure in `sw_held_next` (beside `sw_back_next`), and `rt_serve_workers` moves it to `sw_held` as it moves `sw_back_next`.
- [X] T002 [P] Create `src/held_ws.c` (its header comment from research R1 to R8 and `#include "vo.h"`) and add it to `Makefile` wherever `src/held.c` is listed.
- [X] T003 [P] Create `tests/held_ws.py` after `tests/held.py`: `--quick`, `--group NAME`, `--demo` (start the chat program on a free port and print it), `--say PORT PATH` (a line client: stdin lines sent as text, received messages printed); a server helper from `events.VoServer`; a WebSocket client on `ws_peer.client_connect` with `send_text`, `send_binary`, `read_message(timeout)` (answering pings), `close(code)`; a many-client driver on `selectors` for thousands of sockets in one thread; an empty table of groups `hold`, `rooms`, `care`, `hostile`, `background`, `replay`, `one`, `speed`. Add area `held_ws` to `tools/quick.sh` (cases `held_ws held websocket serve_workers_steps doc`; scripts `doc_conformance.py std_names.py "held_ws.py --quick"`; files `src/held_ws.c|tests/held_ws.py`) and `"held_ws.py --quick"` beside `"held.py --quick"` in `Makefile`.

---

## Phase 2: Foundation (the library and the test registry)

**Goal**: every new item of `std.websocket` exists; under `vo test`, with no server, accepting and the operations work on the registry.

- [X] T004 [P] Golden cases in `tests/cases/held_ws/` (they fail until T008): `accept_test` (a test calls a handler that holds with topics `["room:a", "everyone"]`, text "ann" and one first message: 101 with `Vo-End: held`; `held_accepted()` has one `HeldAccept` with those fields and id value 1), `operations_test` (two `scripted_held` on `room:a`, one on `room:b`: `publish_held("room:a", m)` is `ok(2)`, `publish_held_except("room:a", m, first.id)` is `ok(1)`, `send_to` reaches only its id in `held_sent`; `join_topic` and `leave_topic` show in `held_state`; `close_held(id, 4000, "bye")` makes `held_state(id).closed` 4000 and later `send_to(id, m)` `err(HeldError.gone)`), `per_test` (two tests: the second starts empty, ids from 1), `message_fn_test` (a message function that publishes each text to the conversation's topics leaving out the sender, called with `scripted_held` and `Incoming.text("hi")`, then with `Incoming.ended(Ending.client_gone)`: the published messages and nothing for the end), `invalid` (every row of the contract's tables that needs no server: no topic, 17 topics, topics of 0 and 201 bytes and with `\n`, the same topic twice counted once, text of 1,001 bytes and with NUL, `max_held` -1 and 4097, `max_message` -1 and 16777217, first messages over 1 MiB, a bad handshake → the `ws_accept` answers; `publish_held` with an invalid topic or a message over 1 MiB, `close_held` with code 1005 or a 124-byte reason → `err(HeldError.invalid(...))`), `outside` (a plain program, not a test: `ws_hold` gives 500, `send_to` `err(gone)`, `publish_held` `ok(0)`).
- [X] T005 Add to `std/websocket.vo` per the contract: records `HoldOptions`, `HeldId`, `HeldConversation`, `HeldAccept`, `HeldState`; variants `Incoming`, `Ending`, `HeldError`; `held_error_text(e) -> str`; private `held_topic_problem`, `held_text_problem`, `hold_options_problem`; and `ws_hold`: the checks of `ws_accept` in the same order (factor the part of `ws_accept` up to the 101 answer into a private function both call, without changing what `ws_accept` answers), then `a` as lines (bound, largest message, protocol, text length then text, then the topics, duplicates removed) and `b` as the 101 answer followed by each first message framed by `frame_head` (server, unmasked), refused over 1 MiB; `__serve_hold(5, a, b)`: `ok(id)` → 101 with `Vo-End: held`; `err(why)` → the refusal answers of the contract (`busy` 503 with `Retry-After: 5`, `bytes after the request` 400, else 500). Doc comments with running examples on every exported item.
- [X] T006 Add the operations to `std/websocket.vo`: `send_to`, `publish_held`, `publish_held_except`, `join_topic`, `leave_topic`, `close_held` (validation in vo per the contract; frames built with `frame_head` and, for close, `close_payload`; then `__serve_hold` ops 6 to 10 with the id as decimal text in `a` and the topic, left-out id, code, reason or frame in `b` as lines; the result text "gone" → `err(HeldError.gone)`, a count → `ok(n)`); the test readers `scripted_held` (op 11), `held_accepted` (12), `held_sent` (13), `held_published` (14), `held_state` (15), each parsing the format T007 writes; and private `deliver[S, H](state: S, raw: str, f: fn(S, HeldConversation, Incoming) -> result[void] uses H) -> str uses H` that decodes a delivery (data-model.md "Delivery text") and returns "" or the error text. Then `serve_held` and `serve_held_background`: `__serve_held(fn(state, raw) => deliver(state, raw, on_message))`, then `http.serve_workers_bytes(...)` / `http.serve_workers_background(...)`. `ponytail:` comment on `serve_held`: one message function per server; per-route functions if programs need several kinds of conversation apart from topics.
- [X] T007 The registry in `src/held_ws.c` (R13): collected lists rooted in globals: conversations (id value, text, topics, closed code), accepted (id, text, topics, first frames), sent per id, published per topic (frames); `held_ws_test_reset()` called from `held_test_reset()` in `src/held.c`; functions for ops 5 to 15 under test, each returning the text `std.websocket` parses (one record per line group, lengths before bytes; frames returned as they were given, decoded back into `Message` by vo). Publish counts the registered open conversations on the topic minus a left-out id; operations on a closed or unknown id give "gone".
- [X] T008 Extend `rt_serve_hold` in `src/serve.c` to ops 5 to 15: under `vo test` with no server and not in a worker → the registry; outside a server and not under test: op 5 `err("no connection")`, ops 6 and 8 to 10 `ok("gone")`, op 7 `ok("0")`, ops 11 to 15 empty; ops 5 to 10 call `sv_not_in_task()` as ops 1 and 2 do. Accept the cases of T004; `make quick AREA=held_ws`.

**Checkpoint**: the golden cases of T004 pass; nothing else changed.

---

## Phase 3: User Story 1 - A conversation that costs no worker (P1) 🎯 MVP

**Goal**: a handler holds a conversation and returns; the server reads it; each message runs the message function in a worker; send and publish reach clients.

**Independent Test**: `python3 tests/held_ws.py --group hold --group rooms` (the story 1 part): 2 workers, 500 clients on `room`, `/health` answering, one line reaching all 500 once.

- [X] T009 [P] [US1] Write the programs inside `tests/held_ws.py`: `CHAT` (`websocket.serve_held`, workers from an argument; `GET /room/{name}` holds on `room:{name}` with the query's `user` as text and one first message "welcome"; `GET /health` answers "ok"; `GET /twice` holds twice and answers the second response's status; the message function: text "echo X" → `send_to` its own id "X", text "all X" → `publish_held` to each topic, "others X" → `publish_held_except` leaving itself out, "burst N" → N publishes numbered 1 to N, binary → echoed as binary; prints one line per delivery with the id and topics); max_held and max_message from arguments.
- [X] T010 [P] [US1] Fill group `hold` and story 1's part of `rooms` in `tests/held_ws.py` (fail until T018): scenario 1 (handshake, "welcome" first, `/health` answers while 20 are open, the handler's process free: 2 workers and 20 held still answer 10 `/health` at once); scenario 2 (the message function runs once per message with the right id, text and topics, text and binary); scenario 3 (one client sends 1 to 1,000 fast: delivered in order, none twice, while another client's messages are delivered meanwhile); scenario 4 (`all X` on `room:a` reaches every `room:a` client once and no `room:b` client; the count is printed); scenario 5 (`others X`); scenario 6 (`echo X` only to the sender, after an earlier publish); scenario 7 (2 workers, 100 idle held, `/health` throughput within 95% of none, median of 5); the independent test with 500 clients; `/twice` gives 500 for the second; a request with bytes after it gets 400. `--quick` uses small numbers.
- [X] T011 [US1] The kind column in `src/held.c`: `h_kind[HELD_MAX]` (0 free, 1 stream, 2 conversation); `held_add` takes the kind; `held_publish` skips rows that are not streams; `held_tick`, `held_service`, `held_close_all`, `held_child_close` and `held_drop` call `held_ws.c` for conversation rows (`hw_tick(i, now)`, `hw_ready_io(i, events)`, `hw_close_stop(i)`, `hw_forget(i)`); the bound counts rows of the asking kind; export what `held_ws.c` needs (`held_send`, `held_flush`, `held_drop`, the epoll descriptor and `held_ctl`) through `src/vo.h`.
- [X] T012 [US1] Rows of conversations in `src/held_ws.c` per data-model.md: the parallel arrays (`hw_gen`, `hw_text`, `hw_proto`, `hw_limit`, `hw_in`, `hw_parts`, `hw_part_kind`, `hw_queue`, `hw_queued`, `hw_queue_bytes`, `hw_busy`, `hw_ready_at`, `hw_heard`, `hw_closing`, `hw_end`, `hw_code`, `hw_received`, `hw_sent`); `hw_hold(fd, bound, limit, proto, text, topics, label, first, *id, **why)` (takes a row through `held_add` with kind 2, sets the generation, registers `EPOLLIN | EPOLLRDHUP`, queues `first`); `hw_id(i)` = row + 4,096 × gen and `hw_row(id)` (-1 for a free row or another generation).
- [X] T013 [US1] Reading in `src/held_ws.c` (R3): on `EPOLLIN` read at most 64 KiB per row per round with `MSG_DONTWAIT`; keep an incomplete frame in `hw_in` (allocated only while incomplete); apply the ported rules (unmasked, reserved bits, unknown opcode, fragmented or oversized control frame, a continuation without a start, a start inside a message → close 1002; text not UTF-8 → 1007; a message over `hw_limit` → 1009); unmask; ping → pong queued at once; pong → `hw_heard` only; close → answer with the same code (1000 for none), end `closed` with the code; fragments into `hw_parts`; a complete message calls `hw_queue_add(i, kind, bytes)` (until T016: count and drop it). Every frame sets `hw_heard`.
- [X] T014 [US1] The hold from a worker: op 5 in `rt_serve_hold` when `sw_in_worker()` sends `TW_HOLD` with a leading kind byte 2 (and `sw_hold_ask`'s spec 070 callers send kind 1); the answer adds 8 bytes of id after the grant byte. In `sw_messages` (`src/serve_workers.c`) `TW_HOLD` reads the kind: 2 → parse `a`, `sv_give(w->conn, &why)`, `hw_hold`, granted: `w->conn = -1`, `w->held = 1`, answer byte 1 and the id; refused: as spec 070 (bytes 2, 3, 4) and the connection left for the response. A server without a message function (`sw_held` 0) refuses kind 2 with byte 4. `rt_serve_hold` op 5 outside a worker with a connection being handled (`http.serve`) answers `err("no connection")`.
- [X] T015 [P] [US1] Group `hostile` part 1 in `tests/held_ws.py`: `ws_peer.hostile(True)` against `/room/h` of `CHAT`, each sequence on its own conversation: the close code each gives equals the code it gives against `ws_accept` in `tests/events.py`'s table; the server never ends; `/health` answers after each. Passes after T013 and T014 (messages are dropped until T016).
- [X] T016 [US1] Queue and ready list in `src/held_ws.c` (R4): `hw_queue_add` appends kind byte, length, bytes to `hw_queue`; a row with messages and not `hw_busy` gets `hw_ready_at` from `sv_stamp()` (a counter in `src/serve.c`, also stamped on each request when it becomes complete; `sv_oldest_stamp()` gives the oldest complete request's stamp or 0); `hw_ready_oldest() -> row` (`ponytail:` linear scan over used rows; a list when the table grows), `hw_take(i) -> Str *` (the next delivery text per data-model.md: id, text, topics, then `t`/`b` with the message or `e` with the end) setting `hw_busy`, `hw_delivered(i, ok, error)` clearing it and re-stamping when more wait.
- [X] T017 [US1] Dispatch and the worker's delivery in `src/serve_workers.c`: the request pipe header becomes `{number, length, kind}`; in the hand-out loop a ready worker gets the older of `sv_oldest_stamp()` and the oldest ready row's stamp (requests first on a tie), a delivery numbered from the same `number` counter with `w->delivering = id` and `w->state = W_BUSY`; `worker_run` reads the third word and for kind 1 calls `sw_held` with `{sw_state, raw}` through `rt_serve_call_n` (same recovery point and time limit as a request), then answers `TW_RESPONSE` with the ok byte (the closure's text "" and no runtime error) and the error text; the parent, for a delivering worker, calls `hw_delivered` instead of writing a response, and sets the worker free.
- [X] T018 [US1] Send and publish from a worker (R5): `TW_HELD_OP` in the enum; `sw_held_op(op, Str *a, Str *b, long *count) -> status` after `sw_publish` (answer: status byte, 8-byte count); in `sw_messages`, ops 6 (send: `hw_row(id)`, queue the frame) and 7 (publish: every conversation row holding the topic, except a left-out id; count) answered on `w->pair`; `rt_serve_hold` ops 6 and 7 use them in a worker. `hw_sent` counts. Groups `hold` and story 1's `rooms` pass; `make quick AREA=held_ws,held,events`.

**Checkpoint**: the MVP. A chat room needs no worker per user; ends and care are not done.

---

## Phase 4: User Story 2 - Moving conversations between rooms (P1)

**Goal**: join, leave, send by id, close by the program, one end call per conversation, ids never reused, failures close with 1011.

**Independent Test**: `python3 tests/held_ws.py --group rooms` (all of it).

- [X] T019 [P] [US2] Add to `CHAT` texts "join T", "leave T", "to ID X" (`send_to` another id, printing the result), "close CODE R" (closes itself), "fail" (returns `err("asked to fail")`), "crash" (a runtime error); the message function prints `ended <reason> <code>` for `Incoming.ended`. Fill the rest of group `rooms` (fails until T023): story 2's independent test (two in `lobby`, one asks, both moved to `match:1`, publishes to `lobby` no longer reach them, to `match:1` do; one disconnects; one end call with `client_gone` or `closed 1000`; the other told by the program); scenario 2 (`to` a live id reaches only it; `to` an ended id prints `gone`); scenario 3 (every end reason once, after the conversation's last message, nothing after it); scenario 4 (`close 4000 R`: the client gets 4000 R, the end is `closed_by_server`, later `to` that id is `gone`); "fail" and "crash" close with 1011 and end `closed_by_server`, other conversations untouched; ids differ across 2,000 holds on a server with `max_held` 1 (rows reused, ids not).
- [X] T020 [US2] Join, leave, close in `src/serve_workers.c` and `src/held_ws.c`: ops 8 and 9 edit the row's topics (at most 16; duplicates once) and answer done or gone; op 10 queues the close frame, sets `hw_closing`, marks the end `closed_by_server` with the code, and stops delivering further messages of that row (those queued are dropped); the socket is closed when the client's close arrives or 5 s pass (T026).
- [X] T021 [US2] Ends (R6): `hw_end_now(i, reason, code)` used by every ending path (client close, hang-up, too large, not reading, silence, close by the program, failure): closes the socket (after the close frame where one is due), drops the row from epoll, appends the end item to the row's queue; the row stays reserved until `hw_delivered` of the end item, then is freed with `gen + 1`. A row whose end item is delivered is not counted by publishes or the operations (`gone`).
- [X] T022 [US2] Failures (R7): `hw_delivered(i, 0, error)` for a message (not an end) logs `held_failed` (`request_id`, `id`, `error`) and calls `hw_end_now(i, "closed_by_server", 1011)` with a 1011 close frame; a failed end item is logged only.
- [X] T023 [US2] `rt_serve_hold` ops 8 to 10 in a worker through `sw_held_op`. Group `rooms` passes; `make quick AREA=held_ws`; `make STRESS=1` and the stress run of the cases.

---

## Phase 5: User Story 3 - The server looks after what it holds (P1)

**Goal**: pings, silence, not reading, flooding, too large, the bound, the stop, the log, the gauge, a worker lost while delivering, hostile programs.

**Independent Test**: `python3 tests/held_ws.py --group care --group hostile`.

- [X] T024 [P] [US3] Fill group `care` in `tests/held_ws.py` (fails until T030): an idle conversation gets a ping within 26 s and no delivery (full run only); a client that answers no ping and sends nothing is dropped as `client_gone` after 60 s (full run only); a client that never reads while `burst` fills it is dropped as `not_reading` past 1 MiB and 9 others received everything meanwhile; a client that sends 10,000 messages at once to a message function that sleeps 10 ms: the server's memory stays within 2 MiB of before, another client's messages are answered within 100 ms meanwhile, all 10,000 delivered in order; a message over `max_message` (an argument) closes with 1009 and ends `too_large`; with `max_held` 5 the 6th gets 503 `Retry-After: 5` and the handler's response is that 503; SIGTERM with 100 held: each client gets 1001 at once, 100 `held_ended` records with `end` `stopping`, no end calls printed, the stop as fast as with none; `/metrics` `http_conversations_open` equals held conversations plus held streams plus one `ws_accept` conversation (add `GET /own` to `CHAT`, a `ws_accept` echo, and `GET /live` holding an `sse.subscribe` stream); a worker killed with SIGKILL while delivering (a message "sleep 5000") closes that conversation with 1011, ends it `closed_by_server`, and every other conversation keeps working; each dropped conversation has one `held_ended` record with `request_id`, `id`, `ms`, `received`, `sent`, `end`, `code`.
- [X] T025 [P] [US3] Step case `tests/cases/serve_workers_steps/held_ws_stop/` after `held_stop/`: two conversations held, the stop signal, both closed with 1001, the `stopped` record, exit status 0.
- [X] T026 [US3] Liveness in `hw_tick(i, now)` (R8), called from `held_tick` once a second: a ping frame when nothing was written for 25 s; `client_gone` when `hw_heard` is 60 s old; a closing row whose client has not answered in 5 s is closed; the queued-output rules (30 s, 1 MiB → `not_reading`) are spec 070's and apply to conversation rows unchanged.
- [X] T027 [US3] Back-pressure (R4): when `hw_queued` reaches 64 or `hw_queue_bytes` 1 MiB, `held_ctl` drops `EPOLLIN` (keeps `EPOLLRDHUP`, and `EPOLLOUT` while output waits); `hw_delivered` restores it below both. A read that stops in the middle of a frame keeps `hw_in` as it is.
- [X] T028 [US3] The stop (FR-018): `held_close_all("stopping")` closes conversation rows through `hw_close_stop(i)` (a 1001 close frame written as far as the socket takes it, the socket closed, `held_ended` with `stopping`, no end item, the queue dropped); after the first stop signal `TW_HOLD` kind 2 is refused as busy, `TW_HELD_OP` answers status "stopping" (vo: `err(gone)`, publish `ok(0)`), and no more deliveries are handed out; deliveries in flight finish and their operations answer "stopping".
- [X] T029 [US3] The log and the gauge: `held_ended` written by `held_drop` for conversation rows with the fields of the contract (`rt_log_write`, level info); `held_failed` at warn; `sw_gauge` and its `serve` counterpart count held rows of both kinds.
- [X] T030 [US3] A worker lost while delivering (FR-020): in the "ended without a word" branch and the drain's cut-off in `src/serve_workers.c`, a worker with `w->delivering` calls `hw_delivered(row, 0, "the worker ended")` (which ends the conversation with 1011 per T022) and clears `w->delivering`; a replaced worker leaves other rows as they are. Group `care` and the step case pass; `make STRESS=1` and the stress run of the cases.
- [X] T031 [P] [US3] Group `hostile` part 2 (SC-010): hostile programs against `CHAT` with texts that make the message function do it: send to ids never given, ended, and of another generation; topics of 0, 200, 201 bytes, with CR, LF and NUL; 17 joins; texts of 1,000 and 1,001 bytes; messages of 1 MiB and one byte over; close codes 999, 1005, 1015, 4999, 5000 and a 124-byte reason; a message function failing on every message: only the contract's answers, close codes and error values; the server never ends; `/health` answers after each.

**Checkpoint**: stories 1 to 3 are what a one-instance chat or lobby needs.

---

## Phase 6: User Story 4 - Events from outside the conversations (P2)

**Goal**: the background function may send, publish, join, leave and close.

**Independent Test**: `python3 tests/held_ws.py --group background`.

- [X] T032 [P] [US4] Write `TICKER` inside `tests/held_ws.py` (`websocket.serve_held_background`; the background function publishes a counter to `tick` every 100 ms; the message function publishes each text to `tick` too) and fill group `background` (fails until T033): conversations on `tick` receive 1, 2, 3, … in order; with clients sending at the same time every conversation receives all messages, the same order for each (story 4's scenarios); the background function's operations on an ended id give `gone`; SIGTERM ends the server without waiting for it.
- [X] T033 [US4] In `sw_messages` for the background slot accept `TW_HELD_OP` (all five operations) as from a worker; `TW_HOLD` stays refused (byte 4). Group `background` passes.

---

## Phase 7: User Story 5 - Test, record and replay (P2)

**Goal**: recordings of servers with held conversations replay with no network; one worker gives the same results as several. (The story's test half was Phase 2.)

**Independent Test**: `python3 tests/held_ws.py --group replay --group one`.

- [X] T034 [P] [US5] Fill group `replay` (fails until T037): `vo run --record` of `CHAT` under a scripted load (holds granted and refused at a small `max_held`, messages, joins, sends to ended ids, a failing message, ends of every kind but the silence), then `vo replay` with the network off: same stdout, stderr and exit status; the same for `TICKER` with the background function printing each tick. `--quick`: 3 recordings; the full run: 100 with random delays (SC-009), compared as `tests/serve_workers.py` compares concurrent recordings.
- [X] T035 [P] [US5] Fill group `one`: `CHAT` with `--workers 1` runs story 1's and story 2's scenarios with small numbers and gives the same deliveries and results as with 2 workers (FR-021); `http.serve` programs are unaffected.
- [X] T036 [US5] Events in `src/vo.h` and `src/replay.c`: `EVK_HELD_ACCEPT` (39, "held_accept", name "request", ok with the id or err with the refusal), `EVK_HELD_DELIVERY` (40, "held_delivery", value the delivery text; starts a block as `serve_request` does), `EVK_HELD_OP` (41, "held_op", name the op, value status and count); `EVK_LAST` 41; the name table, the description tables (they must have rows up to 41), the writer's field rules beside `serve_hold`'s.
- [X] T037 [US5] Record and replay: `rt_serve_hold` records ops 5 to 10's results in the current block and a replay takes them (`rp_take`) without touching the table; `worker_run` writes `EVK_HELD_DELIVERY` at the start of a delivery's block (as `EVK_SERVE_REQUEST`) and its block goes through `sw_hold`'s ordered path with the delivery's number; `sw_replay` reads the next block's first event and calls `sw_answer` for a request or `sw_held` for a delivery (writing no HTTP reply for the latter). Groups `replay` and `one` pass; `tests/cross_replay.py` and `tests/recorded_tests.py --quick` unchanged.

---

## Phase 8: Polish

- [X] T038 [P] `std/web.vo`: `import std.websocket;` and `serve_app_held`, `serve_app_held_background` per the contract (as `serve_app` and `serve_app_background`: `check_routes`, then `websocket.serve_held` / `serve_held_background` with `handle_bytes`), doc comments with the address-error example of their siblings; a golden case in `tests/cases/held_ws/` for a route that holds through `web.on_request`; `tests/std_names.py` passes.
- [X] T039 [P] Group `speed` in `tests/held_ws.py` (outside `make test`): SC-001 (2 workers, 2,000 held, one publish to all: every client has it within 1 s), SC-002 (`/health` throughput with 2,000 idle at least 95% of with none, median of 9 paired rounds), SC-003 (the server process's resident memory grows by at most 16 KiB per conversation; print it beside the 615 KiB baseline), SC-004 (1,000 held, 100 senders at 10 messages a second, `echo`: median under 5 ms, p99 under 50 ms), SC-005 (200 clients in 20 rooms, 100,000 messages with `all`: each client exactly its room's messages once, each sender's in order), SC-006 (200 held: 10 never read, 10 flood, 10 vanish; the 170 get 10,000 publishes with none later than 1 s; the 30 handled as story 3 says, each dropped one with one end call and one log record), SC-007 (stop with 2,000 held within 1 s more than with none). Fix what fails.
- [X] T040 [P] `examples/match-lobby/` (SC-008): a service on `web.serve_app_held` with 4 workers: players connect to `/play?name=N` and wait in `lobby`; the message function pairs two waiting players (kept in SQLite with the open matches and their state), moves both to `match:ID`, and plays a two-player stone-taking game (a heap of 21; each turn takes 1 to 3; whoever takes the last loses), validating each move against the stored state; chat lines within a match go to `match:ID`; a player's end tells the opponent and records the result. `src/` with a pure core and a thin shell (structure standards W0701–W0706), tests of the core and of the message function with `scripted_held`, a recording in `recordings/demo.jsonl`, `sim.py` playing 500 simulated players to the end, a README after `examples/live-status/README.md`; served on port 8093.
- [X] T041 [P] `docs/reference.md`: rewrite the `std.websocket` row to name `ws_hold`, the operations and `serve_held` (R15), cutting the same number of words elsewhere and saying where in the change; `tests/ref_examples.py` (budget 15,200) and `tests/doc_examples.py` pass; `tests/cases/doc/all.out` and `all_json.out` accepted.
- [X] T042 [P] `site/docs/guide/`: on the events page a section on held conversations: a chat with rooms (accept, message function, `publish_held_except`), a lobby that moves players into a match (`join_topic`, `leave_topic`, ends), and the rule for choosing `ws_accept` instead. No spec numbers. `tests/site_examples.py` passes.
- [X] T043 [P] `docs/security.md` (the limits: 4,096 held rows, 1 MiB each way, 64 waiting messages, the times; topics and ids are the program's to hand out and the only authorization), `docs/roadmap.md` (the 071 row; "WebSocket rooms" done here; rooms with state and a tick loop next), `CHANGELOG.md`, one line under spec 063's first assumption in `specs/063-events/spec.md` and under spec 070's out-of-scope list pointing here.
- [X] T044 The feature's cases, `tests/held_ws.py --quick` and the example's tests on ARM64 and RISC-V under qemu, as quickstart.md section 5.
- [X] T045 `make test` once; then `specs/071-held-websockets/results.md` with each SC as met or not and how it was measured, the baseline numbers beside them, and the spec's status set to Implemented.

## Notes from the implementation

- T014: holds and operations travel as two new control kinds, `TW_HOLD_WS` and `TW_HELD_OP`, rather than
  a kind byte in spec 070's `TW_HOLD`, whose format is left as it was.
- `serve_held` takes a text handler (`fn(S, http.Request) -> http.Response`), as `serve_workers` does: a
  WebSocket handshake is text. `serve_held_bytes` and `serve_held_bytes_background` were added for bytes
  handlers; `web.serve_app_held` uses them.
- Conversation ids start at 1 (0 means "no one left out" in a publish); a message sent or published may
  be 1 MiB itself (the limit counts the message, not its frame).
- The ping rule changed (research R8): a ping goes to a client not heard from for 25 s, not to a
  conversation nothing was written to. The first rule dropped clients that only read a busy
  conversation after 60 s; the stress run found it. For the same reason a conversation's liveness is
  checked once a second even while output waits for its client (spec 070's streams skip that check).
- The stress run found one unrooted value: the fields of the `held_failed` log record.
- The programs `tests/held_ws.py` runs are inside it; golden cases are flat files in
  `tests/cases/held_ws/`. The step case `held_ws_stop` holds two conversations and publishes through a
  route: the step runner cannot send masked frames on an open connection.

## Dependencies

- Setup (T001–T003) → Foundation (T004–T008) → US1 (T009–T018) → US2 (T019–T023) → US3 (T024–T031).
- US4 (T032–T033) needs T018 (operations from a process) only.
- US5's recording (T034–T037) needs US1 and US2 (it records ends and failures); its background part needs T033.
- Polish needs everything; T039's SC-006 needs US3; T040 needs US2 and T038.

## Parallel opportunities

- T002 and T003 beside T001.
- T004 beside T005–T007 (cases against code).
- T009, T010 and T015 beside T011–T014.
- T019 beside T020–T022.
- T024, T025 and T031 beside T026–T030.
- T032 beside the end of US3; T034 and T035 beside T036.
- T038 to T043 beside each other.

## Implementation strategy

1. **MVP**: through T018. A chat room on one instance with hundreds of users; ends and care missing, so not for production.
2. **Rooms**: through T023: a lobby and matches can be written.
3. **Usable on one instance**: through T031.
4. **Complete**: background, recording, `std.web`, the example, docs, other architectures, results.
