# Feature Specification: A test's sleep moves the clock of the workers it started

**Feature Branch**: `099-shared-test-clock`

**Created**: 2026-12-10

**Status**: Implemented (2026-12-10; not released)

**Input**: "fix the clock first": an end-to-end test (vo-e2e) of a web service cannot let time pass for
the server it runs in a worker, so it cannot test anything that depends on time going by.

Review (2026-12-10):
- **The need.** kvitter's end-to-end tests (vo-e2e: the app's real server in a worker, real HTTP) test
  that a token stops counting after a password change. Tokens count from whole seconds (JWT `iat`), so the
  server's clock has to reach the next second between the token and the change. Under `vo test` the clock
  is fixed: `now_ms` returns 0, 1, 2, ... and `sleep` moves it on without waiting. But a worker is a fork,
  and it gets a copy of the counter: the test's `time.sleep(1100)` moves the test's clock to 1100 while
  the server's stays where it was. No test can let time pass for its server. vo-e2e's README already says
  the app "shares the test's fixed clock"; it shares only the starting value.
- **One counter shared by every process was rejected.** Workers and `concurrent_map` tasks reading the
  clock at once would get values that depend on the scheduling (principle III), and a worker that loops on
  `sleep` (a job queue, a relay renewing every minute) would move everyone's clock at CPU speed.
- **So the process that starts the run or the test owns the clock.** What it sleeps is kept in memory
  shared with every process it forks: workers, the server processes a worker's `serve_app` starts, tasks.
  Each process reads its own counter plus what the owner has slept. A worker's or task's own `sleep` moves
  only its own counter, as before. A program with no workers reads exactly what it read before.
- **Determinism holds for the pattern it serves.** A test that sleeps and then sends a request has the
  server read the clock after the sleep, every time. A worker that reads the clock while the test sleeps,
  with no message between them, may see the sleep or not: that is a race the program wrote, as any
  unsynchronized read of shared state is.
- **Rejected as well:** a `set_clock` builtin or a vo-e2e call to move the server's clock (a second way to
  let time pass, and a message the server would have to handle), and a real clock under `vo test` (tests
  would wait, and their readings would differ between runs).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A test lets time pass for the server it started (Priority: P1)

A developer's test starts a worker (a server, with vo-e2e), sleeps, and expects the worker to see the time
that passed.

**Independent Test**: `tests/cases/workers/clock_moves_test.vo`.

**Acceptance Scenarios**:

1. **Given** a test that starts a worker answering with `now_ms()`, **When** the test asks it (0), sleeps
   5000 ms and asks again, **Then** the second answer is 5001: the worker's counter, plus what the test
   slept.
2. **Given** the worker then sleeps 60000 ms itself before answering, **Then** it answers 65002, and the
   test's own `now_ms()` stays at 5001: a worker's sleep moves only its own clock.

### User Story 2 - The same under `vo run --clock-ms` (Priority: P2)

**Independent Test**: `tests/cases/workers/clock_moves.vo` (`run --clock-ms 1000`).

**Acceptance Scenarios**:

1. **Given** that program, **Then** it prints 1000, 6001, 6000, 66002, 6001.

### Edge Cases

- A test after another: each test starts with nothing slept (the owner's total is set to 0 with the clock).
- A worker that starts its own worker: the grandchild sees the owner's sleeps, not its parent's.
- `sleep` past the largest `int`: R0005 as before, counting what the owner slept.
- Replay: unchanged; a replayed run reads its recorded clock.
- The real clock (`vo run` without `--clock-ms`): unchanged.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: Under a fixed clock, `now_ms()` in any process of a run MUST return that process's counter
  plus the total the owner (the process that started the run or the test) has slept.
- **FR-002**: The owner's `sleep` MUST add to that total and not to its counter; any other process's `sleep`
  MUST add to its own counter only.
- **FR-003**: Each test MUST start with a total of 0.
- **FR-004**: A run with no workers or tasks MUST read the same values as before.

## Success Criteria *(mandatory)*

- **SC-001**: Both golden cases pass, and failed before the change.
- **SC-002**: kvitter's end-to-end test checks that a token issued before a password change is refused,
  with `time.sleep(1100)` in the test, as its Python acceptance checks do by waiting.
- **SC-003**: `make test` passes; the reference stays within its budget.

## Assumptions

- The shared total needs one page of shared memory, mapped once per process that owns a fixed clock.
