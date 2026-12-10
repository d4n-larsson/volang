# Feature Specification: Serving HTTP on a port the system picks

**Feature Branch**: `097-serve-port-zero`

**Created**: 2026-12-10

**Status**: Implemented (2026-12-10; not released)

**Input**: serving on port 0, so that a test can run a web service's real server without a fixed
port (the first need of an end-to-end test package for vo web services).

Review (2026-12-10):
- **The need.** An end-to-end test runs a service's real server and talks to it over HTTP. A
  prototype written on 2026-12-10 works today: the server runs in a `std.workers` worker, and the
  test uses `std.http`. But the port has to be fixed. A port written in the test, and in its
  `serve("18094")` grant, collides with another suite or test using the same one, and with whatever
  else holds it (8080 on the development machine). Our own Python harnesses work around this by
  rewriting ports (`{vport}`). vo programs cannot.
- **Accepting `"0"` alone is not enough.** Every serve function blocks until the server stops, so a
  program that passed `"0"` would never get to learn which port it got. Logging the port tells a
  person; it doesn't tell the test that has to connect.
- **`std.tcp` already does the hard half.** `tcp.listen("0")` asks the system for a free port, gives
  it as `l.port`, needs the grant `serve("0")` (spec 039), and records the port for replay. What is
  missing is serving HTTP on that listener. So one new function, `tcp.serve_address(l)`, gives an
  address that every serve function accepts in place of `"PORT"`, the way `http.tls(...)` already
  gives one for TLS. No serve function gains a form or an argument.
- **A worker is a fork, so a listener can be opened before it.** The test opens the listener, knows
  the port at once, and starts a worker that serves on it. A connection made before the server starts
  serving waits in the listen queue and is answered when serving begins. The test needs no loop that
  polls until the server is up.
- **Rejected:**
  - A free-port function that binds, closes and returns the number: another process can take the
    port before the server binds it again.
  - A "ready" callback on every serve function: a new argument or form on about ten functions, for
    something one address value can carry.
  - A `served_port()` call: usable only inside the server, after it has started, and not by the test
    that has to connect.
- **`"0"` given directly to a serve function stays refused**, and the message names the way that
  works.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A test serves its app on a free port (Priority: P1)

A developer writes a `vo test` that runs the real server of their `std.web` app and sends it HTTP
requests. No port number appears in the test or its grants.

**Independent Test**: a test file with such a test passes. Two copies of it, started at the same
moment, both pass.

**Acceptance Scenarios**:

1. **Given** a test that runs `let l = try tcp.listen("0");`, starts a worker that runs
   `web.serve_app(tcp.serve_address(l), 2, setup, app)`, and right away sends
   `GET http://localhost:PORT/health` (PORT being `l.port`), **When** it runs, **Then** the first
   request gets the app's answer. No retry is needed: the connection waits until the server serves.
2. **Given** that test, **Then** its grants are `serve("0")`, `net("localhost")` and the app's own
   effects. No port number is written anywhere.
3. **Given** the test then stops the worker with `stop_worker` and closes its own copy of the
   listener with `close_listener`, **When** a request is sent to the port, **Then** the connection is
   refused (nothing listens any more).
4. **Given** two `vo test` runs of that file started at once, **Then** each gets its own port and
   both pass.

### User Story 2 - A program serves on a free port and says which (Priority: P2)

A developer runs a server somewhere a fixed port may be taken, and lets the program report the port
it got.

**Acceptance Scenarios**:

1. **Given** a `main` that listens on `"0"`, prints `listening on PORT` and then serves on
   `tcp.serve_address(l)`, **When** it runs, **Then** it prints a port from 1 to 65535 and answers HTTP
   requests on it until SIGTERM, then exits 0, as any server does.
2. **Given** `tcp.listen("0.0.0.0:0")` instead, **Then** it serves on all interfaces, as
   `"0.0.0.0:PORT"` does.

### User Story 3 - Every serve function accepts it (Priority: P1)

**Acceptance Scenarios**:

1. **Given** any function that takes a serve address (`http.serve`, `http.serve_workers` and their
   forms, and `web.serve_app` and its forms), **When** it is given `tcp.serve_address(l)`, **Then** it
   serves on `l` exactly as it would on a fixed port: the same workers, the same stop on SIGINT or
   SIGTERM, and the same logs.
2. **Given** `vo run --record` of a program serving on a listener, **When** `vo replay` runs the
   recording, **Then** the program sees the recorded port, gets the recorded requests again, and opens
   no port, as with a fixed port.

### User Story 4 - Refusals (Priority: P1)

**Acceptance Scenarios**:

1. **Given** `web.serve_app("0", ...)` (or any serve function given `"0"` or `"0.0.0.0:0"`), **Then**
   it returns `err` as it does now, and the message names the way that works:
   ``"`0` is not a serve address: write \"PORT\" or \"0.0.0.0:PORT\", or listen with tcp.listen(\"0\") and serve on tcp.serve_address(listener)"``.
2. **Given** a listener closed with `close_listener` in this process, **Then** serving on its
   address returns `err("the listener is closed, or a server took it")`, before anything is served.
3. **Given** a listener that a server in this process took (it is serving, or served and stopped),
   **Then** serving on it again returns the same `err`. A server owns its listener: to `std.tcp` it
   is closed from then on.
4. **Given** a listener opened on a `tls(...)` address, **Then** serving on it returns an `err` that
   says to give the `tls(...)` address to the serve function instead (see Assumptions).
5. **Given** address text in the `serve_address` form that this process never made (written by hand,
   or naming no listener), **Then** an `err` says it is not an address from `serve_address`.
6. **Given** code that serves on a listener without a `serve` grant that covers the listener's own
   address (`"0"` or `"0.0.0.0:0"`), **Then** R0010 at run time, as for any address outside the grant.

### Edge Cases

- After `start_worker`, the program and the worker each hold the listener. While the program's copy
  is open, the port stays bound after the worker stops, and a connection to it then waits until it
  times out. The documentation says to close the program's copy (User Story 1, scenario 3). Accepting
  on it with `tcp.accept` while the worker serves takes connections from the server. That is allowed
  but documented as a mistake.
- `tcp.accept` on a listener this process is serving returns `err(closed)`: the server owns it.
- When the server stops, it closes the listener. A later `close_listener` on it does nothing, as it
  already does for a closed listener.
- `vo run --workers N` overrides the worker count as it does for any address.
- `tcp.serve_address(l)` is pure: it needs no effect and opens nothing. Only serving checks the
  grant.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: `tcp.serve_address(l: Listener) -> str` gives an address that serves on `l`. It is pure
  and needs no effect.
- **FR-002**: Every function that takes a serve address accepts that address and serves on the
  listener's socket, with no other change in behavior. The `serve` grant is checked against the
  listener's own address (R0010 otherwise).
- **FR-003**: A listener opened before `start_worker` can be served in the worker. Connections made
  after the listen and before serving starts are answered once it serves.
- **FR-004**: The refusals of User Story 4 are `err` results returned before anything is served. A
  serve function given `"0"` or `"0.0.0.0:0"` keeps refusing, with the message of User Story 4,
  scenario 1.
- **FR-005**: Record and replay treat a server on a listener as they treat one on a fixed port. The
  replayed program sees the recorded port and opens nothing.
- **FR-006**: Documentation:
  - the `vo doc` entry for `serve_address`, with an example
  - the reference's `std.tcp` row and its `std.http` serving bullet
  - a short section in the site guide, "Serving on a free port", with the test of User Story 1 as its
    example: the listener, the worker, the request, the stop
- **FR-007**: Tests:
  - golden or step cases for User Stories 2-4
  - a script check that starts two `vo test` runs of the User Story 1 test at once, 20 times, with no
    failure and no retry in the test

## Success Criteria *(mandatory)*

- **SC-001**: The User Story 1 test passes in 20 of 20 paired runs (40 runs in all, two at a time),
  natively and under qemu.
- **SC-002**: The 2026-12-10 prototype helper, rewritten on this feature, has no polling loop and no
  port number, and is at most two thirds of its current length (about 40 lines).
- **SC-003**: Existing golden cases are unchanged, except where they show the refusal message of
  User Story 4, scenario 1. The reference stays within its token budget.

## Assumptions

- The function lives in `std.tcp`, beside `listen` and `Listener`, so `std.http` does not depend on
  `std.tcp`. The address text is internal, as `tls(...)`'s is: programs pass it on and never build it.
- TLS on a free port is out of scope. `tcp.listen(tls("0", ...))` already gives a TLS listener for
  `std.tcp`'s own use, but serving HTTPS on it needs the TLS front-end to adopt the socket. That
  waits until an HTTPS end-to-end test needs it.
- Out of scope:
  - the end-to-end test package itself (a package on top of this, its own work)
  - starting a whole program as a separate process that can later be stopped (`process.start` with a
    handle), which a black-box test of `main` would need
  - a temporary directory for test data
