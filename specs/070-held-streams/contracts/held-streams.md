# Contract: held streams

Names are final for the tasks unless the review of this plan changes them.

## `std.sse` (additions; nothing existing changes)

```vo
# What subscribe adds to the stream: headers for its head, and the bound on streams the server holds.
export record HeldOptions {
    headers: list[http.Header];   # as StreamOptions.headers
    max_held: int;                # 1 to 4096; 0: 1000
}

# What a test reads back: one subscribe.
export record Subscription {
    topics: list[str];
    first: list[StreamEvent];
}

# Answers request r with an event stream the server holds: the client gets the head and `first`,
# then every event published to one of `topics`. Returns at once.
export fn subscribe(
    r: http.Request,
    options: HeldOptions,
    topics: list[str],
    first: list[StreamEvent]
) -> http.Response uses serve

# Sends e to every stream the server holds on topic; how many that was.
export fn publish(topic: str, e: StreamEvent) -> result[int, StreamError] uses serve

# Under vo test, outside a server: the subscribes of this test so far, in order.
export fn subscribed() -> list[Subscription] uses serve

# Under vo test, outside a server: the events this test published to topic, in order.
export fn published(topic: str) -> list[StreamEvent] uses serve
```

### `subscribe` answers

| Case | The client gets | The handler gets |
|---|---|---|
| granted | the stream | 200, header `Vo-End: held` |
| the server holds `max_held` streams, or has no descriptors left | 503, `Retry-After: 5` | the same response |
| bytes after the request | 400 | the same response |
| outside a serving handler, connection taken already | — | 500 |
| invalid options, no topic, over 16, an invalid topic, an invalid first event, head and first events over 1 MiB | — (the handler's response is sent as any other) | 500 with the reason as text |
| under `vo test`, outside a server | — | 200, `Vo-End: held`; remembered |

### `publish` results

| Case | Result |
|---|---|
| taken by the server | `ok(n)`: n streams hold the topic |
| invalid topic; line break or NUL in the event's name or id; event text over 1 MiB | `err(StreamError.invalid(what))` |
| no server runs, not under `vo test` | `ok(0)` |
| the server is stopping | `ok(0)` |
| under `vo test`, outside a server | `ok(n)`: n subscribes of this test name the topic; remembered |

A topic: 1 to 200 bytes, no CR, LF or NUL.

## `std.http` (one addition)

```vo
# As serve_workers_bytes, and runs `background` (with its own setup's result) in a process of its
# own for as long as the server runs; when it returns or fails it is logged and started again.
export fn serve_workers_background[S, E: effects, F: effects, G: effects](
    address: str,
    workers: int,
    setup: fn() -> result[S] uses E,
    handle: fn(S, BytesRequest) -> BytesResponse uses F,
    background: fn(S) -> result[void] uses G
) -> result[void] uses serve, E, F, G
```

## `std.web` (one addition)

```vo
# As serve_app, with a background function (see http.serve_workers_background).
export fn serve_app_background[C, E: effects, F: effects, G: effects](
    address: str,
    workers: int,
    setup: fn() -> result[C] uses E,
    app: App[C, uses F],
    background: fn(C) -> result[void] uses G
) -> result[void] uses serve, E, F, G
```

(The effect lists are those of `serve_workers_bytes` and `serve_app` with `G` added; the tasks copy
them from the existing declarations.)

## What the server writes

Log records (level info; warn for `background_ended` with an error):

| Message | Fields |
|---|---|
| `stream_ended` | `request_id`, `ms`, `events`, `end` (`client_gone`, `not_reading`, `stopping`) |
| `background_ended` | `error` ("" when it returned ok), `ran_s`, `again_s` |

Metric: `http_conversations_open` counts held streams and `serve_events`/WebSocket conversations.

On the wire a held stream is spec 063's: the same head, events as `send_event` writes them, `:\n`
as the comment.

## Internal

`__serve_hold(op: int, a: str, b: str) -> result[str]`, effect `serve`; ops 1 subscribe, 2 publish,
3 subscribed, 4 published (research R11). `__serve_workers(workers, setup, answer, background)`
gains its fourth argument.
