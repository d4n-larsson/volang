# Data model: Event streams the server holds

## In the server process (`src/held.c`)

**Held stream** (one row of the table, `HELD_MAX` 4,096; research R4)

| Field | What | Rules |
|---|---|---|
| fd | the client's connection, non-blocking, registered with the epoll descriptor | closed when the row is freed |
| topics | 1 to 16 names joined with `\n` | each 1 to 200 bytes, no CR, LF or NUL; duplicates removed |
| label | the subscribing request's `X-Request-Id`, or "" | at most 200 bytes |
| out | bytes waiting to be written, none while idle | over 1 MiB: the stream is dropped (`not_reading`) |
| started | clock at subscribe | for `ms` in the log |
| written | clock of the last byte written | 25 s ago: a comment is queued |
| waiting | clock since which `out` is not empty, 0 | 30 s ago: dropped (`not_reading`) |
| events | events sent (first and published) | for the log |

States: free → held (subscribe granted) → free (ended: `client_gone`, `not_reading`, `stopping`).
Each end writes one `stream_ended` log record and sets the gauge.

**Background slot** (one `Worker` after the serving ones, state `W_BACK`; research R7)

| Field | What |
|---|---|
| started | clock when the run began (a run of a minute resets the pause) |
| pause | the next pause: 1 s, doubling to 30 s |
| again | clock at which to spawn it again, 0 while it runs |

**Test registry** (only under `vo test`, outside a server; research R9): subscriptions (label,
topics, first text) and published (topic, text), in order; emptied at each test's start.

## Messages on a worker's control pipe (beside spec 028's and 063's)

| Kind | From | Payload | Answer on the socket pair |
|---|---|---|---|
| `TW_HOLD` | a serving worker | bound, label, topics, head and first events | 1 byte: 1 granted, 2 busy, 3 bytes after the request, 4 no connection |
| `TW_PUBLISH` | a serving worker, the background process | topic, event text | 8 bytes: the count |
| `TW_BACK_END` | the background process | the failure text, or empty when the function returned ok | none |

## Recording events (additions; research R10)

| Kind | Name | Result | Value |
|---|---|---|---|
| `serve_hold` (36) | "request" | ok or err | "" or the refusal |
| `serve_publish` (37) | the topic | ok | the count |
| `background_output` (38) | "1" or "2" (the stream) | ok | the bytes |

## In `std.sse` (see [contracts/held-streams.md](contracts/held-streams.md))

- `HeldOptions`: headers for the stream's head, `max_held` (0: 1,000; 1 to 4,096).
- `Subscription`: topics and first events, what a test reads back.
- `StreamEvent`, `StreamError`: spec 063's, unchanged.
