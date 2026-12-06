# Data model: teardown at the stop

## In the server process (`src/serve_workers.c`)

| Field | Kind | Meaning |
|---|---|---|
| `sw_cleanup` | new, int | a worker's `TW_READY` said its setup registered a teardown: the stop's cleanup applies |
| `Worker.state` | existing, gains `W_TEARING` | its request pipe was closed at the stop and it runs its teardown |
| `Worker.torn` | new | 0 none yet, 1 its teardown ended ok, 2 failed (the record was written) |
| `sw_stop_t0`, `sw_req_end`, `sw_end_end`, `sw_stop_end` | new, ms | the signal; the end of the request window (`t0 + D − S`); the end of the end-call window (`t0 + D − S/2`); the limit (`t0 + D`) |
| `sw_counts` | new | teardowns ok, failed, cut off; ends delivered, cut off; the background function's end |

`S = sw_cleanup ? min(D * 1000 / 3, 10000) : 0` milliseconds, where `D = --drain`. Without `sw_cleanup`
the request window ends at `t0 + D` and nothing else is set, as today.

### A worker's states

```text
STARTING ──setup ok (teardown? 1/0)──▶ READY ⇄ BUSY (request or delivery)
                                          │
              stop, nothing outstanding ──┘──▶ TEARING ──TW_TEARDOWN──▶ exits ──▶ NONE
BUSY at the request window's end (a request) or the end-call window's end (a delivery) ──killed──▶ NONE (no teardown)
TEARING at the limit ──killed──▶ NONE (cut off)
any state, a second signal ──killed──▶ NONE (as today)
```

### The stop's phases

```text
signal ─▶ requests + end calls ─(D−S)─▶ end calls only ─(D−S/2 or none left)─▶ teardowns ─(all done or D)─▶ record, return
            background function told at the signal, has until D; its teardown runs in its own process
```

## In a worker or the background process

| Field | Meaning |
|---|---|
| `sw_teardown` | the closure `__serve_teardown` registered (`fn() -> result[void]`), or 0 |
| `sw_stop_seen` | a stop byte was read or skipped on the pair |

## Held conversations (`src/held_ws.c`)

A new end reason `stopping` (code 1001). With `sw_cleanup`, the stop moves every open row to ended
with that reason (close written, socket closed, waiting messages dropped, end item queued); without it,
`hw_stop` as today.

```text
open ──stop (with a teardown)──▶ ended (stopping): socket closed, end item queued ──delivered──▶ free
open ──stop (without)──────────▶ free (as spec 071)
```

## In vo (`std/websocket.vo`)

`Ending` gains `stopping`. The delivery text's end word `stopping` maps to it.

## Recording (`src/replay.c`, `src/vo.h`)

| Kind | Name | Value |
|---|---|---|
| 42 | `serve_stopping` | the answer (`true`/`false`) in the asking request's or delivery's block |
| 43 | `teardown` | a worker's teardown block starts; `index` the worker |
| 44 | `teardown_end` | the block ends; the result (`ok`, or the error's text) |

Teardown blocks come after every request and delivery block. A replay runs its one teardown on the first
`teardown` block and skips the others.

## Under `vo test` (`src/testrun.c`)

`stopping_scripted`: what `stopping()` answers; false at the start of each test.
