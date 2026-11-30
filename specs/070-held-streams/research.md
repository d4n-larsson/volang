# Research: Event streams the server holds

What the code is today (read for this plan):

- `src/serve.c`: the server process keeps up to `CONN_MAX` (64) connections in a static table and
  runs one `ppoll` round at a time (`sv_round`), shared by `serve` and `serve_workers`.
- `src/serve_workers.c`: workers are forked at start and when one is replaced; each has a request
  pipe, a control pipe (framed messages `TW_*`), two output pipes and a socket pair. Spec 063's take
  (`TW_TAKE`) sends the connection's descriptor down the pair and marks the worker `talking`.
- `std/sse.vo`: `serve_events` calls `__serve_take`, then writes with `std.tcp` from the worker.
- `std/web.vo`: the request log reads the response's `Vo-End` header; `X-Request-Id` is a request
  header the `request_ids` step sets.

## R1. Who holds the stream: the server process, and the descriptor never moves

**Decision**: a subscribe is a control-pipe message (`TW_HOLD`) from the worker; the server process
moves the request's connection from `sv_conns` into a table of held streams and answers one byte on
the worker's socket pair (granted, or the refusal as `TW_TAKE` numbers them). The worker never gets
the descriptor and writes nothing to the client: the head and the first events travel in the message
and the server queues them as the stream's first output.

**Rationale**: the server process already owns the descriptor and already has the poll loop. No
`SCM_RIGHTS`, no second writer, and the order "head, first events, then published events" holds by
construction because one process writes.

**Alternatives**: a dedicated "stream holder" worker that takes descriptors as spec 063 does (a
second event loop, in vo or in C, and every publish needs routing to it); threads (the runtime has
none).

## R2. Publishing: a message to the server, answered with the count

**Decision**: `TW_PUBLISH` carries the topic and the event as stream text. The server appends the
text to every held stream that has the topic, tries to write at once, and answers the count (8 bytes)
on the publisher's socket pair. The publisher waits for that answer.

**Rationale**: the wait is the back-pressure of the spec's edge case (a fast publisher is slowed, the
server's memory is bounded by 1 MiB per stream) and gives FR-006's order for free: one control pipe
per process is read in order, and the server handles one message at a time. The server never waits
for a client (non-blocking sockets; what does not fit is queued, R4), so the answer comes after one
pass over the table.

**Alternatives**: fire-and-forget (no count, no back-pressure: a loop of publishes fills the pipe
and the server's buffers); shared memory ring (a second mechanism beside the pipes).

## R3. Waiting on thousands of descriptors: one epoll descriptor inside the existing poll

**Decision**: held streams are registered in one epoll instance (`EPOLLRDHUP`, plus `EPOLLOUT`
while something is queued). `sv_round` polls that one descriptor beside its others and, when it is
readable, takes the ready streams with `epoll_wait(timeout 0)`. Three syscalls are added to the
three platform headers (`epoll_create1`, `epoll_ctl`, `epoll_pwait`).

**Rationale**: FR-012/SC-002. Passing 1,000 idle descriptors to `ppoll` on every round costs the
server process tens of microseconds per round, on the path of every ordinary request; with epoll an
idle stream costs nothing per round. The existing loop stays as it is.

**Alternatives**: all held descriptors in the `ppoll` array (simple, fails SC-002 and needs a
4,000-entry array on the stack); moving the whole loop to epoll (a rewrite of code that works).

## R4. The table: parallel static arrays, 4,096 streams at most

**Decision**: `HELD_MAX` is 4,096. Per stream: descriptor, topics (one `Str`, names joined with
`\n`), label (the request id), queued output (`SB *`, 0 while nothing waits), start time, time of
the last write, time since which output waits, events sent. Kept as parallel static arrays, none over
32 KiB, pointers in arrays of their own so the collector's scan of globals finds them (as it finds
`sv_conns`). The spec's maximum is lowered from 10,000 to 4,096 to fit.

A publish scans the used part of the table and compares topic names.
`ponytail: a linear scan per publish (4,096 × 16 names at worst); an index by topic when one server
holds more or publishes more than about 10,000 times a second`.

**Rationale**: the project's constraint of no static buffer over 64 KiB; no allocator beside the
collector; an idle stream costs about 60 bytes plus its topics (SC-003).

**Alternatives**: a collected array of records (how the collector traces a raw struct is one more
thing to get right in the server process); a hash of topic names instead of the names (a collision
would deliver one user's events to another).

## R5. Times: one pass a second

**Decision**: while any stream is held, `sv_round` wakes at least once a second and passes over the
table: a stream last written 25 s ago gets `:\n` queued; a stream whose output has waited 30 s, or
whose queue passed 1 MiB (checked when queueing), is dropped. A hang-up reported by epoll drops it
at once.

**Rationale**: FR-010, FR-011 with one comparison per stream per second; no timer structure.

## R6. Descriptors: the limit is raised, and the bound respects it

**Decision**: when a server starts listening it raises its soft `RLIMIT_NOFILE` to the hard limit
(`prlimit64`, one more syscall number). A subscribe is refused as busy when the streams held reach
`min(the route's bound, soft limit − 512)`. A worker forked later (a replacement, the background
process) closes its copies of the held descriptors and of the epoll descriptor, as `sv_child_close`
does for connections.

**Rationale**: the usual soft limit is 1,024, under the default bound of 1,000 plus pipes and
connections. A forked copy of a held descriptor would keep the client's connection open after the
server dropped it.

## R7. The background function: a 65th worker slot that gets no requests

**Decision**: `__serve_workers` takes a fourth argument, the background function or none. The server
spawns it with `sw_spawn` into a slot after the workers, state `W_BACK`: it runs the setup, then the
function with the setup's result, under a recovery point as a handler is, with no deadline. Its
control pipe carries `TW_PUBLISH` (and trace and recording frames) only; `TW_HOLD` from it is
refused. When its control pipe closes or it reports its end (`TW_BACK_END` with the failure text),
the server writes a log record (`background_ended`: the error, the run's seconds) and spawns it again
after the pause of FR-017, kept as a wake time for `sv_round`. On stop it is killed, not drained.

Its output pipes are written through as they are read (it has no response to wait for).

**Rationale**: everything a worker needs exists (setup, effects, pipes, pair, replacement); the new
code is the state and the restart timer.

**Alternatives**: a spec 047 worker started by the program (its messages go to a parent that is
inside `serve_workers` and reads nothing); a handler that never returns, started by a request to an
internal route (needs something to send that request, holds a worker, and `--timeout` ends it).

## R8. The single-process server

**Decision**: `serve` uses the same table through the same functions: subscribe moves the handled
connection (as `sv_take_here`), publish writes from the handler's own process. The streams are
serviced in `sv_round`, that is between requests; during a handler nothing is written to them except
by its own publishes. It has no background function.

## R9. Tests: a registry in the runtime, cleared per test

**Decision**: outside a running server under `vo test`, subscribe and publish are kept in two lists
in the runtime (subscriptions: label, topics, first text; published: topic, text), emptied when a
test starts. Two more operations of the same builtin read them; `std.sse` turns the text back into
events with its own `parse_events`. Outside a server and outside a test, subscribe answers 500 and
publish answers 0.

**Rationale**: a handler under test is called with a request and returns a response; there is no
value through which a scripted stream could be passed in, as `scripted_stream` is for
`serve_events`. The registry is the smallest hidden state that lets FR-021 hold, and it exists only
under `vo test`.

## R10. Recording and replay

**Decision**: three event kinds, all additions (schema version unchanged):

- `serve_hold`: in the request's block; granted or the refusal. A replay holds nothing and returns
  the same.
- `serve_publish`: in the request's block; the count. A replay returns it.
- `background_output`: what the background process wrote to stdout or stderr, placed between
  request blocks where the server wrote it. A replay does not run the background function (as it
  starts no spec 047 worker) and writes these bytes instead.

The spec's FR-022 is worded accordingly: a replay reproduces the background function's output, not
its run.

**Rationale**: a replay runs one request at a time in one process; a function that runs for the
server's whole life beside them cannot be interleaved without a second thread of control. Its
effect on the requests is nil (publishes reach streams, which a replay does not have), so its output
is all there is to reproduce.

**Risk**: the place of background output among request output depends on timing, as output of
concurrent requests already does; SC-009 is checked with the comparison spec 028 uses.

## R11. One builtin

**Decision**: `__serve_hold(op, a, b) -> result[str]`, effect `serve`: 1 subscribe (a: bound, label
and topics as lines; b: head and first events), 2 publish (a: topic; b: event text; ok: the count as
text), 3 and 4 the test readers. Validation of topics and events is in vo (shared with
`send_event`); the runtime checks sizes again.

**Rationale**: as `__ws` and `__tcp_io`: one id, one row in each wiring table.

## R12. The log and the gauge

**Decision**: the subscribing request is logged by `std.web` as today with `end: "held"` (the
`Vo-End` header of the response subscribe returns). When the stream ends the server process writes
one record `stream_ended` with `request_id` (the `X-Request-Id` the handler's request carried, ""
without the step), `ms`, `events`, `end`. `http_conversations_open` is set to talking workers plus
held streams whenever either changes.
