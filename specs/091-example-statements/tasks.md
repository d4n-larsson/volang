---

description: "Task list for vo-lang spec 091: Statements before an example's expression"
---

# Tasks: Statements before an example's expression

**Input**: Design documents from `specs/091-example-statements/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R4), data-model.md, contracts/example-form.md,
quickstart.md

**Tests**: REQUIRED (constitution IV). Golden cases and `tests/example_forms.py` land first and fail.

**Organization**:
- No setup or foundational phase: one parser function changes.
- US1 (P1) statements in a program's examples; US2 (P1) one rule for std and programs (the std check,
  the reference and the catalog).
- Polish: guide, CHANGELOG, wiring, results. `make test` and the long runs are deferred to the end of the
  feedback batch (the user's call).

## Conventions

- **Surface**: exactly contracts/example-form.md; E0605's new message verbatim. Decisions: R1–R4.
- Golden cases in `tests/cases/doc_examples/` (`NAME.vo`, `NAME.cmd` as `test {}` or `test --list {}`,
  `.out`, `.code`), as the existing ones there.
- Between edits: `make quick AREA=docs`.
- **No existing golden case may change.**

---

## Phase 1: User Story 1 - Setup statements in a program's example (Priority: P1) 🎯 MVP

**Goal**: `#     let b = ...; twice(b) is 4` passes `vo test`.

**Independent Test**: `tests/cases/doc_examples/statements*`.

- [X] T001 [P] [US1] Write `tests/cases/doc_examples/statements.vo` with `.cmd` `test {}`, `.out`, `.code`:
  the contract's passing rows on documented functions (`twice` with `let b = new Box {...}; twice(b) is
  4`; `let s = new list[int]; push(s, 1); count(s) is 1`; a line whose block and string hold `;`:
  `let f = fn() -> str { let t = "a;b"; return t; }; size(f()) is 3`), one failing row (`twice(b) is 5`)
  so the output shows the failure naming the example; and `statements_list` (`.cmd` `test --list
  {dir}/statements.vo`) listing them.
- [X] T002 [P] [US1] Write `tests/cases/doc_examples/statements_bad.vo` with `.cmd` `test {}`: `#     let a =
  1;` (E0605 with the new message), and a statement with an unknown name (`let b = nothing(); 1 is 1`:
  E0201 pointing into the example line).
- [X] T003 [US1] Run both; confirm failure (E0110 at `let`).
- [X] T004 [US1] `src/parse.c` `parse_example_only`: scan the line's tokens for the last `T_SEMI` at
  depth 0 (count `(`/`[`/`{` up and their closers down); if found, parse statements with `parse_stmt()`
  until the token position passes it, collecting them (stop on `p_failed()`), then parse `EXPR is VALUE`
  as today; build the block as the statements followed by the `expect_eq` statement. If the part after
  the last `;` is empty or not `EXPR is VALUE`, E0605 with "An example is `EXPR is VALUE`, after any
  statements: `let b = ...; f(b) is 4`." (also for the no-statement case: one message).
- [X] T005 [US1] Run T001–T002 (read every line before recording the `.out`s); `make quick AREA=docs`; all
  existing `doc_examples` cases unchanged.

**Checkpoint**: the finding's case works.

---

## Phase 2: User Story 2 - One rule for std and programs (Priority: P1)

**Goal**: std's examples parse with the program parser; the docs state one form.

**Independent Test**: `python3 tests/example_forms.py`; `python3 tests/ref_examples.py`; `python3
tests/catalog.py`.

- [X] T006 [P] [US2] Create `tests/example_forms.py` per research R3: `vo doc --json` over every std
  module (`vo doc --json` with no argument lists all), keep items' `examples`; write `examples.vo` with
  one `fn f() -> int { return 0; }` preceded by a doc comment whose example lines are all of them
  (`#     ` + example); run `vo test --json examples.vo`; fail on any diagnostic whose code starts with
  `E01` (syntax) or is `E0605`, printing the example; print how many examples, how many with statements.
- [X] T007 [US2] Run it against the build before T004 (expect failures: the 102 with statements) and after
  (expect none).
- [X] T008 [P] [US2] `docs/reference.md`: in the doc-comment sentence, after "`#     EXPR is VALUE`: an
  example, which `vo test` runs" add "; statements may come first, `let b = ...; f(b) is 4`"; cut as many
  words elsewhere; `python3 tests/ref_examples.py` ≤ 15,200, 0 problems.
- [X] T009 [P] [US2] `docs/errors.md` E0605: the form with statements in the explanation and the new
  message; `python3 tests/catalog.py`.

---

## Phase 3: Polish & Cross-Cutting Concerns

- [X] T010 [P] `site/docs/guide/tests.md` (where doc examples are described): one example with a `let`
  first and a sentence that std's examples use the same form; `python3 tests/site_examples.py`.
- [X] T011 [P] `CHANGELOG.md` `## Unreleased`: program doc examples accept statements before `EXPR is
  VALUE`, as std's do (spec 091).
- [X] T012 Wire `example_forms.py` into `Makefile`'s test list and `tools/quick.sh`'s `docs` scripts;
  `make quick AREA=docs`; `tests/run.sh tests/cases` (all golden cases).
- [X] T013 Write `specs/091-example-statements/results.md`; spec.md Implemented (date; not released; long
  tests pending); `docs/reports/feedback-veamo-2026-12-09.md` row 9 "done (spec 091)". Commit.

---

## Dependencies & Execution Order

- T001, T002, T006 (tests) first, in parallel. T003 → T004 → T005.
- T007 after T004. T008, T009 in parallel after T004.
- Polish after both stories; T010, T011 in parallel; T012 → T013.

## Parallel Example

```text
Together: T001, T002 (golden cases), T006 (example_forms.py)
Together after T004: T008 (reference), T009 (catalog), T010 (guide), T011 (CHANGELOG)
```

## Implementation Strategy

- **MVP**: US1 (T001–T005).
- US2 makes the one-rule claim checked.
- One commit after T013: "spec 091: statements before an example's expression".
