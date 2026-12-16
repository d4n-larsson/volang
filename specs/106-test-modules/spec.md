# Feature Specification: Modules of tests/ that test files import

**Feature Branch**: `106-test-modules`

**Created**: 2026-12-11

**Status**: Implemented (2026-12-11; not released)

**Input**: finding 3 of `docs/reports/feedback-kvitter-2026-12-11.md`. Files in `tests/` (spec 100) load as part of
the program but cannot import each other: `import tests.x;` loaded `x` as an ordinary module, whose
imports then resolved from `tests/`, so `import api;` in it failed. kvitter's shared test helpers
(`test_server.vo`: the server on a database of its own and 25 helpers; `test_mail.vo`) therefore sit
among the program's own modules, where the project's owner could not tell which files were tests.

Review (2026-12-11):
- **A test file imports a module of `tests/` as `import tests.x;`** (a module in a folder under it as
  `tests.support.x`). The module is test code, as the folder's other files are: its imports resolve as
  the entry file's do, and the test limits of spec 103 apply to it. A module there without tests is how
  helpers are shared; no separate `tests/support/` convention.
- **The program's own code cannot import one (E0217):** `vo run` and `vo build` leave `tests/` out, so the
  import would bring test code into the program, and a built program would miss it.
- A test file the program imports by name was an ordinary import (spec 100); it is now E0217 for the same
  reason.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Shared test helpers beside the tests (Priority: P1)

**Independent Test**: `tests/cases/test_steps/test_modules` (two test files import `tests.helpers`, which
imports the program's `money`; `tests.support.more` imports `tests.helpers`; check, test and run pass);
`tests/cases/imports/tests_from_program` (E0217).
