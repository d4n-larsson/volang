# Feature Specification: waiting on several connections at once

**Feature Branch**: `121-tcp-wait`

**Created**: 2026-12-14

**Status**: Implemented (2026-12-14; not released)

**Input**: the voswarm peer, rewritten as a plain std.tcp program after spec 120, finding 1:

- "No way to wait on several connections at once. tcp.read/read_exact with timeout_ms 0 means 'wait
  forever', so 1 ms is the shortest wait, and each idle read costs about 1.1 ms. A peer with 30
  connections spends ~30 ms per idle loop just polling."
- "The docs also don't say that 0 means 'no limit' for tcp timeouts (I found out by hanging)."

The loop is `while not http.stopping() { accept(l, 1); read_exact(c, n, 1) for each c; tick }`. Every
idle connection costs its full 1 ms, so the loop's latency grows with the number of peers, and a busy
connection waits behind every idle one. The throughput drop the agent first reported was CPU
contention on a loaded machine, not this, but this sets the floor: about 1 ms per connection per round,
spent asleep.

The module comment does say "0 means 600000" (ten minutes, not forever). `read`'s own comment, the one
`vo doc std.tcp` shows next to the function, doesn't.

## Decisions for review

- **D1. One call: `tcp.wait`.**
  `wait[E: effects](conns: list[Conn[uses E]], listeners: list[Listener], timeout_ms: int) -> result[Ready, TcpError] uses E`,
  with `record Ready { conns: list[int]; listeners: list[int]; }`: the indexes, ascending, of the
  connections a read would not wait on and of the listeners an accept would not wait on. It returns as
  soon as one is ready, or at the limit with both lists empty (ok, not `timed_out`: nothing being ready
  is the normal answer of a wait). Listeners are in the same call, so a peer that accepts and reads
  sleeps in one place. A client passes `new list[Listener]`.
  Rejected: one function per kind (`ready(conns)`, `ready_or_accept(l, conns)`), and an index past the
  end of `conns` meaning "the listener", which is a convention the type doesn't show.
- **D2. What "ready" means.** For a connection, at least one of these:
  - unread bytes in its buffer (a `read_exact` that timed out keeps them);
  - TLS bytes already decrypted (`tls_pending`);
  - the socket is readable;
  - the peer has closed it;
  - the connection is closed or was built by hand (the read would return `err(closed)` at once).

  Ready means the next `read` returns without waiting. It doesn't mean a `read_exact(n)` has n bytes,
  so a framed protocol still reads with a short limit and keeps the partial bytes, as voswarm does now.
  For a listener, ready means a connection is waiting (readable).
- **D3. Limits.** `timeout_ms` is 0 to 600000 as everywhere in std.tcp, with 0 meaning 600000.
  "Just look, don't wait" is not offered. A loop that has other work does that work and then waits with a
  short limit. If it's wanted later, it is a separate value, not 0, because 0 already means 600000.
  `conns` plus `listeners` may hold up to 256 entries, the table's limit, so the call can't fail on size
  alone. A repeated entry is answered once per index.
- **D4. The stop.** Once the program has called `http.stopping()` (spec 120), SIGTERM ends the wait
  early with both lists empty, the same as the stop ends `read` with `timed_out`. `while not
  stopping() { wait(...) }` then leaves the loop at once.
- **D5. Recording.** In a recorded run, each `wait` result is an event (the two lists). Replay returns
  the recorded event without polling, and the reads that follow get their recorded pieces as today.
- **D6. Docs.** Each std.tcp function that takes `timeout_ms` says "(0 means 600000)" in its own
  comment, and the module comment points at `wait` for programs that hold several connections.
  The reference is unchanged, since it doesn't list std.tcp's functions.
- **D7. Effects.** `uses E`, as `read`. Checking readiness reveals no data, but needing the same effect
  as the read that follows keeps the rule "using a connection needs its effect" without an exception.
  Listeners need no effect here; `accept` needs serve as today. A list with both dialed and accepted
  connections needs spec 122. Without it, a peer calls `wait` with one list per kind, which works but
  can only wait on one of them at a time. **Recommendation: review 121 and 122 together.**

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A peer that sleeps until something arrives (Priority: P1)

A program with a listener and 30 connections calls `wait(conns, [l], 1000)` in its loop. It wakes when
a frame starts arriving on any connection or a new peer connects. It answers that one, and uses no CPU
while all are idle.

**Independent Test**: a step case that opens 3 connections to a vo program and sends on the second.
`wait` reports `[1]`, then a read on it returns the bytes. A new connection makes `listeners` `[0]`.

**Acceptance Scenarios**:

1. Nothing sent within the limit: `ok(Ready { conns: [], listeners: [] })` after about the limit.
2. Bytes left behind by a `read_exact` that timed out: that index is ready at once, with no new bytes.
3. A peer that closed: its index is ready, and the read returns `err(closed)`.
4. A connection closed by the program, or built by hand: ready at once.
5. 30 idle connections, `wait` with 1000: the process uses under 10 ms of CPU in that second.
6. SIGTERM after `stopping()` was called: the wait returns empty at once, and the program finishes its
   loop and exits 0.
7. A recorded run replays with no connection opened, and gives the same output.

### User Story 2 - The limit's 0 is in the function's doc (Priority: P3)

`vo doc std.tcp` shows "(0 means 600000)" on `read`, `read_exact`, `read_until`, `write_all`, `accept`,
`connect`, `connect_tls`, `start_tls` and `wait`.

## Requirements *(mandatory)*

- **FR-001**: `tcp.wait` and `tcp.Ready` as D1 to D4 say, for plain and TLS connections, dialed and
  accepted.
- **FR-002**: The wait is one `ppoll` on every socket that isn't already ready, plus the wake descriptor
  (spec 063/120). It doesn't poll in a loop.
- **FR-003**: D5's recording and replay.
- **FR-004**: D6's docs, and a CHANGELOG entry.

## Success Criteria *(mandatory)*

- **SC-001**: The step case and scenarios 1 to 7 pass on x86_64, and under qemu on aarch64 and riscv64.
- **SC-002**: A voswarm peer rewritten to use `wait` passes the 96-step check. On an idle machine, its
  load step is at least as fast as the polling version's 84–85 MiB/s, and its CPU while idle is near
  zero (it is now about 30 ms per loop with 30 connections).
- **SC-003**: Every existing case passes unchanged.

## Results (2026-12-14)

- `std/tcp.vo`: `Ready` and `wait`, over the builtin `__tcp_wait` (151, "II>I"). It returns the ready
  connection indexes, then -1, then the ready listener indexes.
- `src/tcp.c`, `rt_tcp_wait`: entries that are ready without waiting (D2) skip the poll. Otherwise one
  `ppoll` runs through `net_wait_many` in `src/net.c`, which also watches the wake and the run's deadline.
  The wake handling of `net_wait_both` moved into `net_wake_seen`, which both waits share. A new event
  kind, `tcp_wait` (54), records the answer as text ("0,2,;1,"); replay returns it.
- Cases:
  - `tests/cases/tcp/wait`: scenarios 1–4, a new connection, a mixed list, a limit out of range and a
    closed listener.
  - `tests/cases/tcp_steps/wait`: an echo server sleeping in `wait(conns, [l], 60000)` that SIGTERM stops
    at once with exit 0 (scenario 6), and a recorded self-connected exchange that replays the same
    (scenario 7).
- Scenario 5, checked by hand: a 2 s `wait` on 30 idle connections used 0.00 s user and 0.00 s sys.
- Not covered by a case: TLS connections with decrypted bytes waiting (`tls_pending`).

### Follow-up: partial frames (2026-12-14)

svorm (voswarm) used `wait` and found a flaw in D2: bytes left by a `read_exact` that timed out counted
as ready. A peer that sent 2 bytes of a header and then nothing made every `wait` return at once, and the
loop spun on 1 ms reads at 4.4% CPU for as long as that connection stayed open.

- Now a read that fails with unread bytes marks the connection (`Entry.starved` in `src/tcp.c`). `wait`
  ignores those bytes and polls the socket. New bytes clear the mark, and so does a read that succeeds.
- `tests/cases/tcp/wait`: the part of a frame isn't ready, and the rest makes it ready.
- By hand: a loop of `wait(100)` then `read_exact(5, 1)` on a connection holding 2 bytes ran 21 rounds in
  2 s and used 0.00 s of CPU.
- Docs: wait's comment and the site's std.tcp section say that ready means bytes came, not a whole frame,
  and that a loop should do its timed work first and wait last. (svorm's first version waited at the top of
  the loop, so its first announce came a whole limit late.)
