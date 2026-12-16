# Feature Specification: time.advance, moving a test's clock on purpose

**Feature Branch**: `105-time-advance`

**Created**: 2026-12-11

**Status**: Implemented (2026-12-11; not released)

**Input**: finding 12 of `docs/reports/feedback-kvitter-2026-12-11.md`. A test's fixed clock moves only through
`time.sleep`, which also moves its servers' clocks (spec 099). To say "the next second" a test sleeps,
and a reader cannot tell a wait from a clock change: two kvitter tests sleep 1,100 ms with a comment each
(tokens count from whole seconds), and two-factor codes move the clock 105 s.

Review (2026-12-11):
- **`time.advance(ms)`**: on a fixed clock (every `vo test`, `--clock-ms`) exactly `sleep`, so it moves
  the workers' and servers' clocks as spec 099 does; at once in `vo replay`.
- **With the real clock it is R0007**, not a wait: a program that advances a real clock is a mistake, and
  the name must not hide a sleep. It needs `clock`, as `sleep` does.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A later time in a test (Priority: P1)

**Independent Test**: `tests/cases/time/advance` (`advance(1100)` moves `now_ms()` by 1,100);
`tests/cases/time/advance_real` (`vo run`: R0007 "wait with `sleep`").
