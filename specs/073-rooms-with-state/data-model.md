# Data model: rooms with state and a tick loop

## In the server process (`src/rooms.c`)

Parallel static arrays of 4,096 entries (each at most 32 KiB), pointers in arrays of their own.

| Field | Meaning |
|---|---|
| `rm_gen` | the row's generation (a closed room's row is reused; operations name rooms by name) |
| `rm_name` | the room's name (`Str`) |
| `rm_state` | its state: an 8-byte type fingerprint, then the transfer form (`Str`) |
| `rm_tick`, `rm_next_tick` | the period in ms (0: none); when the next tick is due (monotonic ms) |
| `rm_tick_at`, `rm_skipped` | the pending tick's time (`now_ms` clock) and stamp, 0 while none; ticks skipped since the last tick call |
| `rm_events` | its own events waiting (join, leave, gone, closing: kind, conversation id, end reason, stamp) |
| `rm_busy` | a worker runs one of its calls |
| `rm_members` | how many conversation rows point at it |
| `rm_started`, `rm_calls`, `rm_failed`, `rm_skipped_all` | for `room_closed` |
| `rm_closing` | its closing event is queued: no more joins; its ticks stop |
| `rm_limit_bytes`, `rm_limit_rooms` | the server's limits (`with_rooms_limited`) |

## In a conversation row (`src/held_ws.c`)

| Field | Change |
|---|---|
| `hw_room` | new: the room's row, or -1. While set, the row is off spec 071's ready list |
| `hw_queue` | each entry gains its arrival stamp (8 bytes) |

## A room's life

```text
open_room ──▶ open ──close_room / stop with a teardown──▶ closing (one last call) ──▶ free (name reusable)
               │                                            
               ├─ join / leave / member gone ─▶ events (each one call)
               ├─ member message ─▶ a call (in arrival order with the rest)
               └─ tick due ─▶ one pending tick (or skipped += 1)
stop without a teardown, or the closing call cut off at the window's end ──▶ free, no call
```

A room is ready when it is not busy and has an event, a pending tick, or a member with a waiting message;
its stamp is the oldest of those.

## A room call (request kind 3)

Text, lines then bytes: the room's name; the state (length, fingerprint and bytes); the event kind
(`joined`, `message`, `left`, `gone`, `tick`, `closing`); for a member event the conversation as spec 071's
delivery text gives it, then the message (kind, bytes) or the end (spec 071's end lines); for a tick its
time and skipped count; for a closing its reason. The answer (`TW_RESPONSE`): 1 and the next state's
bytes (fingerprint first), or 0 and the error's text.

## In vo (`std/websocket.vo`)

`Room`, `RoomEvent`, `RoomEnd`, `RoomError`, `RoomState` (contracts/rooms.md); the room closure built by
`with_rooms`: decode the call text, decode the state (`__room_state(2, ...)`), call `on_room`, encode the
result (`__room_state(1, ...)`).

## Recording (`src/replay.c`)

| Kind | Name | Value |
|---|---|---|
| 45 | `room_call` | starts a room call's block: the call's text (state, event, tick time and skipped count) |

Room operations are `held_op` events (names `open`, `join`, `leave`, `close`, `tick`).

## Under `vo test` (spec 071's registry, `src/held_ws.c`)

Rooms registered by `scripted_room` and `open_room`: name, members, tick, open, and for `open_room` the
first state's bytes (`room_opened`).
