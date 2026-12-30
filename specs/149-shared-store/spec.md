# Feature Specification: a store shared by a server's workers

**Created**: 2026-12-30

**Status**: Story 1 implemented ([results](results.md)); Story 2 declined for now after the measurement of D1

**Input**: finding 18 of `docs/reports/feedback-std-sweep-2026-12-13.md`, and "Rate limiting" among the roadmap's gaps.
`serve_workers` answers requests in separate processes and vo has no global variables. So a program can't count
requests per caller, or keep an answer for the next request, without a database.

How it serves Principle VI: slowing a caller down and keeping an expensive answer for a minute are ordinary parts of a
service, and today they need a table, a clean-up and a query on each request.

Spec 141 closed the other kind of cache: remembering pure calls saved too little. It left results of queries and
network calls out, because they go stale. Here the program says for how long a result may be used.

## Decisions for review

- **D1. Rate limits first, the cache second.** Limits (Story 1) are a known gap. The cache (Story 2) is built only if
  a measurement on kvitter or another service shows a query or remote call whose answer may be up to a minute old and
  which takes at least 15% of the time spent answering requests. Otherwise the results say so and Story 2 is dropped.
- **D2. A store is described, not opened**, as a metric is in `std.metrics`:
  `shared.store("pages", max_entries, max_bytes)` and `shared.limit("sign_in", 10, 60000)` (10 per minute) are pure
  values. The memory is set up by the server before its workers start, as the metrics registry is.
- **D3. A new effect, `shared`** (name for review). A function that reads the store gives different answers to the same
  arguments, so it can't be pure, and spec 140 must never cache it. Reusing `log`, as metrics do, would hide from a
  reviewer that a request can see what another request left. The cost is a thirteenth effect, and a row in the
  reference.
- **D4. Limits**: `shared.take(limit, key) -> result[void, int]` counts one use, or gives the milliseconds until the
  next is allowed. Counting and checking are one step, so two workers can't both take the last one. A step for
  `std.web` answers 429 with `Retry-After`; the program gives the function from request to key.
- **D5. The cache**: `get[T: json]`, `put[T: json]` with a time to live, `remove`, and
  `get_or_compute(store, key, ttl_ms, f)`. While one worker computes, others that ask for the key wait for its result.
  An `err` is given to those who waited and is not kept.
- **D6. Always bounded.** At most 64 KiB a value (as for a room's state) and 64 MiB for all stores together. A full
  cache drops the entry used longest ago. A full limit table drops keys whose window has passed; if none has, it
  **refuses** the new key, since dropping one would let an attacker with many keys reset their own count.
- **D7. Lost at a restart, and only for one server.** Nothing is written to disk or sent to other machines. The
  documentation says what must therefore stay in the database: kvitter's count of wrong passwords must survive a
  restart, so it is not a use for this.
- **D8. Out of scope:** semaphores, circuit breakers, locks a program holds, and messages between workers.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A caller that asks too often is slowed down (Priority: P1)

1. **Given** a limit of 10 per minute and 4 workers, **when** one caller sends 100 requests at once, **then** exactly 10
   are let through and 90 get 429 with `Retry-After`.
2. **Given** the time in `Retry-After` has passed, **when** the caller asks again, **then** it is let through.
3. **Given** one caller over its limit, **then** other callers are not affected.

### User Story 2 - An expensive answer is computed once (Priority: P2, only after D1)

1. **Given** an empty cache and 4 workers, **when** 20 requests need the same key at once, **then** the function runs
   once and all 20 get its result.
2. **Given** an entry older than its time to live, **then** it is not returned.
3. **Given** a value removed after a write to the database, **when** the next request reads, **then** it computes again.

### Edge Cases

- **A worker dies while it computes**: one of those waiting takes over. Nobody waits for ever.
- **A worker dies while it changes the store**: the store stays usable for the others.
- **`f` asks for its own key**: an error, not a deadlock.
- **A value of another type under the key** (two programs' versions never share a store, but two calls may disagree): an
  `err` from the read, never a wrong value.
- **A key that is a secret** (a token): keys stay in memory only, and never appear in logs or errors.
- **Many callers behind one address, or a proxy in front**: the program picks the key; the documentation says when
  `peer` is the proxy's address.
- **Outside a server** (`vo run` of a program, a test): the store works within the process and its workers. Each test
  starts with empty stores, and the test clock decides what has expired.
- **Record and replay**: what the store answered is in the recording, so a replay needs no store.

## Requirements *(mandatory)*

- **FR-001**: D2 to D4, D6 and D7, with cases for Story 1 and every edge case that concerns it.
- **FR-002**: The measurement of D1, written into the results before any code for Story 2.
- **FR-003**: D5, if FR-002 allows it, with cases for Story 2.
- **FR-004**: Behavior under several workers is tested with real processes, including one killed at each point where it
  holds the store.
- **FR-005**: `docs/security.md` covers D6 and D7. The effect appears in `vo.effects`, the reference and the site; the
  reference's tokens are paid for by shortening other text (15,199 of 15,200 today).

## Success Criteria *(mandatory)*

- **SC-001**: Scenario 1 of Story 1 holds in 1,000 repeated runs, on all three platforms.
- **SC-002**: A limit adds at most 20 µs to a request at the median (x86-64, 4 workers).
- **SC-003**: With 1 million different keys sent to a limit, the server's memory stays within its bound and callers
  already counted stay counted.
- **SC-004**: `make test` and GC stress at interval 1 pass.

## Assumptions

- Times are measured by the clock the server already uses; a clock set back can make an entry last longer.
- Names in this spec are proposals.
