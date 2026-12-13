# Feature Specification: TCP programs that serve run until stopped, and stop cleanly

**Feature Branch**: `120-tcp-servers`

**Created**: 2026-12-13

**Status**: Implemented (2026-12-13; not released)

**Input**: the voswarm experiment's report (`/home/dan/dev/priv/voswarm`). Its peer listens with
`tcp.listen("0")`, keeps connections to other peers and runs until it is stopped. In vo that program
cannot be written plainly:

1. **`vo run` ends it after 10 s.** `--timeout` defaults to 10 s for every program. Only HTTP servers
   run without a limit (`src/serve.c:93`, `src/serve_workers.c:435`). A program that serves over
   `std.tcp` gets R0009 unless the person running it passes `--timeout 0`. The kit's check didn't,
   which was my mistake, and the agent can't change how it is run.
2. **It cannot see SIGTERM.** `http.stopping()` is false outside an HTTP server, and SIGTERM ends a
   plain program at once with status 143. It cannot finish what it is doing or tell a tracker it is
   leaving.

So the agent ran each peer as the background function of an HTTP server that answers nothing, on a
port from `tcp.listen("0")`. That's three processes per peer and a 544 MiB peak in the load step. It
also still never announced its leaving: without `with_teardown` the background is killed at the stop
(spec 119 documents this).

## Decisions for review

Each one has a recommendation; the alternatives are listed so you can pick another.

- **D1. What makes a program a server: `serve` in main's grant (recommended).** A program whose
  `main` uses `serve` (any scope) has no default timeout. It is decided before the program runs, and
  `vo effects` and the grant show it. Every HTTP server already needs `serve`, and so does every
  `tcp.listen`.
  - *Alternative:* the first successful `tcp.listen` turns the limit off. That is more precise for a
    program whose other commands are short (voswarm's `make`), but it is decided at run time and harder
    to explain.
  - *What changes for HTTP servers:* nothing. Their setup before `serve` loses its default 10 s limit
    too. An explicit `--timeout` keeps limiting each handler, as today.
- **D2. An explicit `--timeout N` limits the whole program**, as for any program (R0009 at N seconds).
  Inside an HTTP server it limits each handler, as today. Only the default changes.
- **D3. The clean stop is turned on by asking (recommended).** A program that has called
  `http.stopping()` at least once is not ended by the first SIGTERM or SIGINT. Instead:
  - `stopping()` turns true, in the program and in its `std.workers` workers;
  - every wait in progress ends at once, the way it ends at its time limit: tcp `accept`, `read`,
    `read_exact`, `read_until`, `write_all`, `connect` return `err(timed_out)`, `time.sleep` returns, and
    `workers.receive`, `receive_first` and `next_message` return `err(timed_out)`. Later waits wait as
    asked, so a loop that ignores the stop doesn't spin; it should check `stopping()` before each wait;
  - the program ends itself, with its own exit status.

  A program that never asked is ended at once, as today. So this changes nothing for existing
  programs: a TCP program unaware of the stop doesn't hang for 30 s at a `docker stop`.
  - *Alternative:* every program with `serve` in its grant gets the clean stop. That's simpler to
    state, but an unaware program then waits out the limit in D4 instead of ending at once. That is a
    change of behaviour (stability.md) for little gain.
- **D4. The stop has a limit.** At a second SIGTERM or SIGINT, or `--drain` seconds (default 30) after
  the first, the program is ended as today: status 143 for SIGTERM, 130 for SIGINT. No log record: HTTP
  servers keep their "stopped" record, and plain programs write nothing they didn't write before.
- **D5. `stopping()` stays in std.http.** std.tcp's module comment and `listen`'s comment point to it
  ("a program that serves until stopped: see http.stopping()"). No alias in std.tcp, since one function
  with two names costs reference tokens and does nothing new.
  - *Alternative:* a `tcp.stopping()` alias, if agents writing TCP code don't find it in std.http.
    The voswarm agent didn't, but it didn't need it either: the problem was that the stop didn't
    exist.
- **D6. Record and replay.** `stopping()` is already an input that is recorded and replayed
  (`EVK_SERVE_STOPPING`). A wait cut short by the stop is recorded with the result it gave
  (`timed_out`), so a replay gives the same run without a signal.
- **Out of this spec:** a stop for programs without `serve`; SIGHUP; a teardown hook for plain
  programs (the program's own code after its loop is the teardown); `vo build` executables, which
  already have no default timeout (the clean stop applies to them too, since it is the runtime's).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A TCP server runs until stopped (Priority: P1)

A program listens with `tcp.listen` and serves connections for as long as it runs. `vo run main.vo`
runs it with no flags, past 10 s.

**Acceptance Scenarios**:

1. A program whose main uses `serve("0")` and loops on `accept` is still answering connections after
   15 s, with no `--timeout`.
2. The same program with `--timeout 2` ends with R0009 (exit status 124) after 2 s.
3. A program without `serve` in its grant still ends with R0009 after 10 s.

### User Story 2 - It stops cleanly (Priority: P1)

The program loops `while not http.stopping() { ... accept(l, 1000) ... }` and, after the loop, tells
a tracker it is leaving and returns.

**Acceptance Scenarios**:

1. SIGTERM during `accept(l, 60000)`: the accept returns `err(timed_out)` at once, the loop sees
   `stopping()` true, the code after the loop runs, and the exit status is 0.
2. SIGTERM during `time.sleep(60000)` and during `workers.receive(w, Wait.forever)`: each returns at
   once.
3. A worker started with `std.workers` sees `stopping()` true after the main process's SIGTERM.
4. A program that ignores the stop after asking once is ended `--drain` seconds after the signal
   (exit status 143), or at once at a second SIGTERM.
5. A program that never called `stopping()` ends at SIGTERM at once with exit status 143, as today.
6. A run recorded with `--record` and stopped by SIGTERM replays with the same output and status,
   without a signal.

### User Story 3 - voswarm without the workaround (Priority: P2)

The voswarm peer, rewritten as a plain loop over `std.tcp` and `std.workers` with no HTTP server,
passes the kit's check unchanged. The check runs `vo run src/main.vo -- peer NAME` without
`--timeout`. Each peer is then one process plus its workers instead of three.

## Requirements *(mandatory)*

- **FR-001**: `vo run` (and `vo replay`) apply no default timeout to a program whose main's grant
  includes `serve`. An explicit `--timeout` applies as D2 says.
- **FR-002**: After the program's first call of `http.stopping()`, the first SIGTERM or SIGINT does what
  D3 says. Before that call, or in a program that never makes it, signals end the program as today.
- **FR-003**: The waits listed in D3 end early at the stop with the results listed there. No new error
  variants: the change to `TcpError` that would need is a break, so the stop reuses `timed_out`.
- **FR-004**: D4's limit and exit statuses.
- **FR-005**: D6: recorded runs replay without the signal.
- **FR-006**: Docs: `--timeout` in the reference (its one line: "default 10, none when main uses
  serve"), `http.stopping()`'s comment ("in a program that serves, once it has asked: ..."), std.tcp's
  module and `listen` comments, the site's servers guide. The reference change is a few tokens and has
  to fit the 15,200 budget.

## Success Criteria *(mandatory)*

- **SC-001**: A step case runs a `std.tcp` echo server with no flags for 15 s, then stops it with SIGTERM.
  It answers throughout, prints its last line after the loop, and exits 0.
- **SC-002**: The voswarm check passes against a peer written without an HTTP server. The load step's
  peak memory drops from the workaround's 544 MiB (target: under half).
- **SC-003**: Every existing case passes unchanged, including every HTTP server's stop record, drain and
  teardown cases, and `terminal`'s key-mode signal handling.

## Plan sketch (for after review)

- **Timeout (D1, D2):** `src/main.c` sets `opt_timeout = 10`. Where the run starts, when
  `--timeout` wasn't given (`opt_timeout_given`) and main's grant has the serve bit, set it to 0. The
  grant is known by then (`src/rt_effects.c`, the root frame's `EffSet`).
- **Stop (D3, D4):** reuse serve.c's approach (spec 097): the first `__serve_stopping` call outside a
  server blocks SIGINT and SIGTERM and opens a signalfd. The waits poll on it beside their own fd:
  - `src/tcp.c`'s poll, `rt_io.c`'s sleep and `src/workers.c`'s receive (all three already compute a
    wait from `deadline_ms`);
  - the first signal sets the flag that `rt_serve_stopping` reads (beside `sv_drain_began`), forwards
    the stop byte to workers as `sw_stop_noticed` does, and starts the drain limit;
  - at the limit or a second signal, the program is ended with the signal's own status.
- **Interaction:** an HTTP server started later in the same program takes over the signals as today
  (serve.c blocks them already). The terminal's key mode (`src/terminal.c`) installs handlers; they have
  to coexist with the blocked mask. That is the main thing to research.
- **Tests:** step cases for every scenario above (`steps` supports signals, as the drain cases do);
  GC stress on them; the voswarm check against a rewritten peer as SC-002.

## Results (2026-12-13)

Implemented with the recommendations (D1 grant-based, D3 turned on by asking, D5 no alias).

- **Timeout:** `run_main` (`src/interp.c`) sets no default deadline when main's declared effects have
  `EF_SERVE` and `--timeout` wasn't given. This covers `vo run` and `vo replay`.
- **Stop:** `src/serve.c` (`stop_ask`, `stop_poll`, `stop_end`, `stop_child_reset`).
  - `stopping()` outside a server and outside `vo test` arms it: SIGINT and SIGTERM are blocked and read
    through a signalfd. That fd becomes `net_wake_fd`, the spec 063 wake every tcp wait already
    watched, so no tcp call changed.
  - `rt_sleep` and the std.workers waits (`w_wait`, `w_next`) watch it too.
  - The first signal unblocks the mask, so a second one ends the program, and sets the deadline to the
    drain's end. `rt_timeout` then ends the program with the first signal (`stop_end`).
  - The signal is forwarded to the std.workers workers (`workers_signal`). A new worker starts unarmed
    (`stop_child_reset`).
- **The terminal's key mode** needed nothing. Its handlers don't run while the signals are blocked.
  After the first signal they are unblocked, so a second signal or the drain's end goes through them
  and puts the terminal back, as before.
- **Tests:**
  - `tcp_steps/serve_until_stopped`: an echo server answers after 10.5 s with no flags, stops with exit
    status 0 at SIGTERM, and replays.
  - `tcp_steps/stop`: sleep, a worker that asked, never asking (killed by the signal), the drain limit
    (`--drain 1`), and an explicit `--timeout 1` (R0009).
  - By hand: a second signal ends the program at once with 143.
- **Docs:** the reference's `--timeout` line (the reference is at exactly 15,200 tokens),
  `http.stopping()`, std.tcp's module comment, the site's Operating guide ("A server without HTTP") and
  std.tcp section, and the changelog (under "What may change", for the default).
- **Other cases:** existing cases changed only in std line numbers and recording fingerprints.
- **SC-002** (the voswarm peer without an HTTP server) waits for the experiment's agent to rewrite its
  peer.
