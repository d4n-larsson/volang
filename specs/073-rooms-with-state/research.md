# Research: rooms with state and a tick loop

What the code is today (read for this plan):

- `src/held_ws.c` (spec 071): conversation rows of the held table. Each row has a queue of waiting
  messages (`hw_queue`: kind byte, length, bytes) with back-pressure at 64 messages or 1 MiB, a ready
  stamp (`hw_ready_at`, from `sv_stamp()`, when its head became deliverable), `hw_busy` while a worker
  handles one of its messages, and an end item as its last delivery.
- `src/serve_workers.c`: a free worker gets the older of the oldest complete request and the oldest
  ready conversation (`hw_ready_oldest`); a delivery is `{number, length, 1}` on the request pipe, run by
  the closure `__serve_held` registered (`sw_deliver`); operations from any process are `TW_HELD_OP`,
  answered on the socket pair (`hw_op`). Spec 072 added kind 2 (the teardown) and the stop's windows
  (requests, end calls, teardowns).
- Values cross processes in the transfer form of `src/task.c` (`task_encode`, `task_decode`, spec 016
  and 047): typed, compact, sharing preserved, R0015 for a function. `std.workers` gets the message types
  at run time from the generic function's frame (`((Frame *)cur_frame)->targs`).
- `T: json` (spec 029) is a bound the checker enforces at instantiation: scalars, `bytes`, lists,
  `map[str, V]`, records and variants, E0328 otherwise. It excludes functions and the ordered
  collections.
- Recording: deliveries are blocks started by `EVK_HELD_DELIVERY` with the delivery text; operations
  are `EVK_HELD_OP` with their answer; `sw_replay` runs blocks in order in one process.
- The 2026-12-05 measurement: collector pauses about 0.35 ms per MiB of long-lived data; a 5,000-entity
  tick 3 ms; spec 071's direct message function answers in 3.3 ms median, 6.5 ms p99 at 2,000 held.

## R1. Who holds a room's state: the server process, as bytes

**Decision**: the server process keeps each room's state as the bytes of its transfer form (a `Str`),
never as a vo value. A room call carries the bytes to a worker, which decodes them with the state type,
calls the room function, encodes what it returns and sends the bytes back; the server stores them if the
call succeeded and they fit the limit.

**Rationale**: the server process never runs program code and has no value of the program's type to
keep alive: only one string per room, so its collector's work is one object per room whatever the state
holds (300 rooms of 4 KiB: 1.2 MiB of strings, about 0.4 ms of pause by the measurement). Workers decode
a state, use it for one call and drop it, so their heaps stay as today. A failed call changes nothing
because nothing was replaced yet. The size limit is the length of the bytes, known without decoding.

**Alternatives**: a process per room (615 KiB each: 1,024 rooms would cost more than the conversations
they hold); keeping decoded values in a worker that owns the room (workers are interchangeable and
replaced on a crash; a room would die with its worker and pin it); JSON text (`to_json`/`from_json`:
several times larger and slower to parse than the transfer form, for no gain inside one program).

## R2. The state's type: `S: json`, checked by the checker

**Decision**: the room state type is a type parameter `S: json` of the library's room functions. The
bound gives FR-008 at check time (E0328 names what is not allowed). The transfer form, not JSON, is
what crosses (R1); the bound only says what may.

**Rationale**: an existing bound an agent already knows from `to_json`, with an existing diagnostic; no
new bound or rule. It excludes functions (which cannot cross) and the ordered collections (whose order is
a function).

**Alternatives**: a new bound (`S: data`) or E0314's rule applied to a parameter (new language surface
for the same set minus `bytes` keys); a runtime-only R0015 (FR-008 asks for `vo check`).

## R3. Giving the room function: a wrapper around the message function

**Decision**: one new function, `websocket.with_rooms(on_message, on_room)`, returns a message function.
When it is called (in `main`, before the serve call) it registers the room closure for the next server
(`__serve_rooms`, as `__serve_held` registers the delivery closure); the returned function is
`on_message` itself. Every form that takes a message function (`serve_held` and its `_bytes` and
`_background` forms, `web.serve_app_held` and its form) then serves rooms with no new serve function:

```vo
return websocket.serve_held("8094", 4, setup, fn(n, r) => handle(r), websocket.with_rooms(on_message, on_room));
```

**Rationale**: FR-005 and Principle V with the same shape spec 072 found for the teardown: six serve
forms take a message function, and a parameter for rooms would double them. The registration happens in
the process that forks the workers, so every worker has the closure.

**Alternatives**: a `serve_rooms` family (six more functions); a room function parameter on each form
(changes six signatures).

## R4. Which type the server's states have: the room function's, with a check

**Decision**: `with_rooms[S: json, C, H]` builds the room closure inside a generic frame whose type
argument `S` is the state type; the closure decodes and encodes with it. `open_room[S: json](name,
state, members, tick_ms)` encodes the initial state with its own `S`. Both write a 64-bit fingerprint of
the type's name (`ty_name(S)`, FNV-1a) before the bytes; a room call whose state was made for another
type fails with R0007 ("this room's state was made for `T`, the room function takes `U`") instead of
decoding wrongly.

Checked on 2026-12-06: a closure made in a generic function keeps that function's type arguments
(`src/vm.c`: `fn_closure_with(..., rt_targs(...))`, and a closure's frame takes `closure->targs`), so the
room closure, run later in a worker, still has `S`.

**Rationale**: a program has one state type (Q1), but `open_room` is called from many places, and the
checker cannot tie a call in a handler to the type given to `with_rooms` in `main`. The fingerprint costs
8 bytes per state and catches the mistake at the first call, with both type names.

## R5. Membership and the order of a room's calls

**Decision**:

- A conversation row gains `hw_room` (the room's index, or -1). While it is set, the row is not on spec
  071's ready list: its messages and its end are the room's events.
- Each queued message gets its arrival stamp (`sv_stamp()`, 8 bytes in the queue entry), so a room can
  take its members' messages in arrival order across members.
- A room has a small queue of its own events (join, leave, close; each with its stamp) and at most one
  pending tick (with the stamp of when it came due).
- A room is ready when it is not busy and has an event; its stamp is the oldest of: its own queue's head,
  its pending tick, and its members' head messages. The hand-out loop gives a free worker the oldest of
  the oldest request, the oldest ready conversation and the oldest ready room.
- One call per room at a time (`rm_busy`), as one delivery per conversation at a time.
- Spec 071's back-pressure is unchanged: each member's own queue is bounded, and its reading pauses.

`ponytail:` the oldest ready room is found by a scan over open rooms and, per room, over its members'
heads (rooms at most 4,096, members usually a few); an index ordered by stamp when servers hold many
large rooms.

**Rationale**: one stamp counter orders requests, deliveries and room events alike (spec 071's rule),
so a room's calls are in arrival order (FR-006) and fair against everything else. Keeping the messages
in their conversations' queues keeps the per-client bound and the reading pause exactly as tested.

## R6. Ticks

**Decision**: a room with a period P has `rm_next_tick`, a time from the monotonic clock. The serving
loop's poll waits at most until the earliest `rm_next_tick` (as `sv_wake_at` waits for the drain). When a
tick comes due: if the room has no pending tick and is not busy with a tick, it gets one (stamped now,
carrying the tick's time from `now_ms`'s clock and the skipped count so far); otherwise the skipped
count grows by one. `rm_next_tick` moves to the next multiple of P after now. Setting or clearing the
period (an operation) moves `rm_next_tick` to now + P, or clears it. P is 10 ms to 3,600,000 ms.

**Rationale**: FR-009's "skipped, not queued" is one pending tick per room; the skipped count tells the
program how much time passed without it. Multiples of P keep a steady rate after a slow call instead of
drifting. The tick's time travels in the call's text, so a replay gets the recorded times (FR-010)
without reading a clock.

## R7. Operations

**Decision**: new `__serve_hold` operations, answered as spec 071's (`hw_op` in the server, `TW_HELD_OP`
from a worker or the background process, the registry under `vo test`, recorded and replayed):
16 open (a: name and tick; b: members and the state bytes), 17 join, 18 leave, 19 close, 20 set the
tick, 21 to 25 the test registry's readers. `open_room` answers `ok(Room)` or a `RoomError`: `taken` (an
open room has the name), `full` (the limit of rooms), `invalid(what)` (a name of 1 to 200 bytes without
CR, LF or NUL, a period out of bounds, a state over the limit, a member not held), `gone` (no server).
Joining a member of another room is a leave there first (FR's edge case); every join and leave becomes
an event of the room.

## R8. Calls in a worker

**Decision**: a room call is request kind 3 on the request pipe; its text: the room's name, the state's
fingerprint and bytes, the event kind and its parts (a conversation as spec 071's delivery gives it; a
message; an end reason; a tick's time and skipped count; a close reason). The worker calls the room
closure; it answers `TW_RESPONSE` with 1 and the new state's bytes, or 0 and the error's text. The
parent checks the size (over the limit: a failed call with the size in the text), stores the bytes, and
frees the room for its next call. A worker lost during a room call (the existing branches) fails the
call; the room goes on.

## R9. Ends, closing and the stop

**Decision**:

- A member's connection end becomes the room's `gone` event (with spec 071's reason) and its row is
  freed after that call, as an end item's delivery frees it today.
- `close_room` queues the closing event; after the closing call the room's row is freed, its name may be
  reused, its members leave its topic and become ordinary held conversations again (messages they sent
  meanwhile go to the message function in order).
- At the stop of a server given a teardown (spec 072): conversations in no room get their end calls as
  today; each open room gets one closing event with reason `stopping`, handed out in spec 072's end-call
  window with the end calls; members get no end calls (their rows are closed with 1001 and freed with
  the room). Rooms not reached by the end of the window are counted. The `stopped` record gains `rooms`
  and `rooms_cut_off` when the server has a room function. Without a teardown rooms end with no call.

## R10. Records and the gauge

**Decision**: `room_failed` (warn: `room`, `event`, `error`) per failed call; `room_closed` (info:
`room`, `ms`, `calls`, `failed`, `skipped`, `end`: `closed`, `stopping`, `cut_off`) when a room ends; the
gauge `http_rooms_open` beside `http_conversations_open`.

## R11. Tests

**Decision**: a room function is an ordinary function, so a test calls it with a state and an event.
New readers on spec 071's registry: `scripted_room(name, members)` gives a `Room` (registered, its
members on its topic), `room_state(room)` gives its members, tick and whether it is open (after the
program's `join_room`, `set_tick`, `close_room`); `held_sent` and `held_published` already show what was
sent. `open_room` under `vo test` registers the room and its state (`room_opened` reads the states).

## R12. Recording and replay

**Decision**: a room call is a block started by a new event `room_call` (kind 45) whose value is the
call's text (state bytes, event, tick time and skipped count included); a replay runs the room closure
on it in its turn and compares nothing else: what the call did is in the block (its operations'
answers, its output). Room operations are `held_op` events with their answers (names `open`, `join`,
`leave`, `close`, `tick`). A replay holds no room and keeps no state: the recorded call texts already
carry each state.

**Rationale**: the same shape as deliveries (spec 071, R10). Carrying the state in each call's text makes
a replay independent of the server's bookkeeping, and the recording shows each state a room passed
through (for debugging a disputed match, the analysis's point).

## R13. Limits and their options

**Decision**: `with_rooms` uses 64 KiB per state and 1,024 rooms; `with_rooms_limited(on_message,
on_room, state_bytes, rooms)` sets them within 1 KiB to 1 MiB and 1 to 4,096. Static arrays of 4,096
entries hold the rooms (no buffer over 64 KiB each).

## R14. Where things go

| Part | File |
|---|---|
| rooms: table, events, ticks, readiness, operations, records, registry | `src/rooms.c` (new, about 500 lines) |
| membership, per-message stamps, members off the ready list, ends to rooms | `src/held_ws.c` |
| kind 3, dispatch of room calls, their answers, the stop's closing calls, the poll's tick deadline, the room closure | `src/serve_workers.c` |
| ops 16 to 25, recording, `__serve_rooms`, `__room_state` (decode, encode, fingerprint in a generic frame) | `src/serve.c`, `src/rt_call.c`, `src/check_expr.c`, `src/check_effects.c`, `src/vo.h`, `src/task.c` (fingerprint) |
| event 45 | `src/replay.c`, `src/vo.h` |
| `Room`, `RoomEvent`, `RoomEnd`, `RoomError`, `RoomState`, `with_rooms`, `with_rooms_limited`, `open_room`, `join_room`, `leave_room`, `close_room`, `set_tick`, `scripted_room`, `room_state`, `room_opened` | `std/websocket.vo` |

## R15. The reference budget

**Decision**: the `std.websocket` row gains "rooms (`with_rooms`, `open_room`, `join_room`, `set_tick`):
state kept by the server, a tick"; the words come from rewording elsewhere, as specs 071 and 072 did.
