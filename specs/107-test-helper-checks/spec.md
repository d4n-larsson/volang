# Feature Specification: Checks in the functions of tests/

**Feature Branch**: `107-test-helper-checks`

**Created**: 2026-12-11

**Status**: Implemented (2026-12-11; not released)

**Input**: finding 2 of `docs/reports/feedback-kvitter-2026-12-11.md`. `expect` and `expect_eq` work only inside a
`test` (E0410), so a helper that sets a test up cannot check its own steps: it returns a sentinel
(`ties` in `src/tests/settings.vo` returns `[-1, -1, -1, -1]` when any of its 12 steps fails; `moderator`
and `confirmed` return `""`, `posted` -1), and the failure shows up in the test's later check, not at the
step that broke. kvitter proposed marking a function as a test helper (`test fn` or `@test_helper`).

Review (2026-12-11):
- **No marker: a function of the program's `tests/` folder may check.** Spec 106 made that folder's
  modules test code that only tests can reach (the program's own code cannot import them, `vo run` and
  `vo build` leave them out), so it already is the "test helper" mark, with no new syntax. A helper beside
  the module it tests (not in `tests/`) still cannot check: it would also be callable from the program.
- **A failure names the check and the test's call:** "called from the test at FILE:LINE:COL" under the
  failure, `called_at` in the JSON record. The call is the one in the test's own frame; a check inside an
  anonymous function written in the test is the test's own and has none.
- **W0602:** a test that calls a function of `tests/` counts as checking something, as one calling a
  function with `ensures` does. A setup helper without checks also counts: the folder is where checks
  live, and finding the checks through the calls would need the whole program checked first.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A helper that checks its steps (Priority: P1)

**Independent Test**: `tests/cases/test/helper_checks` (a helper in `tests/` checks each step with
`expect_eq`; a test that only calls it passes without W0602; one that fails names the helper's check and
the test's call; a check in a lambda in the test has no call line); `tests/cases/test/expect_outside`
(E0410 in a program function, its message naming `tests/`).
