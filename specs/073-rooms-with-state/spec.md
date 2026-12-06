# Feature Specification: Rooms with state and a tick loop

**Feature Branch**: `073-rooms-with-state`

**Created**: 2026-12-06

**Status**: Implemented (SC-004's pause bound not met; ARM64 and RISC-V not run)

**Input**: User description: "Rooms with state and a tick loop. Today (vo 0.15.0) a server holds
thousands of WebSocket conversations (spec 071) on topics, and each message goes to one message function
in whichever worker is free; workers share nothing (forked processes), so a room's state (a match's
board, a lobby's seats, a shared document) must be read from and written to the program's database on
every message, under a transaction, and nothing happens in a room unless a message arrives: no turn
clock, no game step at a fixed rate, no autosave after a quiet period. Measured on 2026-12-05 (a game
tick with entities moving, a spatial grid rebuilt and a snapshot each tick): 1,000 entities take 0.5 ms
per tick (p99 2 ms), 5,000 take 3 ms (p99 9 ms); collector pauses grow with long-lived memory, about
0.35 ms per MiB, under 4 ms below 12 MiB, 162 ms at 463 MiB. Add rooms: a room is created by the program
(from a handler, the message function or the background function) with a name, an initial state value
of a type the program chooses, and optionally a tick period; held conversations join and leave rooms (a
room is also a topic, so publishing to it reaches its members); the program's room function is called
with the room's current state for each message a member sends, for each tick, for a member joining or
leaving, and once when the room is closed, and it returns the room's next state (and may send, publish,
move members, close the room or change the tick); calls for one room are made one at a time, in order
(ticks and messages interleaved in arrival order), while different rooms run side by side in the
workers; the state is kept by the server between calls, so no database round trip is needed per
message, and a call that fails leaves the state as it was (logged); the state has a size limit so that
collector pauses stay small; ticks are measured with the clock so a recording replays exactly; a slow
room skips ticks rather than queueing them (counted); at the stop (spec 072, with a teardown) each room
gets its closing call so the program can save it. The same with one worker, in tests (a scripted room:
call the room function with a state, a message or a tick, read what it sent and its next state) and in
record and replay. Existing programs and held conversations without rooms behave as today. Out of scope:
rooms across hosts, migrating a room between instances, state larger than the limit (keep it in the
database), binary message encodings, UDP, a physics or entity library, client prediction, changes to the
collector."

Background: the game-backend analysis of 2026-12-05 named three things a live session needs that vo
lacked: many connections per process, shared state per room with broadcast, and a tick loop. Spec 071
built the first and the broadcast (topics); its own assumptions left "rooms with state and a tick loop"
as the next step, and the roadmap names it next. Spec 072 made the stop orderly.

What a program writes today for a two-player match on spec 071: every message opens the database, reads
the match row, checks the move, writes the row back in a transaction, and publishes the result. That is
correct and survives any worker crash, but it costs a database round trip per message and leaves time
out of the game: a player who stops moving holds the match forever unless the other one sends something,
a board cannot be saved "after five seconds of quiet", and a game that steps 20 times a second cannot be
written at all.

A room changes two things. Its state stays in the server between messages, so a message is handled
against the state in memory, one at a time, with no transaction to write. And time enters the room as a
call of its own, the tick, in its turn with the messages.

The measurement bounds the design. Game work itself is cheap (5,000 entities in 3 ms per tick), but
every MiB the server keeps alive adds about 0.35 ms to the longest collector pause. Rooms are therefore
for state that is small (a board, seats, scores, positions), and the size limit is part of the feature,
not a detail; large data stays in the database, as today.

What this spec must keep:
- **Every existing program** compiles and behaves as before; held conversations that join no room are
  handled by the message function exactly as in spec 071.
- **Principle III**: a recording of a server with rooms replays to the same output and exit status with
  no network; time enters a room only through ticks, which the recording keeps.
- **Principle V**: one way to give a room state and time; rooms build on topics, held conversations and
  the stop of specs 071 and 072 rather than beside them.

## User Scenarios & Testing *(mandatory)*

The users: AI coding agents writing a vo service with live shared sessions (a game's matches, a lobby, a
shared board or document, an auction), the people who review it, and the people who operate it.

### User Story 1 - A room keeps its state between messages (Priority: P1)

An agent writing a two-player game creates a room when two players are paired, with the match's starting
state (the board, whose turn it is) and both players' conversations as members. Each move a player sends
reaches the program's room function with the room's current state; the function checks the move against
that state, publishes the result to the room, and returns the next state. No database is read or
written per move. When the match ends, the function saves the result and closes the room; the players
go back to the lobby.

**Why this priority**: it removes the database round trip and the transaction from every message, and
gives the program one place where a session's truth lives; with it alone, turn-based games, lobbies and
shared boards can be written in the obvious way.

**Independent Test**: two clients in a room whose state counts moves; client A sends 500 moves and client
B 500 moves interleaved; the room function sees every move once, one at a time, each with the state the
previous call returned; the final state counts 1,000; no call touched a database.

**Acceptance Scenarios**:

1. **Given** a handler, the message function or the background function, **When** it creates a room
   with a name, an initial state and members, **Then** the room exists, its members are on its topic,
   and the room function receives one join call per member before any message of theirs.
2. **Given** a room with state S, **When** a member sends a message, **Then** the room function runs
   once with S, that member's conversation and the message, and the state it returns is the state the
   next call receives.
3. **Given** messages from several members arriving at once, **When** they are handled, **Then** calls
   for that room are made one at a time, in arrival order, none twice, none missing; other rooms' calls
   run meanwhile in other workers.
4. **Given** a room call that returns an error value or stops with a runtime error, **When** it ends,
   **Then** the room's state stays what it was before the call, the failure is logged with the room's
   name, and later calls proceed.
5. **Given** a room, **When** the room function closes it, **Then** it gets no further calls except its
   closing call, its members leave its topic and stay held, and their later messages go to the message
   function again.
6. **Given** a member whose connection ends, **When** the end is handled, **Then** the room function
   receives one leave call for that member, with why it ended, and the member is no longer in the room.
7. **Given** a held conversation that is in no room, **When** it sends a message, **Then** the message
   function handles it as in spec 071.

---

### User Story 2 - Time passes in a room (Priority: P1)

An agent writing a game that steps 20 times a second creates the room with a tick period of 50 ms.
Every 50 ms the room function is called with the state and the tick, moves the entities, and publishes a
snapshot to the room. A turn-based game uses a slower tick (once a second) to end a turn that took too
long. A shared board sets a tick when it changes and clears it after saving, so it saves once after a
quiet period.

**Why this priority**: without it a session cannot react to time, which every real-time game and many
turn-based ones need; it is the other half of what the analysis found missing.

**Independent Test**: a room with a 50 ms tick and a function that increments a counter per tick; after
10 s the counter is between 195 and 200 and no two ticks overlapped; members' messages sent meanwhile
were each handled once, between ticks.

**Acceptance Scenarios**:

1. **Given** a room with a tick period P, **When** time passes, **Then** the room function receives a
   tick call about every P, each with the state the last call returned and the time of the tick.
2. **Given** a room whose calls take longer than P, **When** the next tick is due while a call runs,
   **Then** the tick is not queued behind it: missed ticks are skipped and counted, and the next tick
   call says how many were skipped.
3. **Given** a room, **When** its function sets, changes or clears the tick period, **Then** later ticks
   follow the new period (or stop), counted from the change.
4. **Given** a room with a tick and messages arriving, **When** both are due, **Then** they are handled
   in the order they became due, one at a time.
5. **Given** a room with no members, **When** ticks are due, **Then** it still ticks until the program
   closes it.

---

### User Story 3 - The server keeps rooms small and stops them in order (Priority: P1)

An operator runs a service with hundreds of rooms. Every room's state is bounded in size, so the server's
memory and collector pauses stay predictable; a room function that tries to keep more is refused, and
the room keeps its last good state. A gauge shows how many rooms are open; each room is logged when it
closes, with how long it lived, how many calls it had, how many failed and how many ticks it skipped.
When the operator stops the service (spec 072, with a teardown), each room gets its closing call, in
which the program saves what it must, before the workers' teardowns.

**Why this priority**: without the bound rooms trade a known database cost for unbounded memory and
pauses that freeze every match; without the closing call every deploy loses every session.

**Independent Test**: a room whose function grows its state past the limit: the call is refused, logged,
and the next call gets the last good state; 300 rooms with small states and a 50 ms tick run for a
minute with the longest pause between consecutive ticks of a room under the bound of SC-004; a stop with
a teardown gives each room exactly one closing call before any teardown.

**Acceptance Scenarios**:

1. **Given** a room call that returns a state larger than the limit, **When** it returns, **Then** the
   state is refused as a failed call (FR-012), the room keeps its previous state, and the log says the
   size and the limit.
2. **Given** the limit on the number of rooms reached, **When** the program creates another, **Then** it
   is told so, as a value, and nothing is created.
3. **Given** open rooms, **When** the server is stopped with a teardown, **Then** each room receives one
   closing call saying the server is stopping, after the end calls of conversations that are in no room
   and before the teardowns, within spec 072's end-call window; rooms whose closing call cannot be made
   in time are counted as cut off.
4. **Given** open rooms and no teardown, **When** the server stops, **Then** the rooms end without calls,
   as held conversations do without a teardown.
5. **Given** a room, **When** it closes for any reason, **Then** one log record says its name, duration,
   calls, failed calls, skipped ticks and why it closed; the gauge counts open rooms.

---

### User Story 4 - Test, record and replay (Priority: P2)

An agent tests its room function with `vo test`, without a server: it builds a scripted room with a
state and members, calls the room function with a message, a join, a leave, a tick or the closing call,
and reads the next state and what was sent and published. A recorded session of a server with rooms
replays offline to the same output, ticks included.

**Why this priority**: Principles III and IV; stories 1 to 3 can be shown before it, but the feature is
not done without it.

**Independent Test**: a test drives a room through joins, moves, ticks with skipped counts and its
closing call, and checks each state; a recording of a match with a 50 ms tick replays to the same output
and exit status with the network off.

**Acceptance Scenarios**:

1. **Given** a test, **When** it creates a scripted room and calls the room function, **Then** it gets
   the next state and can read what each member was sent and what was published to the room.
2. **Given** a recording of a server with rooms and ticks, **When** it is replayed, **Then** each room
   call runs again in its recorded order with the recorded tick times and skipped counts, and the output
   and exit status are the run's.
3. **Given** one worker, **When** the scenarios of stories 1 to 3 run, **Then** the results are the same
   as with several, calls handled one at a time.

---

### Edge Cases

- **A member sends while its room's call runs**: the message waits in the room's turn; spec 071's
  back-pressure (64 messages or 1 MiB per conversation) still applies.
- **A conversation joins a second room**: it leaves the first (a leave call there) before it joins the
  second; a conversation is in at most one room.
- **The room function moves a member to another room**: a leave call in the first, a join call in the
  second (the two rooms' calls run side by side, so which comes first is not fixed); the member's later
  messages go to the second.
- **A room is closed while calls wait**: waiting messages of its members go to the message function in
  their order; waiting ticks are dropped.
- **A worker is lost during a room call**: the call counts as failed; the state stays as before; the room
  goes on with the next call in a new worker.
- **Two rooms with the same name**: the second creation is refused as a value; names are unique among
  open rooms and may be reused after a room closes.
- **A tick period below the allowed minimum or above the maximum**: refused as a value.
- **A room's closing call fails**: logged; the room is closed anyway.
- **The room function publishes to its own room**: every member receives it, the sender too unless left
  out (spec 071's `publish_held_except`).
- **A room whose state did not change**: the call still counts; nothing is copied that need not be.

## Requirements *(mandatory)*

### Functional Requirements

**Rooms**

- **FR-001**: Any handler, the message function, the room function and the background function MUST be
  able to create a room with a name, an initial state, members (held conversations) and an optional tick
  period; the answer is a room value naming it, or why it was refused (a name in use, the limit of open
  rooms, a state over the size limit, a period out of bounds, a member that is not held).
- **FR-002**: A room MUST also be a topic: publishing to the room's name reaches its members, through
  spec 071's operations.
- **FR-003**: Any of the functions of FR-001 MUST be able to add a held conversation to a room, remove
  one, close a room, and set or clear its tick period, by the room's name; operations on a room that is
  not open are answered so, as values.
- **FR-004**: A held conversation MUST be in at most one room. While it is in a room its messages and its
  end go to the room function, not to the message function (a message is handled against the room's state
  or not at all; a program that wants both calls its message function's code from the room function).

**Calls**

- **FR-005**: The program MUST give the server one room function, with one state type for all its rooms
  (several kinds of room are one variant type, told apart by its cases). It is called with the room's name, its current state and what happened: a member joined,
  a member sent a message (text or binary), a member left (with spec 071's end reason), a tick (its time
  and the number of ticks skipped before it), or the room closes (closed by the program, or the server
  stopping). It returns the next state.
- **FR-006**: Calls for one room MUST be made one at a time, in the order their events became due;
  calls for different rooms MUST be able to run at the same time in different workers.
- **FR-007**: The state a call returns MUST be the state the next call of that room receives; the server
  MUST keep it between calls.
- **FR-008**: The state type MUST be one a value of which can be passed between processes (no functions,
  as task results today); a program whose room state type cannot MUST be refused by `vo check`.

**Time**

- **FR-009**: A room with a tick period P MUST receive tick calls about every P, P between 10 ms and
  1 hour; a tick that comes due while a call of the room runs or waits MUST NOT be queued: it is skipped,
  and the next tick call carries how many were skipped.
- **FR-010**: Tick times MUST come from the clock, as `now_ms` does, so a recording keeps them and a
  replay gives them back.

**Bounds and failures**

- **FR-011**: A room's state MUST be at most 64 KiB, measured as the bytes of the value passed between
  processes; a server MUST hold at most 1,024 open rooms. Both limits MAY be set lower or higher by the
  program within bounds the plan fixes (state at most 1 MiB, rooms at most 4,096).
- **FR-012**: A call that returns an error value, stops with a runtime error, exceeds the time limit,
  returns a state over the limit, or whose worker is lost MUST leave the state as it was, MUST be logged
  (record `room_failed`: room, event, error), and MUST NOT stop the room.
- **FR-013**: Each room MUST be logged once when it closes (record `room_closed`: name, duration, calls,
  failed calls, skipped ticks, why it closed), and the server MUST expose the number of open rooms in
  its metrics.

**The stop**

- **FR-014**: At the stop of a server given a teardown (spec 072), each open room MUST receive one closing
  call saying the server is stopping, after the end calls of conversations in no room and before the
  teardowns, within spec 072's end-call window; members of rooms get no end calls of their own; rooms
  not reached in time are counted as cut off in the `stopped` record. Without a teardown rooms end
  without calls.

**Tests and recording**

- **FR-015**: Under `vo test`, a test MUST be able to create a scripted room (name, state, members),
  call the room function with any event of FR-005, and read the next state, what each member was sent
  and what was published to the room.
- **FR-016**: `vo run --record` and `vo replay` MUST cover room creation and operations with their
  answers, every room call with its event (ticks with their time and skipped count) in its order, and the
  closing calls at the stop; a replay gives the run's output and exit status with no network.
- **FR-017**: Rooms MUST work with any worker count from 1 with the same results.

**General**

- **FR-018**: Every exported item MUST have a doc comment with examples that run. The guide MUST show a
  turn-based match in a room (with a turn clock by tick) and a real-time room with a fixed tick, and say
  when to keep state in the database instead; the reference stays within its token budget.
- **FR-019**: The feature MUST work on x86-64, ARM64 and RISC-V; existing programs, tests and recordings
  MUST pass unchanged.

### Key Entities

- **Room**: a named place on the server with a state, members and an optional tick period; also a topic.
- **Room state**: a value of the program's type, at most the size limit, kept by the server between
  calls and changed only by what the room function returns.
- **Member**: a held conversation (spec 071) in a room; in at most one room at a time.
- **Room function**: the program's function that receives a room's events with its state and returns the
  next state.
- **Event**: what a call is about: join, message, leave, tick (time, skipped count), close (by the
  program, or the server stopping).

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A two-player match of 1,000 moves in a room runs with no database access per move; every
  move is seen once, in order, with the state the previous move returned (story 1's independent test).
- **SC-002**: The time from a member's message to the answer the room function sends is under 5 ms at the
  median and under 50 ms at the 99th percentile with 200 rooms of 5 members each, every member sending 5
  messages a second, on the development machine (spec 071's direct message function: 3.3 ms and 6.5 ms).
- **SC-003**: A room with a 50 ms tick receives between 195 and 200 ticks in 10 s while idle, and at least
  190 with members sending 20 messages a second; skipped ticks are reported exactly.
- **SC-004**: 300 rooms with 4 KiB states and a 50 ms tick run for a minute on 4 workers with no room's
  interval between consecutive ticks over 100 ms, and the server's longest collector pause under 10 ms.
- **SC-005**: A program that grows a room's state past the limit, fails in a call, or loses a worker in
  a call keeps the room's previous state each time, with one `room_failed` record each.
- **SC-006**: At a stop with a teardown, 300 open rooms each receive exactly one closing call before any
  teardown, within 5 seconds.
- **SC-007**: `examples/match-lobby` keeps each match's state in a room instead of a table, with a turn
  clock by tick (a player who does not move in 30 s loses); 500 simulated players complete 250 matches
  with no database access per move, and its tests and recording pass offline.
- **SC-008**: 50 recordings of servers with rooms, ticks, joins, leaves and failing calls replay to their
  run's output and exit status with the network off.
- **SC-009**: Every doc example passes; the full suite passes on x86-64 and the feature's cases on ARM64
  and RISC-V; programs without rooms behave as before.

## Assumptions

Decided with the user on 2026-12-06: one room function and one state type per server; kinds of room are
cases of a variant (Q1).

- **A room's state is the program's, kept by the server, and passed whole to each call.** The cost of a
  call grows with the state's size, which is one more reason for the limit; state that must outlive the
  process (scores, results) is saved by the program to its database, typically in the closing call.
- **The state is lost if the server process ends without a stop** (a crash, a second signal), as a
  conversation is; a program that cannot lose a session saves it as it goes, as today.
- **64 KiB per room and 1,024 rooms** keep the state the server holds under 64 MiB in the worst case and,
  by the 2026-12-05 measurement, far less in practice (300 rooms of 4 KiB: about 1.2 MiB, under 1 ms of
  pause); the plan may adjust the defaults within the bounds of FR-011.
- **Ticks between 10 ms and 1 hour**: 100 Hz is more than the analysis's 20 to 60 Hz games need; a
  period of an hour covers turn clocks and autosaves.
- **One instance**: rooms live in one server process, as held conversations do; a session that must
  survive moving between instances is out of scope.
- **Members get no end calls of their own at the stop**: the room's closing call stands for them, so a
  stop with 4,000 players in 1,000 rooms makes 1,000 calls, not 5,000.
- **Names are chosen in the plan**: the room value, the create, join, leave, close and tick operations,
  the room function's place in the serve forms (as `serve_held` took the message function), the event
  variant, the records and the test functions.
- Out of scope: rooms across hosts, migrating a room, state over the limit, persistence of rooms by the
  server, binary encodings, UDP, a physics or entity library, client prediction, changes to the collector,
  rooms of held event streams (spec 070), a room's own timers other than its tick.
