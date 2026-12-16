# Feature Specification: Structure limits for tests

**Feature Branch**: `103-test-structure-limits`

**Created**: 2026-12-11

**Status**: Implemented (2026-12-11; not released)

**Input**: finding 4 of `docs/reports/feedback-kvitter-2026-12-11.md`. W0703 (50 statements) and W0702 (400 code
lines) fit a program's own code, but an end-to-end test is long and linear: sign up, act, check, act,
check. kvitter split tests only for W0703 (account export and deletion, four questions tests where one
would do, recovery and notices), and a rename alone (`served.` to `test_server.`) made `vo fmt` wrap lines
so that `src/tests/moderation.vo` went from under 400 lines to 405.

Review (2026-12-11):
- **Twice the limits for test code**: a `test` or `prop` anywhere, and any function in a file of the
  program's `tests/` folder (spec 100), may have 100 statements; a file in `tests/` 800 code lines. Test
  helpers in `tests/` are test code too. A test beside its code keeps its file at 400: the file is still
  the module's.
- **Lines, not statements, for W0702.** Counting statements would make the count independent of
  formatting, but it changes what every program's W0702 means; with 800 lines a rename's wrapping no
  longer decides. Deferred.
- The messages name the limit that applies.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Long linear tests (Priority: P1)

**Independent Test**: `tests/cases/structure/test_too_long` (101 statements in a test: W0703 "more than
100"), `tests/cases/structure/tests_dir` (in `tests/`: a 452-line file with a 60-statement helper, no
warning; an 802-line file, W0702 "more than 800").
