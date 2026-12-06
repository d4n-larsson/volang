# Feature Specification: WebSocket conversations the server holds, not a worker

**Feature Branch**: `071-held-websockets`

**Created**: 2026-12-05

**Status**: Implemented

**Input**: User description: "Held WebSockets: conversations the server holds, not a worker (std.websocket
rooms). Today (spec 063) ws_accept keeps the handler, and so one serving process, busy for as long as the
conversation is open: at most 63 conversations per server (max_open 1..63, --workers at most 64), each a
forked worker process costing about 615 KiB (measured 2026-12-05: 100 clients, 63 accepted, 37 got 503;
echo round trip 2.9 ms p50, 12.5 ms p99). An online game, a chat or a collaborative editor needs hundreds
to thousands of open two-way conversations per instance, nearly all idle between messages. Spec 070
solved the same limit for one-way event streams: the server process holds the streams (1,000 at under
1 KiB each, one publish reaching all 1,000 in about 35 ms, bound 4,096). This spec gives WebSockets the
same model, two-way: a handler accepts the conversation and hands it to the server under topic names (a
room) and returns; the server holds the socket (handshake already done, pings and pongs, close
handshake, message size limit, dropping dead or non-reading clients, a bound, the gauge, the log, the
stop); each message a client sends is delivered to a handler the program names, which runs in a worker
like an ordinary request, one message at a time per conversation, in order, with the conversation's
identity and topics, and may answer that conversation, publish to topics (text or binary messages to
every conversation on a topic), or move the conversation between topics; the server's background
function (spec 070) may also publish; a conversation can be closed by the program. The same in the
single-process server and in tests (scripted conversations, what was sent to each topic), record and
replay. ws_accept is unchanged for a conversation a handler keeps itself. Out of scope: state shared
between handlers beyond topics (rooms holding game state, a tick loop: a later spec), UDP, publishing
across hosts, per-topic authorization beyond what the accepting handler decides, binary encodings."

Background: spec 063 gave a server WebSocket conversations and decided that each is held by the handler
that accepted it, in one serving process, for as long as it is open. Spec 070 found the same limit for
event streams and moved them into the server's own process, which already keeps every connection
between requests. WebSockets were left out of 070 ("the same holding, when a user needs it").

The need is now measured. On the development machine on 2026-12-05, a server at the largest worker
count (64) held 63 WebSocket conversations; the 64th to 100th clients got 503. Each conversation cost
about 615 KiB, because it is a whole process. The same machine's held event streams cost under 1 KiB
each, and one publish reached 1,000 of them in about 35 ms. The services that use WebSockets are the
ones with many people connected at once and little traffic each: multiplayer games (lobbies,
turn-based and casual real-time play), chat, shared documents and boards, live dashboards that also
take commands. For them 63 is not a tuning problem but a wall, and every conversation open is a
process that cannot answer ordinary requests.

A conversation differs from an event stream in one way that matters: the client talks too. Its messages
need code to run, and that code needs a serving process, but only for the moment a message is handled,
like a request. Between messages the conversation is idle and the server can keep it as it keeps a
held stream.

What this spec must keep:
- **Every existing program** behaves as before and compiles unchanged; `ws_accept` and its bound stay as
  spec 063 left them, for a conversation a handler keeps itself.
- **Principle III**: a recording replays to the same output and exit status with no network; timing
  enters only through named operations.
- **Principle V**: the smallest surface that covers the need. Topics, as in spec 070, are the only shared
  thing: no state kept per room, no presence lists, no tick loop (a later spec builds rooms with state
  on top of this one).

## User Scenarios & Testing *(mandatory)*

The users: AI coding agents writing a vo service that keeps many two-way conversations open (a game's
lobby and matches, a chat, a shared board), the people who review that service, and the people who
operate it.

### User Story 1 - A conversation that costs no worker (Priority: P1)

An agent writing a chat service accepts a WebSocket in a handler as before: it checks who asks and
which room they may join. Instead of looping in the handler, it hands the conversation to the server
under the room's topic, with a short text that identifies the user to later code, and a first message
(the room's recent lines). The handler returns and its process answers the next request. When the user
types a line, the server passes that one message to the program's message function in a worker; the
function sees which conversation it came from (its id, the user text, its topics) and publishes the line
to the room's topic. Everyone in the room receives it, including on conversations held by the server
while no worker was busy with them.

**Why this priority**: it removes the wall that was measured; with it alone, one instance holds a chat or
a game lobby for hundreds of users.

**Independent Test**: a server with 2 workers; 500 clients open a conversation on topic `room`; an
ordinary route still answers in its usual time; one client sends a line; all 500 receive it once, and
the sender's message function ran once.

**Acceptance Scenarios**:

1. **Given** a handler that accepts a request as a held conversation with topics and a first message,
   **When** a client opens the route, **Then** the client completes the WebSocket handshake, receives the
   first message, and the handler's process is free as soon as the handler returned.
2. **Given** a held conversation, **When** its client sends a text or binary message, **Then** the
   program's message function runs once in a serving process with that message and the conversation's
   id, identifying text and current topics.
3. **Given** one client that sends messages 1 to 1,000 quickly, **When** they are handled, **Then** the
   message function sees them in that order, one at a time for that conversation, none twice, none
   missing; messages of other conversations are handled meanwhile in other processes.
4. **Given** conversations held on topics `a` and `b`, **When** a message function publishes a message
   to `a`, **Then** every conversation on `a` receives it once, none on `b` does, and the publisher is
   told how many conversations it went to.
5. **Given** a publish that names the conversation it should leave out (the sender), **When** it is
   published, **Then** every other conversation on the topic receives it and the left-out one does not.
6. **Given** a message function, **When** it answers its own conversation, **Then** only that client
   receives the answer, after anything published to it before.
7. **Given** a server with W workers and 50 × W held conversations, all idle, **When** ordinary
   requests arrive, **Then** all W workers answer them, at the throughput of the same server with none
   held.

---

### User Story 2 - Moving conversations between rooms (Priority: P1)

An agent writing a game lobby keeps every waiting player on topic `lobby`. When a player asks to play,
the message function picks an opponent from what the program keeps (its database), moves both
conversations from `lobby` to `match:42`, and tells both. Their later moves are published to
`match:42` only. When the match ends, both are moved back. When a player's connection drops, the
program learns that this conversation ended, and why, so it can tell the opponent and record the result.

**Why this priority**: without moving conversations between topics and learning of their end, a game,
a chat with rooms or a board with sessions cannot be written; with it, the topic model covers them.

**Independent Test**: two clients in `lobby`; one asks for a match; both are moved to a new topic;
messages published to the old topic no longer reach them, to the new one do; one client disconnects; the
end is delivered once with the reason, and the other client is told by the program.

**Acceptance Scenarios**:

1. **Given** held conversations, **When** any message function, ordinary handler or the background
   function adds or removes topics of a conversation by its id, **Then** later publishes reach it by
   its new topics only, and the change counts from the moment the server took it.
2. **Given** a conversation id, **When** any of them sends a message to that one conversation, **Then**
   only that client receives it; for an id that is no longer held, the sender is told so, as a value.
3. **Given** a held conversation, **When** its client closes it, its connection drops, it is dropped by
   the server, or the program closes it, **Then** the message function receives one last call saying the
   conversation ended and why (`closed` with the client's code, `client_gone`, `not_reading`,
   `too_large`, `closed_by_server`), after every message of that conversation, and nothing after it.
4. **Given** the program closes a conversation with a code and reason, **When** it does, **Then** the
   client receives that close, the closing handshake is completed by the server, and later sends to that
   id report that it is no longer held.

---

### User Story 3 - The server looks after what it holds (Priority: P1)

An operator runs the service behind a proxy, with players on poor mobile connections. Idle
conversations must not be cut by the proxy; a phone that vanished must not be kept; a client that
stops reading must not delay the others; a client that sends faster than its messages are handled must
not fill the server's memory; the number held must be bounded, visible, and ended in order when the
service stops.

**Why this priority**: without it story 1 trades a known small limit for an unbounded one.

**Independent Test**: hold conversations, of which some clients disappear, one stops reading, one
floods messages and one answers no pings; publish steadily; observe pings, the dropped conversations,
the end calls, the gauge, the log lines and the stop.

**Acceptance Scenarios**:

1. **Given** a held conversation whose client sends nothing, **When** time passes, **Then** the server
   pings it every 25 seconds (whether or not messages go to it) and answers the client's pings; no
   message reaches the program for either.
2. **Given** a client that answers no ping and sends nothing for 60 seconds, **When** that time passes,
   **Then** the conversation is dropped as `client_gone`.
3. **Given** a client that takes nothing while messages are published to it, **When** 30 seconds pass
   or more than 1 MiB waits for it, **Then** it is dropped as `not_reading`; the other conversations on
   the topic received every message meanwhile, without delay.
4. **Given** a client that sends messages faster than they are handled, **When** 64 messages or 1 MiB
   of them wait for that conversation, **Then** the server stops reading from that client until they
   drop below; other conversations' messages are not delayed by it.
5. **Given** a message larger than the conversation's limit, **When** the client sends it, **Then** the
   conversation is closed with code 1009 and ends as `too_large`.
6. **Given** the bound on held conversations is reached, **When** another handler accepts one, **Then**
   the client gets 503 with `Retry-After`, the handler sees that answer as its response, and nothing
   is held.
7. **Given** held conversations, **When** the server is told to stop, **Then** each is closed with code
   1001 at once and logged as `stopping`; they do not delay the stop.
8. **Given** held conversations, held event streams and conversations kept by handlers, **When** the
   metrics are read, **Then** `http_conversations_open` is their sum.
9. **Given** a worker that ends unexpectedly while handling a message, **When** it is replaced,
   **Then** that conversation is closed with 1011 and ends as `closed_by_server`; every other held
   conversation is untouched.

---

### User Story 4 - Events from outside the conversations (Priority: P2)

A game service sends every player in a match a countdown, and a chat relays messages written through
another instance. The server's background function (spec 070) already runs beside the workers; it may
publish to topics, send to a conversation, move conversations and close them, as a message function
may.

**Why this priority**: a one-instance service whose events all come from its clients does not need it;
timers, queues and several instances do. It reuses what exists.

**Independent Test**: a background function that publishes a counter to topic `tick` every 100 ms; held
conversations on `tick` receive the numbers in order while their clients' messages are handled.

**Acceptance Scenarios**:

1. **Given** a background function that publishes to a topic held by conversations, **When** it runs,
   **Then** they receive its messages in the order published.
2. **Given** a background function and message functions publishing to the same topic, **When** both
   publish, **Then** every conversation on the topic receives all messages, in the order the server took
   them, the same order for every conversation.

---

### User Story 5 - Test, record and replay (Priority: P2)

An agent tests the accepting handler and the message function without a server or network: the test
calls the handler and reads what was held (topics, identifying text, first messages); it then calls the
message function with a scripted conversation and a message, and reads what was answered, what each
topic was sent, which topics changed and whether the conversation was closed. A reviewer replays a
recording of the running service and gets the same output.

**Why this priority**: Principles III and IV; stories 1 to 3 can be shown before it, but the feature is
not done without it.

**Independent Test**: a `vo test` that calls an accepting handler and a message function in its own
process and compares what each produced; a recording of story 2's lobby replayed with the network off.

**Acceptance Scenarios**:

1. **Given** a test that calls an accepting handler outside a server, **When** it runs, **Then** the
   handler gets the response it would get from a server that held the conversation, and the test can
   read the topics, identifying text and first messages.
2. **Given** a test that calls the message function with a scripted conversation, **When** it runs,
   **Then** the test can read the answers to that conversation, the messages published to each topic in
   order, the sends to other ids, the topic changes and a close, and each publish returned the number
   of scripted conversations on its topic.
3. **Given** `vo run --record` of a server with held conversations, message functions, publishes and a
   background function, **When** the recording is replayed, **Then** output and exit status equal the
   run's, no connection is opened, messages are handled one at a time in the recorded order, and each
   publish and send returns what it returned in the run.
4. **Given** a server with one worker, **When** handlers accept held conversations and clients send
   messages, **Then** the results are those of a server with several: requests and messages are handled
   one at a time, in the order they arrived. (Plan R11: the single-process `http.serve` takes no message
   function; one worker is the single-process case.)

---

### Edge Cases

- A topic name that is empty, longer than 200 bytes, or has a line break or NUL; more than 16 topics on
  one conversation; the same topic twice (counted once): as spec 070.
- An identifying text longer than 1,000 bytes or with a NUL: refused; the accept answers 500.
- Accepting outside a serving handler, twice for one request, or after the connection was taken by
  `ws_accept` or an event stream: the 500 answer of spec 063's "no connection".
- A request that is not a WebSocket handshake, from an origin not allowed, or with bytes after the
  request: the answers `ws_accept` gives (400, 426, 403) and nothing is held.
- A text message that is not UTF-8: closed with 1007 as spec 063, ends as `closed` with that code.
- Fragmented messages are put together before the message function sees them; control frames never
  reach it.
- A message function that returns an error value or stops with a runtime error: logged with the
  conversation id and the request id of the accept; the conversation is closed with 1011 and gets its
  end call, as `ws_accept` closes on an error.
- A message function that runs longer than the server's handler time limit: treated as a failing one.
- A publish of a message larger than 1 MiB: refused as an error value; nothing is sent.
- A send, topic change or close for an id that is no longer held (it ended meanwhile): an error value
  saying so, never a runtime error; it does not affect any other conversation.
- A topic change for a conversation while one of its messages is being handled: applied in the order the
  server takes it; the message function's view of the topics is the one at the moment its message was
  delivered.
- A message function that closes its own conversation: its answers already given are sent first, then
  the close; the end call follows, as for any close.
- A client that sends and never reads: its own messages are handled; what is sent to it waits up to the
  limits of story 3, scenario 3.
- More held conversations than the process may have open files: accepting is refused as busy (503) from
  the point where the server cannot hold one more connection, and ordinary requests keep working.
- The server stops while a message is being handled: the message function's sends and publishes are
  dropped without error; no end calls are made for conversations closed by the stop.
- Conversation ids are never reused within one run of the server, so a stale id cannot reach a newer
  client.

## Requirements *(mandatory)*

### Functional Requirements

**Accepting**

- **FR-001**: A handler of a running server MUST be able to accept its request as a WebSocket
  conversation that the server holds: it gives the accepting options of spec 063 (origins,
  sub-protocols, largest message), 1 to 16 topics, an identifying text and messages to send first; the
  client completes the handshake and receives those messages before anything published.
- **FR-002**: Accepting MUST return at once with the response the server's steps and request log see
  (status 101 and a marker that the conversation is held); the serving process MUST be free for the next
  request when the handler returns.
- **FR-003**: An accept that cannot be granted MUST answer the client itself and give the handler that
  answer: the answers of `ws_accept` for a bad handshake or origin, 503 with `Retry-After` at the bound,
  500 outside a serving handler or for invalid topics, text or options.
- **FR-004**: Each held conversation MUST get an id unique within the server's run, which the program
  can store (in its database or messages) and use later.

**Messages from clients**

- **FR-005**: The program MUST be able to give the server one message function. Each complete message a
  client of a held conversation sends MUST be passed to it in a serving process, with the conversation's
  id, identifying text and topics at the moment of delivery, and the message (text or binary).
- **FR-006**: The messages of one conversation MUST be handled one at a time, in the order the client
  sent them; messages of different conversations MAY be handled at the same time in different processes.
- **FR-007**: When a held conversation ends, for whatever reason except the server stopping, the message
  function MUST receive exactly one end call with the reason, after every message of that conversation
  was handled, and nothing after it.
- **FR-008**: A message function that fails (error value, runtime error, time limit, its process
  ending) MUST be logged, and its conversation closed with 1011; other conversations are not affected.
- **FR-009**: Messages waiting to be handled MUST be bounded per conversation (64 messages or 1 MiB)
  and for all conversations together (a quarter of the memory limit, as messages waiting to be sent);
  beyond that the server reads nothing more from that client until they drop below. A client not read
  for this reason is not dropped as silent.

**Sending, publishing, moving**

- **FR-010**: A message function, any handler of the server and the background function MUST be able to:
  send a text or binary message to one conversation by id; publish one to a topic, optionally leaving
  out one conversation; add and remove topics of a conversation by id; close a conversation by id with a
  code and reason. Each returns an error value for invalid input or an id no longer held, and publish
  returns the number of conversations it went to.
- **FR-011**: Messages sent by one process to one conversation, directly or through topics, MUST arrive
  in the order sent. Across processes the order is the one in which the server took them, the same for
  every conversation on a topic.
- **FR-012**: Sending and publishing MUST NOT wait for any client: a conversation that does not take its
  messages is the server's to drop (FR-015).
- **FR-013**: Publishing to topics MUST reach held event streams of spec 070 and held conversations
  separately: a topic of one kind is not a topic of the other. [Recorded as a choice under Assumptions.]

**Holding**

- **FR-014**: The server MUST keep held conversations alive: answer pings, ping a conversation whose
  client sent nothing for 25 seconds (at most once in 25 seconds), complete closing handshakes, and enforce the largest message (1009).
- **FR-015**: A held conversation MUST be dropped when its client has gone (no answer and no message
  for 60 seconds, or the connection closed), when the client took nothing for 30 seconds while something
  waited for it, or when more than 1 MiB waits for it. Dropping one MUST NOT affect another.
- **FR-016**: The number of conversations a server holds MUST be bounded by a number the program sets
  (1 to 4,096), 1,000 when it sets none; the bound is independent of the number of workers, of
  `ws_accept`'s bound and of the bound on held event streams. Held conversations and held event streams
  together are at most 4,096 per server (plan R9: one table).
- **FR-017**: Holding conversations MUST NOT take serving processes from ordinary requests while they
  are idle, and MUST NOT slow ordinary requests measurably (SC-002).
- **FR-018**: When the server is told to stop, held conversations MUST be closed with 1001 at once; they
  do not count as work to drain.
- **FR-019**: Each held conversation MUST be logged once at its end with the request id of its accept,
  its duration, the number of messages received and sent, and why it ended; the gauge
  `http_conversations_open` MUST include held conversations.
- **FR-020**: A worker ending or being replaced MUST leave every held conversation as it is, except the
  one whose message it was handling (FR-008).

**Single-process server, tests, recording**

- **FR-021**: Held conversations MUST work with any worker count from 1, with the same results; with one
  worker, requests and messages are handled one at a time in arrival order. The single-process
  `http.serve` takes no message function (plan R11).
- **FR-022**: Under `vo test`, outside a running server, accepting MUST succeed without a connection and
  be remembered; the message function MUST be callable with a scripted conversation; sends, publishes,
  topic changes and closes MUST be remembered and readable by the test, publish returning the number of
  remembered conversations on the topic. Each test starts with none.
- **FR-023**: `vo run --record` and `vo replay` MUST cover accepts (granted or refused), each message
  delivered with its conversation's id, text and topics, end calls, and the results of sends, publishes,
  topic changes and closes; a replay opens no connection and gives the run's output and exit status.

**General**

- **FR-024**: Every exported item MUST have a doc comment with examples that run. The guide MUST show a
  chat with rooms and a lobby that moves players into a match, and say when to use `ws_accept` instead;
  the reference stays within its token budget.
- **FR-025**: The feature MUST work on x86-64, ARM64 and RISC-V. Existing servers and tests MUST pass
  unchanged.
- **FR-026**: Failures MUST be error values, the documented HTTP answers or the documented close codes,
  never a runtime error in a handler or a hang of the server, whatever a client or the program sends.

### Key Entities

- **Held conversation**: one client's WebSocket connection, kept by the server after the handshake: its
  id, identifying text, topics, the request id of its accept, when it started, the messages waiting to
  be handled and those waiting to be written.
- **Conversation id**: a value naming one held conversation for the server's run; never reused.
- **Identifying text**: what the accepting handler attaches (a user id, a player name, a session); the
  only thing the message function learns about who is on the other end, besides the id.
- **Topic**: as in spec 070, a name conversations are held under; it exists while a conversation holds
  it. A room is a topic.
- **Message function**: the one function of the program that handles client messages and end calls of
  held conversations.
- **End reason**: why a held conversation ended (`closed` with the client's code, `client_gone`,
  `not_reading`, `too_large`, `closed_by_server`; `stopping` in the log only).

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A server with 2 workers holds 2,000 conversations at once; a message published to a topic
  all of them hold reaches every one within 1 second on the development machine.
- **SC-002**: With 2,000 conversations held and idle, the throughput of an ordinary route is at least 95%
  of the same server's with none held.
- **SC-003**: The server's memory grows by no more than 16 KiB per idle held conversation (today: about
  615 KiB).
- **SC-004**: With 1,000 conversations held and 100 of them each sending 10 messages per second, the time
  from a client's message to its answer is under 5 ms at the median and under 50 ms at the 99th
  percentile on the development machine (today's echo through `ws_accept`, at 63 conversations: 2.9 ms
  and 12.5 ms).
- **SC-005**: 100,000 messages from 200 clients in 20 rooms, each published to the sender's room: every
  conversation receives exactly the messages of its rooms, each once, each client's in the order sent.
- **SC-006**: Among 200 held conversations of which 10 never read, 10 flood messages and 10 vanish
  without closing, the other 170 receive 10,000 published messages with none later than 1 second; the
  30 are dropped or slowed as story 3 says, and each dropped one gets one end call and one log line.
- **SC-007**: A stop signal ends a server holding 2,000 conversations within 1 second beyond what it
  takes with none.
- **SC-008**: An example service in `examples/` (a lobby that pairs players into two-player matches of
  an original turn-based game, with chat in each match) runs 500 simulated players on one instance with
  4 workers, with no player refused, and its tests and a recorded session pass offline.
- **SC-009**: 100 recordings of a server with held conversations, room changes, failing message
  functions and a background function each replay to the output and exit status of their run with the
  network off.
- **SC-010**: The hostile WebSocket table of spec 063 and hostile programs (sends to ended ids, topics
  and texts at and over every limit, a message function that fails on every message) produce only the
  documented answers, close codes and error values.
- **SC-011**: Every doc example passes; the full suite passes on x86-64 and the feature's cases on ARM64
  and RISC-V.

## Assumptions

These were decided without asking and are listed for review; the first five shape the scope.

- **`ws_accept` stays.** A conversation a handler drives itself (a proxy to another WebSocket, a long
  computation that streams results) keeps a worker, with spec 063's bound. Held conversations are for
  conversations whose work happens per message.
- **One message function per server**, given when the server starts, not per route or per accept.
  Workers are separate processes, so the function must exist in all of them from the start; a program
  with several kinds of conversation tells them apart by topic or identifying text. (The plan may find a
  per-route form that keeps this property; the user-facing promise is the same.)
- **No state per room** (spec 073 adds rooms with state and a tick). A topic carries messages, not data:
  the program keeps game state, scores and
  membership lists in its database or a later spec's rooms. This spec's rooms are topics, and a game
  that needs a tick or authoritative in-memory state waits for that spec (2026-12-05 measurement: such
  state should stay small or in SQLite while the collector pauses grow with live memory).
- **Any process may address any conversation by id.** That is how a lobby moves the opponent too, and
  how the background function reaches players. The id is the capability: the program decides who learns
  which ids, as the accepting handler decides the topics.
- **End calls are part of the feature**, not optional: without them presence, matchmaking and
  disconnection handling cannot be written. No end calls are made when the server stops: the stop must
  stay fast (FR-018), and a program that must record state at stop does so in its own stop path.
  (Spec 072: a server given a teardown makes them, `Ending.stopping`, within `--drain`.)
- **A failing message function closes its conversation (1011)**, as `ws_accept` does when its function
  fails; a program that wants to survive bad input handles it and returns normally.
- **Topics of held conversations and of held event streams are separate** (FR-013): a publish names one
  kind. A program wanting both publishes twice. This keeps text events (`StreamEvent`) and WebSocket
  messages (text or binary) from being forced into one shape.
- **Fixed times and sizes**: the 25 s ping interval, the 60 s silence, the 30 s and 1 MiB not-reading
  limits, and the 64 messages or 1 MiB of waiting client messages are not options; the bound and the
  largest message are.
- **Nothing is stored for a topic or a conversation** beyond what waits to be written; a client that
  reconnects is a new conversation with a new id, and gets what the accepting handler sends first.
- **One host**, as spec 070; instances reach each other through a channel the application has and the
  background function.
- **Names are chosen in the plan** ([contracts/held-websockets.md](contracts/held-websockets.md)):
  `ws_hold`, `HeldId`, `send_to`, `publish_held`, `publish_held_except`, `join_topic`, `leave_topic`, `close_held`, test
  readers beside `scripted_socket`, and the message function given to `websocket.serve_held` and
  `web.serve_app_held` (with `_background` forms).
- **HTTP/1.1 upgrades only**, no compression extension (permessage-deflate), as spec 063.
- Out of scope: rooms that hold state, a tick loop, presence lists kept by the server, history per topic,
  publishing across hosts, UDP, binary encodings of messages, compression, per-topic authorization
  beyond the accepting handler and the program's use of ids, more than one message function.
