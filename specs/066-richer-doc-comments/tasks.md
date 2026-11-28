---

description: "Task list for vo-lang spec 066: Richer doc comments without new syntax"
---

# Tasks: Richer doc comments without new syntax

**Input**: Design documents from `specs/066-richer-doc-comments/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R13), data-model.md, contracts/cli.md,
quickstart.md

**Tests**: REQUIRED (constitution IV). Each phase's golden cases land first and fail before its code.

**Organization**:
- Setup: the test area and the survey of programs that already have example lines.
- Foundational: the one function that splits an item's doc comment into its lines. All three stories
  read it.
- US1 (P1) examples run under `vo test`.
- US2 (P2) several examples in the doc record. US3 (P3) paragraphs. US2 and US3 touch the same two
  functions in `src/doc.c`, so they are done one after the other; neither needs US1.
- Polish: reference and its cut, catalog, guide, changelog, speed, the full suite.

## Format: `[ID] [P?] [Story] Description`

## Conventions

- **Outputs, identifiers, the code**: contracts/cli.md, whose `geo.vo` is the program of most cases.
  Decisions: research.md R1 to R13. Line kinds and fields: data-model.md.
- **Line kinds, verbatim from data-model.md**: an example line is "`#` and five spaces, then text"; an
  empty comment line is "`#` and nothing else"; a description line is "anything else".
- **No new source file.** Models to read first: `doc_comments`, `doc_item_fields`, `doc_print_item`
  and the hover records in `src/doc.c`; `parse_uses_only` and `parse_members` in `src/parse.c`;
  `list_entry` and `run_file_tests` in `src/testrun.c`; the file selection for `vo test` in
  `src/main.c` (`f->std`, `pkg_of_path`).
- **Golden cases**: files `NAME.vo`, `NAME.cmd`, `NAME.code`, `NAME.out` as in `tests/cases/doc/` and
  `tests/cases/query/`. Accept with `--accept` and review the diff. Each case whose output has a new
  field, kind or code has a `--json` twin.
- **Existing golden cases may change only** as T002 lists (programs with example lines under
  `vo test`) and where a doc record is printed in JSON (the added `summary` and `examples`). Any other
  change is a bug in the task.
- **C rules**: zero warnings; every heap pointer held across an allocation is rooted; after T010 and
  T011 run `tests/run.sh --stress 1` on `tests/cases/doc_examples`.
- `make quick AREA=doc` between edits; `make test` once, in T028; the gate is not run. Never two
  suites at once.

---

## Phase 1: Setup

- [X] T001 Add the directory `tests/cases/doc_examples/` and make `tools/quick.sh` run it, together
  with `tests/cases/test` and `tests/cases/query`, for the area `doc`.
- [X] T002 Survey (research R11): list every program under `tests/cases/` and `examples/` that has a
  line matching `^ *#     ` (7 files today) and, for each, whether a case runs `vo test` on it and
  whether each such line is a true `EXPR is VALUE`. Write the list into
  `specs/066-richer-doc-comments/results.md` under "Programs with example lines"; it is the only set
  of existing `vo test` outputs allowed to change.

---

## Phase 2: Foundational

- [X] T003 In `src/doc.c`, move the walk at the top of `doc_comments` (from `items[index]` upwards
  over comment and annotation nodes on adjacent lines) into `long doc_block_top(long file, Vec *items,
  long index)`, returning the index of the topmost node of the block (`index` when there is none), and
  call it from `doc_comments`. Add `long doc_is_blank(long file, Node *comment)`: 1 when the comment is
  `#` and nothing else. Prototypes in `src/vo.h`. No output changes: `make quick AREA=doc` passes with
  no case accepted.

**Checkpoint**: one function says where an item's doc comment starts; `doc_is_example` and
`doc_is_blank` classify its lines.

---

## Phase 3: User Story 1 - An example that is wrong fails the tests (Priority: P1) 🎯 MVP

**Goal**: `vo test` runs every example line of the program's own doc comments as a test.

**Independent Test**: the cases of `tests/cases/doc_examples/`: examples that pass, fail, stop with a
runtime error, are malformed and do not check; `vo check` silent on all of them.

### Tests for User Story 1 (write first, see them fail)

- [X] T004 [P] [US1] Cases `pass` and `fail` (+ `_json`) in `tests/cases/doc_examples/`: `geo.vo` of
  contracts/cli.md under `vo test`; in `fail` the second example's value is `1.0`. Expected: two tests
  counted; the failing report has the identifier `fail.vo::dist2#2`, the example's line, expected
  `1.0`, actual `0.0`, in the form of a failing `expect_eq`; the failing exit status.
- [X] T005 [P] [US1] Cases `runtime_error`, `private`, `members`, `above_test`, `blank_line` in
  `tests/cases/doc_examples/`: an example dividing by zero (reported with its R code at the example's
  line, the next example still runs); an example of a function that is not exported; examples above a
  record, a variant, a field (`Point.x#1`) and a case; example lines above a `test` and a `prop` (not
  run, not counted); an example separated from its item by a blank line (not run).
- [X] T006 [P] [US1] Cases `form` and `unchecked` (+ `_json`) and `check_silent` in
  `tests/cases/doc_examples/`: a line `#     dist2 gives 25.0` is E0605 at the text; an example naming
  `dist3` and one with `is "25"` are the ordinary name and type codes at their spans in the comment
  line, all in one pass with an unrelated error elsewhere in the file, and nothing runs;
  `check_silent` runs `vo check` on the same program and prints no diagnostic.
- [X] T007 [P] [US1] Cases `list` (+ `_json`), `select` and `effects` in `tests/cases/doc_examples/`:
  `vo test --list` prints `ID (example, FILE:LINE:COL)` and the example's text as its documentation,
  JSON `"test_kind":"example"`; `--test 'select.vo::dist2#2'` runs that one, `--spec X` selects no
  example; an example of a function declared `uses clock` checks and lists `uses clock`, and an example
  of a pure function that calls a `uses clock` function is the E05xx an undeclared effect in a test
  gets.
- [X] T008 [P] [US1] Case `package_std` in `tests/cases/doc_examples/` (a directory case with a
  package, modelled on a `tests/cases/packages/` case): a program importing a package item and a
  `std` item that have examples; `vo test` counts only the program's own examples.

### Implementation for User Story 1

- [X] T009 [US1] In `src/parse.c`, add `Node *parse_example_only(int file, Token *toks)` beside
  `parse_uses_only`, saving and restoring the same parser state: `parse_expr`, then an identifier token
  whose text is `is`, then `parse_expr`, then end of tokens. It returns an `N_TEST` node flagged
  `NF_EXAMPLE` (new flag in `src/vo.h`) whose body is a block holding one call statement
  `expect_eq(...)` with the arguments in the order that makes `VALUE` the expected one, every node
  positioned in the comment's bytes. Unlike `parse_uses_only` it keeps the diagnostics of a lex or
  parse error; when the form is wrong and no such diagnostic was made it reports E0605
  `example_form` over the text ("An example is `EXPR is VALUE`."). Confirm first in `docs/errors.md`
  that E0605 is free and take the next free E06xx otherwise, correcting contracts/cli.md and
  research R3.
- [X] T010 [US1] In `src/loader.c`, after a file is parsed, when `opt_cmd == CMD_TEST` and the file is
  the program's own (the test `src/main.c` uses to choose test files: not `f->std`, no package or the
  program's own package): for each `N_FN`, `N_RECORD` and `N_VARIANT` item, walk its doc comment with
  `doc_block_top`, and for each line where `doc_is_example` holds call `lex_range(file, start + 6,
  len)` and `parse_example_only`; name the node `ITEM#N` (N from 1 per item), give an example of a
  function that function's `uses` node, and collect it. Do the same over the member lists of records
  and variants (`OWNER.MEMBER#N`; the comments `parse_members` keeps directly above a member). Append
  the collected nodes to the end of the file's items after the walk. First settle research R5's open
  point with a function whose `uses` names an effect parameter; record the outcome in research.md.
- [X] T011 [US1] In `src/testrun.c` `list_entry`: for `NF_EXAMPLE` print the kind `example`
  (`"test_kind":"example"`) and, as the documentation, the example's text (the comment line from its
  sixth character) in place of `doc_block`. In `src/check_structure.c`, `rule_test_placement` returns
  at once for `NF_EXAMPLE`. Accept T004 to T008 and review each output against contracts/cli.md.
- [X] T012 [US1] Run the existing cases of `tests/cases/test`, `tests/cases/prop` and the programs of
  T002. Accept only changed counts for the programs T002 lists; where an example is false or
  malformed, correct the program's comment and note it in results.md.

**Checkpoint**: quickstart steps 1 and 2 pass. This is a shippable increment.

---

## Phase 4: User Story 2 - Several examples for one item (Priority: P2)

**Goal**: every example line is shown by `vo doc`, hover and the site.

**Independent Test**: an item with three examples in `vo doc`, `vo doc --json` and
`vo query type-at --json`.

### Tests for User Story 2 (write first, see them fail)

- [X] T013 [P] [US2] Cases `examples` (+ `_json`) in `tests/cases/doc/`: `vo doc ENTRY NAME` on an item
  with three example lines prints three `    example: ` lines in order; JSON has `example` (the first)
  followed by `examples` (all three). An item with one example in the same program prints as today
  and its JSON has `examples` with one entry; an item with none has neither field.
- [X] T014 [P] [US2] Case `hover_examples_json` in `tests/cases/query/`: `type-at --json` at a call of
  the three-example item; its `doc` object equals the record of T013.

### Implementation for User Story 2

- [X] T015 [US2] In `src/doc.c`: `doc_comments` sets `out[1]` to every example line joined by a
  newline (was: the topmost only); `doc_item_fields` writes `example` as the text up to the first
  newline and then `examples` as the list of lines; `doc_print_item` prints one `    example: ` line
  per line when `full`. Check the two hover callers (`doc_item_fields` at the hover records) need no
  change. Accept T013, T014 and the existing JSON cases that gain `examples`.
- [X] T016 [P] [US2] `tools/site.py`: an item's page shows each entry of `examples`
  (`r.get("examples")`) in the block that shows `example` today.
- [X] T017 [P] [US2] `tests/doc_conformance.py`: run every entry of `examples` where it runs `example`
  today; an item with no example fails as before. Add a second example line to one item of
  `std/text.vo` (an edge case of `pad_left`: the text already long enough) so the path is used.

**Checkpoint**: quickstart step 3's example lines appear everywhere.

---

## Phase 5: User Story 3 - Descriptions with paragraphs (Priority: P3)

**Goal**: an empty comment line separates paragraphs; lists show the first.

**Independent Test**: an item with two paragraphs in `vo doc` (one item, and a list) and `type-at`,
text and JSON.

### Tests for User Story 3 (write first, see them fail)

- [X] T018 [P] [US3] Cases `paragraphs` (+ `_json`) and `paragraphs_list` in `tests/cases/doc/`:
  `vo doc ENTRY NAME` on `dist2` of contracts/cli.md prints two indented paragraphs with an empty line
  between and then the examples; JSON `description` has `\n\n` between them and `summary` is the
  first; the list form (`vo doc ENTRY` or the package form that lists) shows the first paragraph only.
  The same program has items whose comments have: two empty comment lines in a row, one at the top,
  one at the bottom, one between two example lines; each gives no empty paragraph ("No leading,
  trailing or doubled separator").
- [X] T019 [P] [US3] Cases `hover_paragraphs` (+ `_json`) in `tests/cases/query/`: `type-at` at a call
  of that `dist2`: text prints today's line, the signature and both paragraphs; JSON `doc` equals the
  record of T018.

### Implementation for User Story 3

- [X] T020 [US3] In `src/doc.c` `doc_comments`: a line where `doc_is_blank` holds appends `\n\n` when
  the description so far is not empty and does not end with `\n\n`, and is otherwise skipped; other
  description lines are joined by a space except directly after a break; a trailing break is removed.
- [X] T021 [US3] In `src/doc.c`: `doc_item_fields` writes `summary` (the description up to its first
  `\n\n`) right after `description`, "present whenever `description` is"; `doc_print_item` prints the
  summary when `full` is 0 and, when `full`, each paragraph indented by four spaces with an empty
  line between. In `src/query.c`, the text form of `type-at` prints the paragraphs the same way.
  Accept T018, T019 and the existing JSON cases that gain `summary`; every existing text output is
  unchanged.
- [X] T022 [P] [US3] `tools/site.py`: confirm an item's page renders `description` with its
  paragraphs (the text goes into Markdown as it is) and that the module tables still use the module's
  description; change nothing unless a page is wrong.

**Checkpoint**: quickstart step 3 passes in full.

---

## Phase 6: Polish & Cross-Cutting Concerns

- [X] T023 `docs/reference.md`: rewrite the sentence on doc comments in the section on queries to say
  that a doc comment may have several `#     EXPR is VALUE` lines, that `vo test` runs them, and that
  a `#` line alone separates paragraphs; cut the same number of tokens elsewhere and name the cut in
  `CHANGELOG.md`. `python3 tests/ref_examples.py` must report at most 15,000 tokens and 0 problems.
- [X] T024 [P] `docs/errors.md`: the entry for E0605 `example_form` with meaning, example and fix in
  the catalog's form; the catalog coverage check finds case `form` of T006.
- [X] T025 [P] `site/docs/guide/tests.md` and `site/docs/tools/query.md`: a short section "Examples in
  comments are tests" with `geo.vo`, the failing report and the identifier; the query page's
  paragraph on doc comments shows two examples and two paragraphs. No development content on the
  site.
- [X] T026 [P] `CHANGELOG.md`: the three changes, the added JSON fields, and the change in behaviour:
  `vo test` now fails on example lines that are false or not `EXPR is VALUE`.
- [X] T027 Speed (SC-005, quickstart step 5): generate 200 documented functions with one example each
  in the scratch directory, time `vo test` with and without the example lines on the native build,
  and write both figures to `specs/066-richer-doc-comments/results.md`.
- [X] T028 `make test` once. Then `tests/run.sh --stress 1` on `tests/cases/doc_examples`,
  `tests/cases/doc` and `tests/cases/query`. Write the outcome, the reference's token count and the
  list of accepted existing cases to `specs/066-richer-doc-comments/results.md`, and set the spec's
  status to Implemented.

---

## Dependencies & Execution Order

- Setup (T001, T002) → Foundational (T003) → the stories → Polish.
- **US1** needs T003 only. T009 → T010 → T011 → T012.
- **US2** needs T003 only; it does not need US1. T015 before T016 and T017.
- **US3** needs T003; it follows US2 only because T020 and T021 edit the functions T015 edits.
- Polish: T023 to T026 after the story they describe; T027 after US1; T028 last.

### Parallel Opportunities

- T004 to T008 (five sets of cases, separate files) together, before T009.
- T013 and T014 together; T016 and T017 together after T015.
- T018 and T019 together; T022 beside T021.
- T024, T025 and T026 together.
- US1's implementation (`parse.c`, `loader.c`, `testrun.c`) and US2's (`doc.c`) touch different files
  after T003 and could be done side by side; the suites still run one at a time.

## Implementation Strategy

1. **MVP**: Setup, Foundational, US1. Stop and validate with quickstart steps 1 and 2: examples are
   checked, which is the value of the feature.
2. **US2**, then **US3**: documentation output only; each is validated by its own cases.
3. **Polish**: the reference cut is the one task that can block shipping (constitution V); if no cut
   of the needed size is found, the sentence is shortened until it fits.
