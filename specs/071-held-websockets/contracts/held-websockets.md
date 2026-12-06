# Contract: held WebSocket conversations

Names are final for the tasks unless the review of this plan changes them.

## `std.websocket` (additions; nothing existing changes)

```vo
# What ws_hold accepts: as AcceptOptions, with the bound on conversations the server holds.
export record HoldOptions {
    origins: list[str];     # as AcceptOptions.origins
    protocols: list[str];   # as AcceptOptions.protocols
    max_message: int;       # the largest message received: 0 means 1 MiB; at most 16777216
    max_held: int;          # 1 to 4096; 0: 1000
}

# A held conversation's id: unique for the server's run, never reused. A map key.
export record HeldId {
    value: int;
}

# What the message function is told about the conversation a message came from.
export record HeldConversation {
    id: HeldId;
    text: str;              # what the accepting handler attached (a user id, a player name)
    topics: list[str];      # its topics when the message was delivered
    protocol: str;          # the sub-protocol chosen at the handshake, or ""
}

# What arrives for a held conversation.
export variant Incoming {
    text(str);
    binary(bytes);
    ended(Ending);          # the last call for this conversation; nothing follows it
}

# Why a held conversation ended.
export variant Ending {
    closed { code: int; reason: str; }   # the client closed it (1005: no code), or broke the protocol (1002, 1007)
    client_gone;                         # the connection dropped, or 60 s without a sign of life
    not_reading;                         # the client took nothing for 30 s, or 1 MiB waited for it
    too_large;                           # a message over max_message (closed with 1009)
    closed_by_server;                    # close_held, or the message function failed (1011)
}

# What an operation on held conversations can fail with.
export variant HeldError {
    invalid(str);           # a topic, code, reason or message outside the limits
    gone;                   # the id is not held (it ended); or no server runs
}

# Answers request r as a WebSocket conversation the server holds: checks it as ws_accept does, sends
# the 101 answer and `first`, and returns at once (status 101, Vo-End: held). Messages from the client
# go to the server's message function (serve_held).
export fn ws_hold(
    r: http.Request,
    options: HoldOptions,
    topics: list[str],
    text: str,
    first: list[Message]
) -> http.Response uses serve

export fn send_to(id: HeldId, m: Message) -> result[void, HeldError] uses serve
export fn publish_held(topic: str, m: Message) -> result[int, HeldError] uses serve
export fn publish_held_except(topic: str, m: Message, left_out: HeldId) -> result[int, HeldError] uses serve
export fn join_topic(id: HeldId, topic: str) -> result[void, HeldError] uses serve
export fn leave_topic(id: HeldId, topic: str) -> result[void, HeldError] uses serve
export fn close_held(id: HeldId, code: int, reason: str) -> result[void, HeldError] uses serve

# Serves as http.serve_workers (a body that is not UTF-8 gets 400), and hands each message of a held conversation (and its end) to
# on_message in a worker, with that worker's setup result.
export fn serve_held[S, E: effects, F: effects, H: effects](
    address: str,
    workers: int,
    setup: fn() -> result[S] uses F,
    handle: fn(S, http.Request) -> http.Response uses E,
    on_message: fn(S, HeldConversation, Incoming) -> result[void] uses H
) -> result[void] uses serve, E, F, H

# As serve_held, with a background function (see http.serve_workers_background); it may use send_to,
# publish_held, join_topic, leave_topic and close_held.
export fn serve_held_background[S, E: effects, F: effects, G: effects, H: effects](
    address: str,
    workers: int,
    setup: fn() -> result[S] uses F,
    handle: fn(S, http.Request) -> http.Response uses E,
    on_message: fn(S, HeldConversation, Incoming) -> result[void] uses H,
    background: fn(S) -> result[void] uses G
) -> result[void] uses serve, E, F, G, H
```

### For tests (under `vo test`, outside a server)

```vo
# One ws_hold of this test.
export record HeldAccept {
    id: HeldId;
    text: str;
    topics: list[str];
    first: list[Message];
}

# A registered conversation's state now.
export record HeldState {
    topics: list[str];
    closed: int;            # 0 while open; else the code close_held gave
}

export fn scripted_held(text: str, topics: list[str]) -> HeldConversation uses serve
export fn held_accepted() -> list[HeldAccept] uses serve
export fn held_sent(id: HeldId) -> list[Message] uses serve        # what send_to and publishes gave it
export fn held_published(topic: str) -> list[Message] uses serve
export fn held_state(id: HeldId) -> result[HeldState, HeldError] uses serve
```

### `ws_hold` answers

| Case | The client gets | The handler gets |
|---|---|---|
| granted | 101, then `first` | 101, header `Vo-End: held` |
| not a WebSocket handshake, wrong version, origin not allowed | 400, 426 or 403 as `ws_accept` | the same response |
| the server holds `max_held` conversations, or has no row or descriptor left | 503, `Retry-After: 5` | the same response |
| bytes after the request | 400 | the same response |
| outside a serving handler, connection taken already, no message function given to the server | — | 500 |
| invalid options, no topic, over 16, an invalid topic, text over 1,000 bytes or with NUL, `first` over 1 MiB | — | 500 with the reason as text |
| under `vo test`, outside a server | — | 101, `Vo-End: held`; registered |

### Operation results

| Case | `send_to`, `join_topic`, `leave_topic`, `close_held` | `publish_held`, `publish_held_except` |
|---|---|---|
| taken by the server | `ok()` | `ok(n)`: n conversations got it |
| the id is not held | `err(gone)` | (a left-out id not held: ignored) |
| a topic outside the limits; a conversation's last topic left, or a 17th joined; a code not allowed to be sent (as `close_socket`); a reason over 123 bytes; a message over 1 MiB (its bytes, not the frame) | `err(invalid(what))` | `err(invalid(what))` |
| no server runs, not under `vo test`; the server is stopping | `err(gone)` | `ok(0)` |
| under `vo test`, outside a server | on the registry | `ok(n)` over the registry |

A topic: 1 to 200 bytes, no CR, LF or NUL (as spec 070); at most 16 per conversation.

## `std.web` (additions)

```vo
export fn serve_app_held[C, E: effects, F: effects, H: effects](
    address: str,
    workers: int,
    setup: fn() -> result[C] uses F,
    app: App[C, uses E],
    on_message: fn(C, websocket.HeldConversation, websocket.Incoming) -> result[void] uses H
) -> result[void] uses serve, E, F, H

export fn serve_app_held_background[C, E: effects, F: effects, G: effects, H: effects](
    address: str,
    workers: int,
    setup: fn() -> result[C] uses F,
    app: App[C, uses E],
    on_message: fn(C, websocket.HeldConversation, websocket.Incoming) -> result[void] uses H,
    background: fn(C) -> result[void] uses G
) -> result[void] uses serve, E, F, G, H
```

(The effect lists follow `serve_workers_bytes`, `serve_app` and their `_background` forms; the tasks
copy them from the existing declarations.)

## What the server writes

Log records:

| Message | Level | Fields |
|---|---|---|
| `held_ended` | info | `request_id` (of the accept), `id`, `ms`, `received`, `sent`, `end` (`closed`, `client_gone`, `not_reading`, `too_large`, `closed_by_server`, `stopping`), `code` |
| `held_failed` | warn | `request_id`, `id`, `error` |

Metric: `http_conversations_open` counts held conversations with held streams and the conversations
handlers keep.

On the wire a held conversation is RFC 6455 as spec 063 speaks it: the same 101 answer, unmasked server
frames, a ping after 25 s without a frame from the client, the close codes of the table in research R3.

## Internal

- `__serve_held(f)`: the message closure (`fn(S, str) -> str`) of the next `__serve_workers`.
- `__serve_hold(op, a, b) -> result[str]`: new operations 5 hold, 6 send, 7 publish, 8 join, 9 leave,
  10 close, 11 to 15 the test registry (research R14).
- Request pipe header `{number, length, kind}`: kind 0 a request, 1 a delivery.
- Control message `TW_HELD_OP`; recording events 39 `held_accept`, 40 `held_delivery`, 41 `held_op`.
