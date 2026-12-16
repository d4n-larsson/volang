# Feature Specification: One note per callee, and a test's servers' logs kept with the test

**Feature Branch**: `104-quiet-test-output`

**Created**: 2026-12-11

**Status**: Implemented (2026-12-11; not released)

**Input**: finding 5 of `docs/reports/feedback-kvitter-2026-12-11.md`. `vo check` printed "the same E0504 about 10
times for one test, once per call that brought in an effect", and what the server an e2e test starts logs
through `std.log` goes to the terminal between the PASS lines: a JSON line per request, hundreds per test.
Every run went through `grep -v E0504 | sort -u` or `grep -vE '^\{"time"'`; an agent reads all of that
output.

Review (2026-12-11):
- **E0504 is already one per function or test.** Reproduced in kvitter (a test's recorded effects made
  stale): one E0504. What repeats is its notes, one per call: a test calling `test_server.get` ten times
  has ten "calls `get`, which uses net(...)" notes. Now one note per callee, at its first call, with
  "(and N more calls)". The same holds for E0514 (spec budgets), which shares the notes. The JSON record
  `vo effects` writes of a change keeps every call.
- **Records of a test's workers, servers and tasks are the test's output.** A test's own `std.log` records
  are captured (spec 055) and shown only under a test that did not pass; a process the test started wrote
  its records to stderr, filtered only by `--log-level`. Now such a process writes them up the
  pipe its prints already take, so they are captured with the test's output, at every level as the test's
  own are. `logged()` still lists only the test's own records.
- **Not done:** collapsing the "8056 warnings" of a half-finished edit (not reproduced; it needs the edit).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Reading a check and a test run (Priority: P1)

**Independent Test**: `tests/cases/effects/repeated_calls` (three calls of `loud`, one of `soft`: two
notes, "(and 2 more calls)"); `tests/cases/log/worker_records` (a worker logs in a passing and a failing
test: nothing on stderr, the record under the failing test's `output:`).
