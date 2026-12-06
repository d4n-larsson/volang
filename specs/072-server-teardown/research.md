# Research: teardown, cleanup when a server stops

What the code is today (read for this plan):

- `src/serve_workers.c`, `rt_serve_workers`: the parent forks `sw_n` workers (`sw_spawn` →
  `worker_run`). A worker calls the setup closure (`sw_setup`), answers `TW_READY` or
  `TW_SETUP_FAILED`, then loops reading `{number, length, kind}` headers from its request pipe; at end of
  file it calls `exit_group` ("the server stops"). There is no code between the last request and the
  exit.
- The stop: the first signal sets `stopping`, `sw_stopping`, wakes spec 063's talking handlers with a
  byte 9 on their socket pair (`sw_wake_talking`), calls `held_close_all("stopping")` (streams and
  conversations closed at once, `hw_stop`: no end item) and `sw_bg_end()` (the background process is
  killed). The loop goes on handing out requests until none is busy or pending, or until `drain_end`
  (`--drain`), where busy workers are killed and answered 503 and the loop breaks. `sw_finish` →
  `sw_stop_all(kill)` closes each request pipe (the worker exits) and waits; then `sv_stopped` writes
  the record (`drain_s`, `drained`, `cut_off`).
- The background process is `sw[WORKER_MAX]` (`sw_bg`): it runs the setup, then the background function
  once, reports `TW_BACK_END {how, text}` and exits; the parent logs `background_ended` and restarts it
  after a pause. While the server stops it is never restarted.
- `rt_sleep` (`src/rt_effects.c`): `ppoll` with no descriptors in steps of at most 1 s until the target;
  replay and a fixed clock do not wait.
- A worker's socket pair carries answers to its asks (`sw_answer_byte` skips stop bytes 9) and, for a
  talking handler, the stop byte.
- Recording (spec 028, R9): each worker's setup is a block `setup` … `setup_end`; request and delivery
  blocks follow in arrival order (`sw_hold`); `sw_replay` runs the first setup block's setup in one
  process, skips the others (`rp_skip_setups`), then each block.
- `std/websocket.vo`: `Ending` has five cases; `ending_of` maps the delivery's word to a case.
  `hw_stop` (`src/held_ws.c`) writes the 1001 close and the `held_ended` record with end `stopping`, and
  frees the row without an end item.
- The checker already reports a `match` that misses a variant case as E0401 with the fix
  `case c {\n}\n` (checked on 2026-12-06), which is what FR-006 asks for a 0.14.0 `match` on `Ending`.
- Programs in the repository that match `Ending` with every case: only the chat program inside
  `tests/held_ws.py`. `examples/match-lobby` handles `ended(_)` without naming cases.
- `docs/reference.md`: at its budget (15,200 tokens).

## R1. How a teardown is given: a wrapper around the setup

**Decision**: one new function, `http.with_teardown(setup, teardown)`, returns a setup. The returned
setup calls the program's setup and, when it succeeds, registers `fn() => teardown(s)` for this process
with a new builtin, `__serve_teardown(f)`, then returns `ok(s)`. Every serve form keeps its signature
and takes the wrapped setup where it took the setup:

```vo
return web.serve_app_held("8093", 4, http.with_teardown(open_lobby, close_lobby), lobby_app(), on_message);
```

**Rationale**: FR-002 (one way, in every form, no second copy of each serve function). Today there are
11 serve forms that take a setup; a teardown parameter would double them or change all 11. The wrapper
type-checks fully: `with_teardown[S, F: effects, T: effects](setup: fn() -> result[S] uses F, teardown:
fn(S) -> result[void] uses T) -> fn() -> result[S] uses F, T, serve`; the serve forms already take any
setup effects, so the teardown's effects reach `main`'s declaration through them (checked effects stay
whole). The teardown gets exactly the value its own process's setup returned, which a separate
registration call could not tie to the setup's type.

**Alternatives**: a `teardown` parameter on each form (22 functions, or 11 changed signatures, which
breaks every existing call); an options record replacing `workers` (breaks every call); a separate
`http.on_stop(f)` call before serving (its argument cannot be typed against the setup's result); a
setup that returns a record with a close function (changes what every setup returns).

## R2. Which processes run it, and when

**Decision**:

- A **worker** runs its registered teardown once, when its request pipe reaches end of file at the stop,
  before it exits. It reports `TW_TEARDOWN {ok, text}` and exits. A worker killed (crash, drain cut-off,
  the cleanup limit, a second signal) runs nothing. A worker whose setup failed never registered one.
- The **background process** (spec 070) runs its own setup, so `with_teardown` registers a teardown
  there too, with that process's setup result. It runs it when the background function's call ended
  (returned, returned an error value, or stopped with a runtime error) and the process is about to end,
  at the stop or before a restart; not when the process is killed. It reports `TW_TEARDOWN` before
  `TW_BACK_END`.
- The **main process** registers nothing: the code after the serve call is its cleanup.
- **Replay** runs the teardown once at the end, in its one process (R9).

**Rationale**: the teardown belongs to the setup result it receives; every process that ran a setup and
ends in order closes what it opened. A background process that is restarted after it returned is an
orderly end too (a new setup follows), so it runs the teardown then: otherwise a background function
that returns every minute would leak a connection per minute. This is the spec's "a worker retired
normally": the background process is the only process that today ends in order before the stop. The
spec is amended to say so (FR-003).

## R3. Opt-in: the server knows it has a teardown

**Decision**: a worker's `TW_READY` carries one byte, 1 when its setup registered a teardown. The
parent sets `sw_cleanup` when any worker reports 1 (all run the same setup, so in practice all or none).
The stop's cleanup (end calls, the background's notice and grace, the cleanup share) applies only when
`sw_cleanup` is set (Q2). The background process knows locally (it registered one itself).

**Rationale**: the parent cannot see inside the setup closure; the first worker's ready message is the
earliest moment it can know, and every stop after the workers started finds the flag set. A stop that
arrives while no worker is ready yet stops as today: no teardown can run before a setup finished.

## R4. The stop's timeline: one limit, a cleanup share (Q3)

**Decision**: at the first signal at time `t0`, with `D = --drain` and `S = min(D / 3, 10 s)` (whole
milliseconds) when `sw_cleanup` is set, else `S = 0`:

| Window | What runs |
|---|---|
| `t0` … `t0 + D − S` | requests read before the signal are answered (spec 055); end calls of held conversations are handed out as deliveries, in their turn with requests; the background function has its notice |
| at `t0 + D − S` | requests still running or waiting are cut off (503) as at today's limit; their workers are killed and run no teardown |
| … `t0 + D − S/2` | end calls not yet made by then are cut off: their workers (if busy with one) are killed, the rest are counted |
| when no request or end call is outstanding | every remaining worker's request pipe is closed: each runs its teardown and exits |
| `t0 + D` | workers still in their teardown and a background process that has not ended are killed; they count as cut off |

Cleanup that finishes early ends the stop early: nothing waits for a window to pass. Without a
teardown the timeline is today's (`S = 0`, no end calls, the background killed at `t0`).

**Rationale**: the stop never exceeds `--drain`, which operators already keep under the platform's
grace period (spec 055's guide text), so adding a teardown cannot get a pod killed mid-cleanup. End
calls need the workers and the teardowns need the end calls finished (a message function still uses
what the setup opened), so end calls get the first half of the share at most and teardowns at least the
second half. With the default 30 s: 20 s for requests, 5 s more for end calls, then teardowns until
30 s. `--drain 0` gives no time to anything, as the spec's edge case says.

**Alternatives**: a separate `--cleanup` limit after the drain (rejected with the user, Q3); one window
shared by end calls and teardowns in any order (a slow message function could leave no time for
teardowns).

## R5. Held conversations at the stop

**Decision**: when `sw_cleanup` is set, `held_close_all` ends each open conversation row with a new
`hw_end` reason `stopping`: the 1001 close is written as far as the socket takes it and the socket is
closed (no closing exchange: the client is not waited for), waiting messages are dropped, the
`held_ended` record is written with end `stopping` (as today), and an end item is queued. Rows already
ended keep their one end item. Deliveries go on being handed out during the stop; the rows are freed as
each end is delivered (spec 071's rule). Streams are closed as today. Without `sw_cleanup`, `hw_stop`
runs as today.

`std/websocket.vo` gains `Ending.stopping` (doc: "The server stopped (closed with 1001)"); `ending_of`
maps `stopping` to it. The chat program inside `tests/held_ws.py` gains the arm.

**Rationale**: the end item path exists and is ordered (one at a time per conversation, after the
message being handled); only the reason is new. Closing at once keeps the client's view of the stop as
today: it reconnects elsewhere without waiting for this instance's cleanup.

## R6. The stop notice and `stopping()`

**Decision**:

- At the first signal the parent sends the stop byte (9) on every worker's socket pair, and, when
  `sw_cleanup` is set, on the background process's (instead of killing it). Spec 063's talking workers
  already get it; the others now do too, and skip it where they read answers (`sw_answer_byte`).
- A process remembers the notice in `sw_stop_seen` once it has read or skipped a stop byte.
- `http.stopping() -> bool uses serve` answers: in a worker or the background process, `sw_stop_seen`,
  or else whether a byte 9 is waiting on the pair (`poll` with no wait, `MSG_PEEK`); in the single-process
  `http.serve`, whether its drain began; under `vo test`, what `scripted_stopping` last set (no by
  default, reset per test); elsewhere no.
- `rt_sleep`, in the background process of a server with a teardown, polls the pair as well: a stop
  byte ends the sleep at once (and every sleep after it). Sleeps in handlers and message functions are
  unchanged.
- The background process is not restarted after the stop began (as today).

**Rationale**: the pair already exists in every worker and the background process, and the stop byte
already exists for spec 063; one byte per process at the stop costs nothing. Polling a descriptor the
sleep already could wait on is the smallest change to `rt_sleep`. Limiting the early end to the
background process keeps handlers' timing as today (spec: "Fixed parts").

**Alternatives**: a signal to the background process (a handler interrupting arbitrary code in a
freestanding runtime); a shared memory flag (a new mechanism for one bit).

## R7. Failures, cut-offs and the record

**Decision**:

- A worker's teardown runs inside the runtime's recovery point (as a handler's call), so an error value,
  a runtime error or the per-call `--timeout` becomes `TW_TEARDOWN {0, text}`; `exit` inside it ends the
  process (`TM_EXIT`), counted as failed. The parent writes one `teardown_failed` record per failure
  (`worker`, `error`), level `warn`.
- The background function's end at the stop is reported as today (`TW_BACK_END`); the parent records
  `returned` (ok), `failed` (an error value or a runtime error; its `background_ended` record is written
  as today) or `ended` (killed at the limit).
- The `stopped` record gains, only when `sw_cleanup` is set: `teardowns` (run without failure),
  `teardowns_failed`, `teardowns_cut_off`; `ends` (delivered), `ends_cut_off` (only when the server has a
  message function); `background` (`returned`, `failed`, `ended`; only when it has one); `cleanup_ms`
  (from the end of the request window to the end of the stop). It is `warn` when any `_failed` or
  `_cut_off` count is non-zero or `background` is not `returned`. Without a teardown the record is
  byte-for-byte today's.

**Rationale**: FR-004, FR-009, FR-011. One record per failure plus counts in the summary is how spec 055
and spec 070 report (`stopped`, `background_ended`, `held_failed`).

## R8. Tests

**Decision**: a teardown is an ordinary function, so a test calls it with a setup result it builds.
`with_teardown(setup, teardown)()` under `vo test` calls the setup and registers nothing (outside a
server `__serve_teardown` does nothing), so a test of the wrapped setup sees the setup's result. The
stop's end of a held conversation is `on_message(state, websocket.scripted_held(...),
Incoming.ended(Ending.stopping))`, written by the test as for any end (spec 071's registry). A new
test function `http.scripted_stopping(yes: bool) uses serve` sets what `stopping()` answers for the rest
of the test.

**Rationale**: FR-013 with one new function; everything else is plain calls.

## R9. Recording and replay

**Decision**:

- `stopping()` is an input: in a recording its answer is an event (`serve_stopping`, new kind 42) in
  the block of the request or delivery that asked; a replay takes it from there. A call in the
  background process is not recorded (the background function is not replayed, spec 070).
- A worker's teardown is recorded as a block `teardown` (kind 43, with the worker's index) …
  `teardown_end` (kind 44, its result), written after every request and delivery block (the stop is
  last). A replay, after the last block, runs the teardown registered by its one setup once, on the
  first `teardown` block, and skips the others, as it does with setup blocks.
- End calls at the stop are deliveries: their blocks replay as spec 071's.

**Rationale**: Principle III with the same shapes as setup blocks (spec 028, R9). The replay runs the
teardown with its own setup result, as it runs requests with it.

## R10. The single-process case and plain `serve`

**Decision**: one worker is the single-process case for every form that takes a setup (spec 071, R11);
nothing differs. Plain `http.serve` takes no setup and gets no teardown; `stopping()` works in its
handlers (its drain flag).

## R11. Where things go

| Part | File |
|---|---|
| `with_teardown`, `stopping`, `scripted_stopping` | `std/http.vo` (beside `serve_workers`) |
| `Ending.stopping` | `std/websocket.vo` |
| `__serve_teardown(f)`, `__serve_stopping(op)` (0 ask, 1 or 2 set for a test) | `src/check_expr.c`, `src/check_effects.c`, `src/rt_call.c`, `src/vo.h` (builtins 126 and 127; `B_COUNT` 127) |
| the worker's teardown, the notice, the timeline, the record | `src/serve_workers.c`, `src/serve.c` (`sv_stopped`, plain serve's `stopping`) |
| conversations' stop end | `src/held_ws.c`, `src/held.c` (`held_close_all` with the cleanup flag) |
| the sleep's early end | `src/rt_effects.c` |
| events 42 to 44 | `src/replay.c`, `src/vo.h` |
| the test flag | `src/testrun.c` (reset per test) |

## R12. The reference budget

**Decision**: the `std.http` row names `with_teardown` and `stopping`; the `serve_workers` bullet gains
one clause ("wrap `setup` with `with_teardown(setup, teardown)` to run `teardown(state)` in each worker
at the stop"). The tokens come from rewording elsewhere, as spec 071 did; `tests/ref_examples.py`
checks the budget.

## R13. The example

**Decision**: `examples/match-lobby` gives `http.with_teardown(open_lobby, close_lobby)` (closing the
database) and handles `Ending.stopping`: a waiting player's row is removed from `waiting` (as for any
end), and a match being played moves from `matches` to a new table `interrupted`, so a later instance
can tell an interrupted match from one a player left. Its simulator gains `--stop-after N` (SIGTERM N
seconds in); SC-007 ("no one online") is: `waiting` and `matches` empty after the stop, one
`interrupted` row per match that was being played.
