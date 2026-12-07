# Feature Specification: Kept connections for clients that only send POSTs

**Feature Branch**: `080-post-keep-alive`

**Created**: 2026-12-07

**Status**: Implemented (2026-12-07; not released)

**Input**: the webhook relay (specs 075–079) sends only POSTs, one attempt per worker process at a
time. std.http keeps connections (perf sweep 2026-11-28, item 2), but a method other than GET used a
kept connection only once it was proven: the server answered `Connection: keep-alive`, or the
connection had carried two requests. Servers that keep connections without saying so (HTTP/1.1's
default; Go's `net/http`, Python's `http.server` at HTTP/1.1) never got there with POSTs alone, so the
relay opened a connection per attempt. Against a subscriber with a small listen backlog that cost a
dropped SYN and a 1 s retransmission on about 1% of deliveries, and under load the workers' time.

The rule had a reason, measured in the perf sweep: servers that close after every response without
saying so (the repository's own test servers) take a POST sent in the moment before their close
(TCP acknowledges it) and then reset; the client cannot tell that from a request the server acted on,
so it must give an err, not send again. Reusing unproven connections for POSTs made 44% of 2,000
POSTs fail against `tests/http_server.py` under load (measured for this spec).

## User Scenarios & Testing

**Independent Test**: `tests/http_keep.py` (HTTP and HTTPS): POSTs alone keep their connection once it
proved itself by staying open; a server that answers and then closes without saying so is not
proven, and the next POST goes, once, on a new connection.

**Acceptance Scenarios**:

1. **Given** a server that keeps connections without saying `Connection: keep-alive`, **When** a
   program sends only POSTs, **Then** after the first response each POST uses the kept connection (the
   first reuse of a connection waits until it has stayed open 50 ms after its response).
2. **Given** a server that closes after every response without saying so, **When** a program sends
   POSTs back to back, **Then** none fails and none is sent twice (0 of 8 × 2,000 under load), and none
   is slower than before.
3. **Given** a GET, **When** a kept connection exists, **Then** it is used at once, as before.

## Requirements

- **FR-001**: A connection is proven also when it stayed open PROBATION_MS (50 ms) after its response.
- **FR-002**: A request other than GET that finds only an unproven connection waits until then, or until
  the server closes it (then a new connection is used).
- **FR-003**: Nothing else changes: GETs, the retry rules, KEEP_MAX and KEEP_MS.
