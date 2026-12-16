# Feature Specification: W0702 doesn't count tests against 400 lines

**Feature Branch**: `127-file-size-tests`

**Created**: 2026-12-14

**Status**: Implemented (2026-12-14; not released)

**Input**: the voswarm retrospective (docs/reports/feedback-voswarm-2026-12-14.md). W0705 asks for tests next to the
code they test, but W0702 counted those tests against a file's 400 code lines. A module with thorough tests
was pushed over the limit and had to be split for its tests, not its code.

## Decisions

- **D1.** Outside `tests/`, the lines of top-level tests and properties, from the `test` or `prop` keyword to
  the closing brace, don't count against the 400. The warning says "N code lines besides its tests".
- **D2.** A file is also held to 800 code lines with its tests, the limit of a file in `tests/`. The warning
  then says "N code lines with its tests, more than 800" and asks for modules that each carry their own tests.
  This is still one code, W0702, accepted by the same `@allow`.
- **D3.** A file in `tests/` is unchanged: 800 code lines in all.
- **D4.** Only top-level tests and properties are subtracted, because the rule reads the file's items, not
  its text. A test's doc comment was never a code line.

## Scenarios

1. 195 one-line functions, each followed by a 3-line test: 783 code lines, 198 of them outside tests. No warning.
2. The same with 201: 807 code lines. W0702 "with its tests, more than 800".
3. The existing cases: 401 code lines and no tests still warn, and `tests/` still allows 800.

## Requirements

- **FR-001**: `rule_file_size` in `src/check_structure.c` (D1 to D3).
- **FR-002**: docs/errors.md (W0702), the reference's one line (token-neutral within the budget), and the
  site's structure guide.

## Results (2026-12-14)

- Scenarios 1 and 2 are `tests/cases/structure/file_tests_free` and `file_tests_800`. The other structure
  cases pass, with the new wording in `file_too_long`.
