# Contract: rooms with state and a tick loop

Additions to `std.websocket`; every serve form keeps its signature (research R3).

## Types

```vo
# A room on this server, by its name.
export record Room {
    name: str;
}

# What a room's call is about.
export variant RoomEvent {
    joined(HeldConversation);                          # a member joined (open_room's members, join_room)
    message { from: HeldConversation; message: Message; }   # a member sent a message
    left(HeldConversation);                            # leave_room, or a join to another room, took it out
    gone { who: HeldConversation; why: Ending; }       # its conversation ended (it is no longer held)
    tick { at_ms: int; skipped: int; }                 # the tick (its time; ticks skipped before it)
    closing(RoomEnd);                                  # the last call
}

# Why a room's last call is made.
export variant RoomEnd {
    closed;      # close_room
    stopping;    # the server stops (with a teardown, spec 072)
}

# What an operation on rooms can fail with.
export variant RoomError {
    invalid(str);   # a name, a period, a state over the limit, a member not held
    taken;          # an open room has this name
    full;           # the server holds its limit of rooms
    gone;           # no such open room; or no server runs
}

# Under vo test: a scripted room's members, its tick and whether it is open.
export record RoomState {
    members: list[HeldId];
    tick_ms: int;    # 0: no tick
    open: bool;
}
```

## Functions

```vo
# The message function with rooms (in main, before the serve call): members' messages, their ends,
# ticks, joins, leaves and closings go to on_room with the room's state, which returns the next one.
# 64 KiB of state per room (its transfer form), 1,024 rooms.
export fn with_rooms[S: json, C, H: effects, R: effects](
    on_message: fn(C, HeldConversation, Incoming) -> result[void] uses H,
    on_room: fn(C, Room, S, RoomEvent) -> result[S] uses R
) -> fn(C, HeldConversation, Incoming) -> result[void] uses H uses serve, R

# As with_rooms, with the limits: state_bytes 1,024 to 1,048,576; rooms 1 to 4,096.
export fn with_rooms_limited[S: json, C, H: effects, R: effects](
    on_message: fn(C, HeldConversation, Incoming) -> result[void] uses H,
    on_room: fn(C, Room, S, RoomEvent) -> result[S] uses R,
    state_bytes: int,
    rooms: int
) -> fn(C, HeldConversation, Incoming) -> result[void] uses H uses serve, R

# Opens a room: its name (1 to 200 bytes, no CR, LF or NUL; unique among open rooms), its first state,
# its members (each leaves any room it is in) and its tick (0: none; else 10 to 3,600,000 ms).
export fn open_room[S: json](name: str, state: S, members: list[HeldId], tick_ms: int) -> result[Room, RoomError] uses serve

export fn join_room(room: Room, id: HeldId) -> result[void, RoomError] uses serve
export fn leave_room(room: Room, id: HeldId) -> result[void, RoomError] uses serve
export fn close_room(room: Room) -> result[void, RoomError] uses serve
export fn set_tick(room: Room, tick_ms: int) -> result[void, RoomError] uses serve   # 0 stops it

# The text of a RoomError.
export fn room_error_text(e: RoomError) -> str

# Under vo test, outside a server: a room registered with these members (on its topic).
export fn scripted_room(name: str, members: list[HeldId]) -> Room uses serve
export fn room_state(room: Room) -> result[RoomState, RoomError] uses serve
# Under vo test: the rooms open_room opened, each with its first state.
export fn room_opened[S: json]() -> list[S] uses serve
```

A room is a topic: `publish_held(room.name, m)` reaches its members.

## Use

```vo
variant Game {
    waiting { seats: list[int]; }
    playing { heap: int; turn: int; idle_ticks: int; }
}

fn on_room(db: Db, room: websocket.Room, g: Game, e: websocket.RoomEvent) -> result[Game] uses serve, D {
    match e {
        case message(m) { ... return ok(Game.playing { heap: h - n, turn: 1 - t, idle_ticks: 0 }); }
        case tick(t) { ... }                       # a turn clock: a player who waits 30 ticks loses
        case gone(g2) { ... }                      # a player left: the other wins
        case closing(why) { try save(db, room, g); return ok(g); }
        ...
    }
}

fn main() -> result[void] uses serve("8093"), Storage {
    return web.serve_app_held("8093", 4, http.with_teardown(open_db, close_db), app(),
                              websocket.with_rooms(on_message, on_room));
}
```

## Errors at run time

| Case | Result |
|---|---|
| a room call whose state was made for another type | R0007 in that call ("this room's state was made for `T`, the room function takes `U`"); the call fails, the state stays |
| `open_room` with a state type no room function takes (no `with_rooms` in this server) | `err(invalid("this server has no room function"))` |
| a call returns a state over the limit | the call fails (`room_failed`, the size and the limit); the state stays |

## Log records and metrics

| Message | Level | Fields |
|---|---|---|
| `room_failed` | warn | `room`, `event` (`joined`, `message`, `left`, `gone`, `tick`, `closing`), `error` |
| `room_closed` | info (warn for `cut_off`) | `room`, `ms`, `calls`, `failed`, `skipped`, `end` (`closed`, `stopping`, `cut_off`) |
| `stopped` | as spec 072 | with a teardown and a room function, also `rooms`, `rooms_cut_off` |

Gauge: `http_rooms_open`.

## Runtime (internal)

- `__serve_rooms(f, state_bytes, rooms)`: the next server's room closure and limits.
- `__room_state(op, x) -> ...` in a generic frame: 1 encodes a value of the frame's `S` with its
  fingerprint, 2 decodes (R0007 on another fingerprint).
- `__serve_hold` operations 16 to 25 (research R7).
- Request kind 3: a room call (research R8).
- Recording event 45 `room_call`.
