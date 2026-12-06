# Research: WebSocket conversations the server holds

What the code is today (read for this plan):

- `src/held.c` (spec 070): the server process's table of held event streams: parallel static arrays
  for 4,096 rows, one epoll instance that `sv_round` polls as a single descriptor, a once-a-second
  pass (`held_tick`), queued output per row with the 30 s / 1 MiB drop, a test registry. A row is a
  connection the server writes to and only watches for hang-up; it never reads one.
- `src/serve_workers.c`: the parent gives the oldest complete request to a free worker over its request
  pipe (`{number, length}` then the bytes); the worker calls the server's closure (`fn(S, str) -> str`,
  built in vo by `serve_workers`) and answers `TW_RESPONSE` on its control pipe. `TW_HOLD` and
  `TW_PUBLISH` (spec 070) are answered on the worker's socket pair. The background function is a slot
  after the workers, registered by `__serve_background(f)` just before `__serve_workers`.
- `std/websocket.vo` (spec 063): the handshake check, the 101 answer and the frame rules are vo code;
  `ws_accept` takes the connection into the handler's worker (`__serve_take`) and runs `f` there. Frames
  are read by `read_frame`, `head_problem`, `size_of`, `assemble`, `parse_close`; `__ws` gives masking,
  SHA-1 and a clock.
- Recording: a request's inputs are one block in arrival order (`EVK_SERVE_REQUEST` starts it); a replay
  (`sw_replay`) runs blocks one at a time in one process.
- `docs/reference.md`: 15,198 of its 15,200-token budget.

Measured on 2026-12-05 (the spec's background): 63 conversations at most through `ws_accept`, about
615 KiB each; held streams under 1 KiB each, a publish to 1,000 in about 35 ms.

## R1. Who holds a conversation: the server process, in spec 070's table

**Decision**: a held conversation is a row of the held table with a kind (stream or conversation).
Both kinds share the descriptor array, the epoll instance, the queued output with its 30 s / 1 MiB drop
and the once-a-second pass. What only conversations need (reading, frames, the message queue, the id)
lives in parallel arrays of a new file, `src/held_ws.c`, indexed by the same row.

**Rationale**: spec 070 built and measured exactly the holding this needs (SC-001 to SC-006 met); the
new part is reading. One table means one bound on descriptors, one epoll set and one stop path.

**Alternatives**: a second table and epoll set (doubles code that works); a "conversation holder"
worker that takes descriptors as spec 063 does (a second event loop, and every send routed to it).

## R2. Accepting: the handshake in vo, the hold as one control message

**Decision**: `ws_hold` runs the checks `ws_accept` runs (handshake, origin, sub-protocol, options),
builds the 101 answer and the frames of the first messages in vo, and calls `__serve_hold` with a new
operation: the bound, the largest message, the identifying text and the topics in `a`, the answer and
frames in `b`. In a worker this is `TW_HOLD` with a kind byte; the server moves the connection into the
table, gives it an id, queues `b`, and answers the grant with the id (or the refusal as today: busy,
bytes after the request, no connection). The handler returns the 101 response with `Vo-End: held`.

**Rationale**: the handshake rules stay in one place (vo), as the spec 063 hostile table tests them; the
server process never builds HTTP. The order "101, first messages, then anything sent" holds because
one process writes.

## R3. Reading frames in the server process

**Decision**: `held_ws.c` reads what epoll reports readable (non-blocking, at most 64 KiB per row per
round so one client cannot hold the loop), keeps an incomplete frame in a per-row buffer that exists
only while a frame is incomplete, and applies the rules of `head_problem`, `size_of`, `assemble` and
`parse_close` as they are in vo, with the same close codes: unmasked frame, reserved bits, unknown
opcode, a fragmented or oversized control frame, a continuation without a start or a start inside a
message → 1002; text that is not UTF-8 (`utf8_validate`) → 1007; a message over the largest size
→ 1009. Pings get a pong at once; pongs and every frame count as a sign of life. A client's close is
answered with the same code and the socket closed after the answer is written.

**Rationale**: a held conversation has no worker to read it; the server must. The rules are small and
already written; porting them is cheaper than any way of calling vo from the server loop. The hostile
table of spec 063 (`ws_peer.hostile(True)`) runs against a held route and must give the codes it gives
against `ws_accept` (SC-010).

**Alternatives**: reading in vo by handing raw bytes to a worker per read (a worker per burst of bytes,
and frame state would have to travel); one reader worker for all conversations (the "holder" of R1).

## R4. Delivering client messages: a second kind of work for the same workers

**Decision**: a complete message is appended to its row's input queue (a kind byte, a length, the
bytes). A row with a waiting message and none being handled is on a ready list. The parent's dispatch
gives a free worker the older of the oldest complete request and the oldest ready conversation, by one
arrival counter stamped when a request completes or a message becomes deliverable; deliveries take
request numbers from the same counter, so recording blocks stay in arrival order (R10). The request
pipe's header gains a kind word (`{number, length, kind}`); a delivery's bytes are the conversation's
id, identifying text, topics and the message (or the end, R6), in a line format the vo wrapper reads.

The worker calls a second closure, `fn(S, str) -> str`, registered by `__serve_held(f)` before
`__serve_workers` (as `__serve_background`). `websocket.serve_held` builds it: it decodes the delivery
into a `HeldConversation` and an `Incoming`, calls the program's message function, and returns "ok" or
the error. The worker answers `TW_RESPONSE` as for a request; the parent sees the worker was delivering
and, instead of writing a response, takes the row's next message or, on a failure, closes the
conversation (R7).

Back-pressure: at 64 waiting messages or 1 MiB the row's epoll interest drops `EPOLLIN` (keeping
`EPOLLRDHUP`) until the queue is below both; the kernel's buffers then slow the client.

**Rationale**: FR-005, FR-006, FR-009. Workers stay as they are (one job at a time, a setup's state, a
time limit, replacement when they die); a message is a request without HTTP. One message per
conversation at a time is a flag per row. The decoding is vo, as `answer_text` decodes requests.

**Alternatives**: a separate pool of message workers (a second setting to size, idle workers while
requests queue); delivering several messages of one conversation in one call (breaks "one at a time"
for the program's code and complicates a failure in the middle).

## R5. What workers and the background function ask the server

**Decision**: one more control message kind, `TW_HELD_OP`, with an operation byte: send to an id,
publish to a topic (optionally leaving out an id), join, leave, close with a code and reason. vo builds
the frame bytes (server frames are unmasked; `frame_head` exists), so the server queues bytes it is
given. Each is answered on the asker's socket pair: a status byte (done, no such id, the server stops)
and, for a publish, the count. The asker waits for the answer, as for spec 070's publish.

**Rationale**: FR-010 to FR-012. One control pipe per process is read in order, so messages one process
sends arrive in order (FR-011), and "answers before the close" holds because the close comes later on
the same pipe. Waiting for the answer bounds what a fast sender can queue in the server.

## R6. Ends and ids

**Decision**: when a conversation ends (client close, hang-up, the 60 s silence, not reading, too
large, closed by the program, a failed delivery), the socket is closed (after a close frame where one is
due, waiting at most 5 s for the client's, as `close_socket` does) and an end item is appended to the
row's input queue. The row stays reserved until the end item was delivered, then is free. An id is the
row plus 4,096 × the row's generation, which grows each time the row is taken, so an id is never reused
within the server's run (as `std.sqlite`'s handles since bug sweep 2, finding 35). Operations on an id
whose row is free, or taken by a later generation, answer "no such id". On the stop, no end items are
made (spec assumption) and nothing waiting is delivered.

**Rationale**: FR-004, FR-007, the edge case "a stale id cannot reach a newer client".

## R7. Failures of the message function

**Decision**: an error value, a runtime error or the time limit (the same `--timeout` a handler has)
make the worker's answer a failure; a worker that dies while delivering is noticed as today. The
server logs it (`held_failed`: the id, the accept's request id, the error) and closes the conversation
with 1011, which makes its end item `closed_by_server`. A failure while delivering an end item is logged
and nothing else happens.

## R8. Liveness, once a second

**Decision**: `held_tick` gains, for conversation rows: a ping (an empty ping frame) when nothing was
received for 25 s and no ping was sent for as long; drop as `client_gone` when nothing was received for
60 s (the implementation first pinged after 25 s without writing: a client that only reads while messages
keep coming was then never asked and was dropped after 60 s, which the stress run showed); a closing conversation whose
client has not answered the close in 5 s is closed. Streams keep their comment and drop rules.

## R9. Topics, the bound and the gauge

**Decision**: a row's topics are kept as for streams; a publish of either kind compares only rows of its
kind (FR-013). The bound on held conversations is set per accept (1 to 4,096, default 1,000), counted
over conversation rows only; the table's 4,096 rows (and the descriptor limit, spec 070 R6) are the
ceiling for both kinds together. `http_conversations_open` is talking workers plus held rows of both
kinds.

## R10. Recording and replay

**Decision**: three event kinds, additions with the schema version unchanged:

- `held_accept` (39): in the accepting request's block: the id granted or the refusal.
- `held_delivery` (40): starts a delivery's block, as `serve_request` starts a request's: the delivery
  text (id, text, topics, message or end). A replay calls the message closure with it.
- `held_op` (41): in a block: an operation's kind and its answer (status, count). A replay returns it.

The background function's output is recorded as in spec 070. A replay holds nothing, opens no
connection and runs blocks one at a time in arrival order.

**Risk**: as for concurrent requests (spec 028), the arrival order across conversations is the run's,
and output lines of concurrent deliveries are compared as spec 028 compares them (SC-009).

## R11. The single-process server: one worker, not a third server

**Decision**: held conversations are served by `websocket.serve_held` (and `web.serve_app_held`) with
any worker count from 1; `http.serve` gets no message function. FR-021 is reworded in the spec: the same
results with one worker, messages handled one at a time in arrival order with requests.

**Rationale**: `http.serve` has no setup and no state type; a held variant of it would be a third
family of server functions for a case `serve_held` with 1 worker covers (one process answers, the
parent holds). `ws_accept` needs two workers because its handler keeps one; held conversations do not.
A replay is single-process in any case.

## R12. The library's shape

**Decision**: all new items are in `std.websocket` except the two `std.web` entry points (`std.http`
cannot name websocket types: `std.websocket` imports it). Proposed in
[contracts/held-websockets.md](contracts/held-websockets.md): `ws_hold`, `send_to`, `publish_held`,
`publish_held_except`, `join_topic`, `leave_topic`, `close_held`, `serve_held`, `serve_held_background`; for tests
`scripted_held`, `held_accepted`, `held_sent`, `held_published`, `held_state`; records `HoldOptions`,
`HeldId`, `HeldConversation`, `HeldAccept`, `HeldState`; variants `Incoming`, `Ending`, `HeldError`.
`std.web`: `serve_app_held`, `serve_app_held_background`. Names avoid `sse.publish` and the builtin
`join`, since no two std modules may export one name (`tests/std_names.py`).

`Incoming` is flat (`text`, `binary`, `ended`), so a message function is one `match`. `HeldId` is a
record, not an `int`, so an id cannot be confused with other numbers and is a map key.

**Alternatives**: one entry per layer with the background function as an `Option` (an `Option` of a
function with an effect parameter is a corner of the checker no program uses yet); the message function
per accept (it would have to be a top-level function without captures, a new check, and it could not
receive the worker's setup state with a checked type).

## R13. Tests: spec 070's registry, extended

**Decision**: outside a running server under `vo test`, `ws_hold` and `scripted_held` register a
conversation (ids from 1 per test); `send_to`, `publish_held`, `publish_held_except`, `join_topic`, `leave_topic` and
`close_held` act on the registry (publish counts the registered conversations on the topic, minus a
left-out one); the readers return what was recorded. Emptied when a test starts, with spec 070's.
Outside a server and outside a test, `ws_hold` answers 500 and the operations answer `gone` (publish:
`ok(0)`, as spec 070's publish).

## R14. One builtin more

**Decision**: `__serve_held(f)` registers the message closure for the next `__serve_workers` (as
`__serve_background`). Everything else is new operations of `__serve_hold`: 5 hold a conversation,
6 send, 7 publish, 8 join, 9 leave, 10 close, 11 to 15 the test registry.

## R15. The reference's budget

**Decision**: the `std.websocket` row is rewritten to name `ws_hold`, `serve_held` and the five
operations in the words it has now plus at most 30; the same number of words is cut from rows that
repeat the library pages (checked by `tests/ref_examples.py`). The guide's events page carries the
explanation.

## R16. How the criteria are measured

**Decision**: `tests/held_ws.py` (new, beside `tests/held.py`, sharing `events.VoServer` and
`ws_peer`) with groups `hold`, `rooms`, `care`, `hostile`, `background`, `replay`, `speed`, and
`--quick` for `make test`. Clients for the speed group use one thread with `selectors` (2,000 sockets;
threads would measure Python). SC-004's latency is from a client's send to its answer's arrival, with
100 senders at 10 messages a second among 1,000 held.
