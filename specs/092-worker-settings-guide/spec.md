# Feature Specification: A worker that follows changing settings (guide)

**Feature Branch**: `092-worker-settings-guide`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; guide only)

**Input**: finding 11 of `docs/reports/feedback-veamo-2026-12-09.md` ("not a problem, noted for docs"). veamo's
push worker needs the session again whenever its tokens are renewed; the pattern that works is: the
program `tell`s the worker each new value, the worker reads the program's messages without waiting
between its own reads (`next_message(link, Wait.at_most(0))`), and keeps the latest value in a record of
its own. The guide states that `Wait.at_most(0)` asks without waiting, but shows no worker that does
its own work and listens at the same time.

Review (2026-12-09): a guide section is worth it, and the evidence is in veamo itself. Its `take_news`
takes one message per call, so with two renewals queued the worker uses a stale session for another
round of its loop; the example must drain every waiting message and keep the last. Other points the
section must get right: how quickly a new value is seen depends on how long the worker's own wait is
(veamo reads its socket with a 1 s limit), and a worker that holds nothing expensive (no connection) is
simpler to stop and start again with the new value. No library change is needed: `next_message` with
`Wait.at_most(0)` and `err(timed_out)` already express it (a worker never sees the program end, so
`timed_out` is the only error to expect there).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Following new values in a busy worker (Priority: P1)

A developer whose worker loops on its own work (reading a socket, polling a service) gives it new
settings from the program while it runs, and the worker always uses the latest one.

**Independent Test**: the guide's example runs under `tests/site_examples.py` with the output shown:
the program sends several values, some while the worker is mid-round, and the worker reports using
only the latest at each round.

**Acceptance Scenarios**:

1. **Given** several values sent while the worker was busy, **When** it next checks, **Then** it takes
   all of them and keeps the last.
2. **Given** no new value, **When** it checks, **Then** it goes on at once with the value it had.
3. **Given** the guide, **Then** it says that the worker sees a new value only between its own waits, so
   the longest of those waits bounds the delay, and when to restart a worker instead.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: `site/docs/guide/workers.md` gains a section "A worker that follows changing settings"
  with a runnable example (checked by `tests/site_examples.py`) draining every waiting message.
- **FR-002**: The section names the delay bound and the restart alternative.
- **FR-003**: No toolchain, library or reference change.

## Success Criteria *(mandatory)*

- **SC-001**: The example runs and prints the documented output on every run (deterministic).
- **SC-002**: The finding's status records it done; veamo's single-message `take_news` is noted there as
  a bug the example shows how to avoid.

## Assumptions

- Documentation only; the reference is untouched (it is at its token budget, and this is guide material).
