# Feature Specification: A program's tests in a tests/ folder beside its entry file

**Feature Branch**: `100-test-directory`

**Created**: 2026-12-10

**Status**: Implemented (2026-12-10; not released)

**Input**: "i think we should allow a test dir with tests in volang, test should not be forced to exist
in the same file as the source" (the user, 2026-12-10).

Review (2026-12-10):
- **The need.** kvitter is moving about 700 end-to-end checks from a Python script into vo tests
  (vo-e2e: the app's real server, real HTTP, a database of the test's own). They are many, and most of
  kvitter's modules are already near the 400 code lines of W0702, so they cannot sit beside the code
  they test. A module of their own cannot be reached either: `vo test main.vo` runs the tests of the
  files the program loads, so the entry file has to import it, and an import nothing but tests uses is
  W0203. A second entry file beside `main.vo` would share its `vo.effects`, and each would rewrite the
  record without the other's lines. A program in another folder cannot import the first one's modules
  (imports have no `..`).
- **So a program may keep tests in `tests/` beside its entry file.** `vo test`, `vo check`, `vo effects`
  and the other commands that check a program load every `.vo` file of that folder (sorted by name) as
  part of it, after the entry's imports. A file there imports as the entry file does, so it reaches every
  module of the program and every package; its tests run with the program's, its functions and tests are
  checked and recorded in the program's `vo.effects` (`tests/NAME.vo:...`), and a test's identifier is
  `tests/NAME.vo::NAME`. `vo run` and `vo build` leave the folder out.
- **Tests beside their code stay the rule for a module's own tests (W0705).** A test in `tests/` is not
  reported by W0705: the folder is where tests that reach across modules (end-to-end tests, a service
  over HTTP) live. Its files are held to the other structure rules (W0702: 400 code lines).
- **Rejected:** a `vo test ENTRY DIR` form (the folder would be invisible to `vo check` and `vo effects`,
  so its grants would never be approved); an `@test` marker on imports (a second kind of import); a
  separate program per test folder (it cannot import the program's modules, and packages would be pinned
  twice).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Tests apart from the code they test (Priority: P1)

**Independent Test**: `tests/cases/test_steps/test_dir`.

**Acceptance Scenarios**:

1. **Given** `main.vo` importing `money`, and `tests/money.vo` and `tests/more.vo` importing `money`,
   **When** `vo test main.vo` runs, **Then** their tests run after the program's own, in file order.
2. **Given** that program, **When** `vo effects --update main.vo` runs, **Then** the record lists the
   test files' functions and tests as `tests/money.vo:...`, and `vo check main.vo` is clean.
3. **Given** that program, **Then** `vo test --list main.vo` names the tests `tests/money.vo::...`, and
   `vo run main.vo` runs `main` without loading the folder.

### Edge Cases

- No `tests/` folder: nothing changes.
- A file of `tests/` that the program also imports by name (`import tests.money;`): it is loaded once,
  as an import (its imports are then relative to its own folder, as every imported file's).
- `vo test DIR`: every file of DIR (and its folders) is an entry of its own, as before; a program with a
  `tests/` folder is tested through its entry file.
- Folders under `tests/` are not loaded: one level, as the entry's own folder.

## Requirements *(mandatory)*

- **FR-001**: Every command that checks a program except `vo run` and `vo build` MUST load the `.vo` files
  of `tests/` beside the entry file, in name order, as part of the program.
- **FR-002**: Such a file's imports MUST resolve as the entry file's do.
- **FR-003**: Its tests MUST run with the program's, its items MUST be checked and recorded in `vo.effects`.
- **FR-004**: W0705 MUST NOT report a test in such a file.

## Success Criteria *(mandatory)*

- **SC-001**: The golden case fails before the change (the folder is ignored) and passes after.
- **SC-002**: kvitter's end-to-end tests move to `src/tests/`, with no W0203, W0702 or W0705.
- **SC-003**: `make test` passes; the reference stays within its budget.
