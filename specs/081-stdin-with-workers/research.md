# Research: Waiting on standard input and workers at once

## R1. The shape: one function, one variant

**Decision**: in `std.workers`,

```vo
export variant LineOrArrival[Out] {
    line(result[str]);
    arrival(Arrival[Out]);
}
export fn receive_line_or_first[In, Out](ws: list[Worker[In, Out]], wait: Wait) -> result[LineOrArrival[Out], WorkerError] uses input
```

`line` carries exactly what `read_line` returns: `ok(text)`, `err("eof")` once at the end, or the
not-UTF-8 err. `arrival` is `receive_first`'s answer. `err(timed_out)` when the limit passes;
`err(ended)` when the input has ended and every worker of the list has been reported.

**Rationale**: the workers keep any message type (FR-002); the program already knows `read_line`'s
result and `Arrival`; the name says the line comes first (FR-004). `line(result[str])` rather than
`line(str)` plus `input_ended`: the not-UTF-8 err has to go somewhere, and `read_line` already defines
all three answers.

Named `LineOrArrival`, not `Event`: `std.security` exports `Event`, and the doc checker resolves a
bare item name across the library's modules (found when its probes for `security` picked
`workers.Event`). A distinct name is clearer for readers too.

**Alternatives considered**: a pseudo-worker for stdin (forces `Out = str`); a separate `input_ended`
case (a third case and still no place for the UTF-8 err); `Arrival.index == -1` for input (the
message type is `Out`, not `str`); a case named `input` (the effect's name; avoidable confusion).

## R2. Wait in C, read in vo

**Decision**: `__worker(8, ws, wait)` returns 0 (the limit passed), 1 (a line or the end is ready), 2
(a worker of the list is ready, or none is left to wait on). `receive_line_or_first` then calls
`read_line()` or `receive_first(ws, Wait.at_most(0))`. Recording: the answer is an `EVK_WORKER` event
`wait` holding the word; the line (`EVK_READ_LINE`) or the arrival (`first`) is recorded by its own
call right after. Replay: the operation takes its event and returns the word without polling; the next
call replays its own event.

**Rationale**: reading, the UTF-8 check, recording, replay mismatch reports and trace values of
`read_line` and `receive_first` are reused unchanged. After an answer of 2 the arrival is already
there, so `Wait.at_most(0)` finds it; in a replay it is taken from the recording anyway.

**Alternatives considered**: one operation that reads and builds the variant in C (a third copy of the
reading and recording code; `LineOrArrival` construction in C).

## R3. A line is ready; partial lines are kept

**Decision**: `stdin_line_ready(node)` (in `src/rt_io.c`, beside the buffer): R0007 in a worker as
`stdin_fill` raises it; then 1 if `in_eof`, or a `\n` is in `in_buf[in_pos, in_len)`, or the buffer is
full. Otherwise the wait adds fd 0 to its `ppoll`; when it is readable, `stdin_more()` moves the unread
bytes to the front and reads into the rest (0 bytes: `in_eof = 1`).

**Rationale**: `stdin_fill` replaces the buffer and is called only when it is empty, so `read_line`
is unaffected by compaction. A terminal in canonical mode delivers whole lines; a pipe can deliver a
partial one, which stays buffered until its `\n` (FR-005).

`ponytail:` a line longer than the 64 KiB buffer counts as ready when the buffer fills, and
`read_line` then waits for its end; a growable buffer if long interactive lines matter.

**Alternatives considered**: reading one byte at a time (a system call per byte); a separate buffer
for the wait (breaks FR-007).

## R4. The end of input, once

**Decision**: a static `in_said_end` in `src/workers.c`: when the operation answers 1 with `in_eof`
set and nothing left in the buffer, it sets it, and later operations leave the input out. In a replay
the recorded answers already do so.

**Rationale**: FR-006; `read_line` keeps answering `err("eof")`, which is right for it but would make
the wait return at once forever.

## R5. Refusals

**Decision**: in a worker, R0007 with `read_line`'s message, raised before any wait (also in a
replay). In a `concurrent_map` task, E0511 at check time: the function `uses input`. A request worker
or a server's background function: no refusal, as for `read_line`, since the same path runs.

**Rationale**: FR-012 asks for the errors reading input gives today; sharing the check keeps them equal.

**Found while planning**: `read_line` is refused only by `worker_self` (std.workers) and by E0511
(tasks). `serve_workers`' handlers and the background function take generic effects, so they may
`uses input`; each such process reads the inherited fd 0 with its own copy of the program's buffer.
Request workers reading stdin at once can split it between them. Not changed here (FR-013); worth a
note on the roadmap if a program ever does it.

## R6. Tests

**Decision**:

- `tests/cases/workers/`: `line_first` (input from `.in`, a worker that has already emitted: lines
  first, then arrivals, then `line(err("eof"))` once, then `err(ended)`); `line_mixed` (`read_line`,
  the wait, `read_line`, the wait: each line once); `line_alone` (no workers, `Wait.at_most(0)` on
  `/dev/null`: `line(err("eof"))` then `err(ended)`); `line_in_worker` (R0007); `line_task` (E0511);
  `line_replay` (record, replay).
- `tests/workers.py`: input written to a pipe at 250 and 550 ms while a worker emits every 100 ms
  (order and 20 ms latency, SC-001); a partial line not answered until its `\n`; 2 s of waiting under
  10 ms of CPU (SC-003); 100,000 lines vs `read_line` (SC-004); 100 recorded racing runs replayed
  (SC-002).
