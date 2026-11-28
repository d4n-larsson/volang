# Results: Queries and edits see the names in examples

Implemented 2026-11-28 on `main`. Not committed.

## Checks run

| Check | Outcome |
|---|---|
| `make test` (golden cases, step cases, 65 scripts incl. fuzzer, catalog, reference examples, site examples, `lsp.py`, `example_quiet.py`) | passed: 1,495 golden cases, 65 scripts, 0 failures |
| `tests/run.sh --stress 1` on `tests/cases/query`, `tests/cases/edit`, `tests/cases/doc_examples` | 157 passed, 0 failed |
| Build | zero warnings under the strict set |
| Reference budget (`tests/ref_examples.py`) | about 15,000 of 15,000 tokens (one word more than before) |
| The gate (instrumented build, other architectures) | not run: only on request |

No existing golden or step case changed (FR-016).

## Measurements

- **SC-005**: `vo query type-at` at a name in an example line of a generated 2,003-line program with
  200 examples: 0.01 s, native x86-64 build.
- **SC-004**: `vo check` on a program with 1,000 example lines: 0.01 s before and 0.01 s after.

## SC-002: `refs` and `rename --dry-run` agree

On `tests/cases/query/examples/main.vo`, from the accepted cases:

| Target | `vo query refs` | `vo edit rename --dry-run` |
|---|---|---|
| `dist2` | 9:4, 7:7, 8:7, 14:15 | 7:7, 8:7, 9:4, 14:15 |
| `Point` | 10 references | 10 changes at the same positions (`edit/rename_examples_kinds`, on the copy without the unread lines) |
| `Point.x` | 13 references | 13 changes at the same positions |

## What the verifications found

- **R2 (diagnostics of an example are in its line)**: holds for every case tried (E0605, lex and parse
  errors, E0201, E0301, E0501, E0202, E0207). `tests/example_quiet.py` keeps it: 14 programs, 0
  problems. It compares `vo test --json` with `vo check --json` (every diagnostic only `vo test`
  reports must be in an example line), not a query run as T003 said: queries print no diagnostics, so
  there was nothing to compare there.
- **R6 (the language server and the warning)**: a rename beside an unread example returns its edit; no
  change to `src/lsp.c`.
- **R8 (`type-at` in a comment)**: nothing rejects the position; no change.
- **R8 (`impact` and item order)**: the mapping does not assume order. One change was needed for
  another reason: an edited example line is one line, so every line of the item was "new" and it was
  reported as `added`; it is now `changed`, by the rule constants already had (`src/query.c`).

## Departures from the plan and the tasks

- **The synthetic `expect_eq` call**: the call that stands for a whole example line, and its name,
  were in the log like the rest: `type-at` on the word `is` answered with `expect_eq`, and
  `vo query callers ... expect_eq` would have listed every example. The settle step removes them
  (`ex_goes` in `src/doc.c`; case `query/examples_refs_builtin`).
- **T009**: there is one step case, `edit/rename_example_unread`, with both kinds of unread line and
  the JSON step in it; `edit/rename_examples_kinds` runs on a copy of the shared program without the
  unread lines, so that it can end with a passing `vo test`.
- **T021**: the impact cases are golden cases in `tests/cases/query/` (`examples_impact_*`, with
  `examples/geo.vo`), not a step case; nothing in them writes files.
- **T019**: no separate request for the published diagnostics of the shared program; `lsp.py` checks
  them on its own program with an example that does not check.

## Known limits

- **W0604 is printed for every unread example line of the program on every edit**, whether or not the
  line has anything to do with the edit (FR-011 as written). A program with one broken example gets
  the warning on each `vo edit` until the example is corrected.
- A refused rename lists the diagnostics the rename would cause in code only; those it would cause in
  example lines are dropped like every other diagnostic of an example.
- A use in an example does not count for the unused-item warnings of `vo check` (spec, Out of Scope).
