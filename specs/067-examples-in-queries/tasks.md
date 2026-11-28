---

description: "Task list for vo-lang spec 067: Queries and edits see the names in examples"
---

# Tasks: Queries and edits see the names in examples

**Input**: Design documents from `specs/067-examples-in-queries/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R10), data-model.md, contracts/cli.md,
quickstart.md

**Tests**: REQUIRED (constitution IV). Each phase's golden cases land first and fail before its code.

**Organization**:
- Setup: the shared program and the test area.
- Foundational: quiet reading of examples when the reference log is on (R1 to R4). Every story is this
  mechanism seen through one command, so after this phase most stories need cases and no code.
- US1 (P1) rename, with the one piece of story code: W0604. US2 (P1) refs and callers. US3 (P2)
  add-field. US4 (P3) type-at and the language server. US5 (P3) impact.
- Polish: reference sentence, catalog, site pages, changelog, the full suite.

## Format: `[ID] [P?] [Story] Description`

## Conventions

- **Outputs and the warning**: contracts/cli.md, whose `main.vo` is the program of most cases.
  Decisions: research.md R1 to R10. Modes and states: data-model.md.
- **Reading modes, verbatim from data-model.md**: off for "`vo check`, `vo run`, `vo build`,
  `vo fmt`"; loud for "`vo test`"; quiet when "the reference log is on and the run is not `vo test`".
- **No new source file.** Read first: `doc_examples_add` and `ex_on` in `src/doc.c`; `check_program` in
  `src/loader.c`; `diag_add` and `diag_mute` in `src/diag.c`; `q_load`, `q_note`, `q_ref`, `q_expr_at`
  in `src/query.c`; `cmd_edit`, `ed_recheck`, `ed_check_refs` in `src/edit.c`.
- **Golden cases**: `NAME.cmd`, `NAME.code`, `NAME.out` beside a shared program directory, as
  `tests/cases/query/hover*`; a case that edits files and then runs `vo test` is a step case (a folder
  with `steps`, model: `tests/cases/edit/add_field/`). Accept with `--accept` and review the diff. A
  `--json` twin wherever a new value or the warning appears.
- **No existing golden case may change** (FR-016). The only allowed exception is a case whose program
  has example lines and runs a query or an edit: none is known; list any found in results.md.
- **C rules**: zero warnings; every heap pointer held across an allocation is rooted; after T006 run
  `tests/run.sh --stress 1` on `tests/cases/query` and `tests/cases/edit`.
- `make quick AREA=query` between edits; `make test` once, in T027; the gate is not run. Never two
  suites at once.

---

## Phase 1: Setup

- [X] T001 Create the shared program `tests/cases/query/examples/main.vo`: `main.vo` of
  contracts/cli.md (no line numbers) extended with a constant used in an example, a variant with a
  case used in an example of another function, a field read in an example (`p.x`), and one function
  whose only example does not check (`#     undefined_name(1) is 1`). Keep the first 15 lines as the
  contract prints them so its positions hold.
- [X] T002 [P] Make `tools/quick.sh` run `tests/cases/query`, `tests/cases/edit`,
  `tests/cases/doc_examples` and the scripts `lsp.py` and `example_quiet.py` for the area `query`.

---

## Phase 2: Foundational (quiet reading)

- [X] T003 Write `tests/example_quiet.py` (about 40 lines; add it to the script list of `make test`
  in `Makefile`): for every `.vo` under `tests/cases/doc_examples`, `tests/cases/doc` and
  `tests/cases/query/examples`, the diagnostics of `vo check --json FILE` must equal the diagnostic
  records `vo query --json refs FILE main` prints (a query on a name that may not exist: compare the
  diagnostic records only), and `vo check` must print no record positioned in an example line. It
  fails today only if a query prints example diagnostics; it is the guard for T004 to T006.
- [X] T004 In `src/loader.c` `check_program`: set `ex_on` to 1 when `mode == 2 && !opt_status`, to 2
  when `q_collect` is on otherwise, else 0. In `src/doc.c` `ex_of_block`, when `ex_on == 2`, register
  the span (file, start + 6, end) of each example line in a list before `lex_range`, and keep the
  span's index on the test node it yields.
- [X] T005 In `src/diag.c` `diag_add`: when `ex_on == 2` and (file, start) lies in a registered span,
  return the record unlisted (as under `diag_mute`: no entry in `diag_arr`, no counter moved) and, when
  the severity is an error, mark the span unread. First do research R2's verification: with
  T003's script and a temporary trace, confirm that every diagnostic an example causes is positioned in
  its line (E0605, lex and parse errors, E0201, E0301, E0501, E0202); if one is not, stop and record it
  in research.md before going on.
- [X] T006 In `src/doc.c`, `doc_examples_settle()`, called at the end of `check_program` when
  `ex_on == 2`: for each span marked unread, remove from `q_log` and `q_exprs` every entry whose node
  lies in the span, and remove the example's test node from its file's items; keep the unread spans in
  a list (`ex_unread`, with file, start, end) for T011; clear the registered spans. A span whose
  example did not parse has no node: only the list entry. Prototypes in `src/vo.h`. Then: T003 passes;
  `make quick AREA=query` passes with no case accepted (FR-016).

**Checkpoint**: `vo query refs tests/cases/query/examples/main.vo dist2` lists the uses in examples;
`vo check` on the same file prints nothing new.

---

## Phase 3: User Story 1 - A rename reaches the examples (Priority: P1) 🎯 MVP

**Goal**: `vo edit rename` renames uses in example lines and says which lines it could not read.

**Independent Test**: step cases that rename and then run `vo test`.

### Tests for User Story 1 (write first, see them fail)

- [X] T007 [P] [US1] Step case `tests/cases/edit/rename_examples/` (copy of contracts/cli.md's
  `main.vo`; steps: `vo test main.vo`, `vo edit rename --dry-run main.vo dist2 distance2`,
  `vo edit rename main.vo dist2 distance2`, `vo test main.vo`, `keep main.vo`): 4 changes, two at
  `main.vo:7:7` and `main.vo:8:7`; the second `vo test` prints `PASS distance2#1` and `#2`.
- [X] T008 [P] [US1] Step case `tests/cases/edit/rename_examples_kinds/` on a copy of T001's program:
  rename the record, the field, the variant's case and the constant one after the other, `vo test`
  after each; every use in an example follows and every example still passes.
- [X] T009 [P] [US1] Step case `tests/cases/edit/rename_example_unread/` (+ a `--json` step): the
  program has one example that does not check and one that is not `EXPR is VALUE`, both naming the
  target; the rename succeeds with exit 0, changes the other places, leaves those two lines as they
  are, and prints one W0604 for each before the change lines; `vo check main.vo` afterwards prints no
  diagnostic.
- [X] T010 [P] [US1] Cases `rename_examples_refused` in `tests/cases/edit/`: a rename to a name that is
  taken is refused with today's message and exit status, and `keep main.vo` shows no example line
  changed.

### Implementation for User Story 1

- [X] T011 [US1] In `src/edit.c` `cmd_edit`, after the verification and before the change lines: for
  each entry of `ex_unread` left by the second check (`ed_recheck`) in a file of the program, add the
  diagnostic W0604 `example_not_read`, a warning at the span, "This example was not read: it does not
  check, so the edit could not reach it. `vo test` reports why." (with `ex_on` back to 0 so it is not
  dropped), mapped to the coordinates the change lines use; emit the warnings in text and JSON before
  the changes; the summary's `warnings` counts them; exit status unchanged. Accept T007 to T010 and
  review each against contracts/cli.md.

**Checkpoint**: quickstart steps 2 and 4 (rename part) pass.

---

## Phase 4: User Story 2 - References and callers include examples (Priority: P1)

**Goal**: `refs` and `callers` list uses in examples, named by `in`.

**Independent Test**: golden cases, text and JSON.

- [X] T012 [P] [US2] Cases `examples_refs` (+ `_json`) and `examples_callers` (+ `_json`) in
  `tests/cases/query/` on T001's program for `dist2`: the output of contracts/cli.md (4 references,
  3 callers; `in example "dist2#1"`, JSON `"in":"example \"dist2#1\""`).
- [X] T013 [P] [US2] Cases `examples_refs_record`, `examples_refs_field`, `examples_refs_case`,
  `examples_refs_const` in `tests/cases/query/`: each lists its uses in example lines; and
  `examples_refs_unread`: the function whose example does not check has only its declaration, and
  nothing about the example is printed on either stream.
- [X] T014 [US2] Accept T012 and T013 and review them. Then check SC-002 by hand on T001's program:
  for `dist2`, `Point` and the field, the positions of `vo query refs` equal the positions of
  `vo edit rename --dry-run`; record the comparison in
  `specs/067-examples-in-queries/results.md`. Code only if an output differs from the contract.

**Checkpoint**: quickstart step 1 passes.

---

## Phase 5: User Story 3 - Adding a field reaches the examples (Priority: P2)

**Goal**: `vo edit add-field` adds the default to record literals in examples.

**Independent Test**: a step case that adds a field and runs `vo test`.

- [X] T015 [P] [US3] Step case `tests/cases/edit/add_field_examples/` (contracts/cli.md's `main.vo`;
  steps: `vo edit add-field --dry-run main.vo Point z: float = 0.0`, the same without `--dry-run`,
  `vo test main.vo`, `keep main.vo`): 7 changes (the declaration and six literals, four in example
  lines); both examples pass.
- [X] T016 [P] [US3] Step case `tests/cases/edit/add_field_example_unread/`: one example builds the
  record but does not check; the edit succeeds, leaves that line, and prints W0604 for it.
- [X] T017 [US3] Accept T015 and T016 and review them; code only if an output differs from the
  contract (the literals come from the reference log, which T006 fills).

**Checkpoint**: quickstart step 3 passes.

---

## Phase 6: User Story 4 - Looking things up inside an example (Priority: P3)

**Goal**: `type-at` and the language server answer inside example lines.

**Independent Test**: golden cases of `type-at`; requests in `tests/lsp.py`.

- [X] T018 [P] [US4] Cases `examples_type_at` (+ `_json`), `examples_type_at_expr`,
  `examples_type_at_is`, `examples_type_at_unread`, `examples_type_at_text` in `tests/cases/query/`:
  at `main.vo:8:7` the answer for `dist2` with its `doc`; at a `new Point { ... }` its type; on the
  word `is`, inside the unread example and in a description line T0004 as today.
- [X] T019 [P] [US4] In `tests/lsp.py`: with T001's program open, hover, definition, references and
  rename at line 8 column 7 give what the same requests give at the call in `main`; references and the
  rename's edit include lines 7 and 8; the published diagnostics of the file contain nothing from the
  unread example; a rename on a program with an unread example still returns its edit (research R6's
  second verification).
- [X] T020 [US4] Accept T018, run T019. If `type-at` rejects an offset inside a comment before
  `q_expr_at` (research R8), let offsets inside a read example's span through in `src/query.c`; if the
  language server chokes on the warning record, make its rename skip `diagnostic` records in
  `src/lsp.c`. Record what was needed in results.md.

**Checkpoint**: quickstart step 5 (first command) passes.

---

## Phase 7: User Story 5 - Impact lists the examples a change affects (Priority: P3)

**Goal**: `vo impact` and `vo test --diff` agree.

**Independent Test**: one program and two diffs through both commands.

- [X] T021 [P] [US5] Step case `tests/cases/query/impact_examples/` (contracts/cli.md's `main.vo`, a
  diff file changing the body of `dist2`, a second diff changing only line 8; steps: `vo impact main.vo
  --diff body.diff`, the same with `--json`, `vo test --list --diff body.diff main.vo`, then both
  commands with `line8.diff`): impact lists `example "dist2#1"` and `"dist2#2"` with role test for the
  first diff and `example "dist2#2"` for the second, and in each pair the tests listed are the same.
- [X] T022 [US5] Accept T021 and review it. If a diff line inside an example line is not mapped to its
  example (research R8: the example's node stands at the end of the items, out of position order), fix
  the mapping in `src/query.c` so it does not assume order. Record what was needed in results.md.

**Checkpoint**: quickstart step 5 passes in full.

---

## Phase 8: Polish & Cross-Cutting Concerns

- [X] T023 `docs/reference.md`, the section on queries: reword "strings, comments and other same-named
  things never match" within its own length so that it says comment text never matches and example
  lines do. `python3 tests/ref_examples.py` must report at most 15,000 tokens and 0 problems.
- [X] T024 [P] `docs/errors.md`: the entry W0604 `example_not_read` (meaning, an example, the fix: make
  the example check, then repeat the edit or correct the line by hand); add `specs/067-examples-in-queries/contracts/codes.md`
  with its row and list the spec in `tests/catalog.py`; add W0604 to `NO_SHORT_EXAMPLE` there with the
  note that it needs `vo edit` (golden case: `edit/rename_example_unread`).
- [X] T025 [P] `site/docs/tools/query.md`, `site/docs/tools/edit.md`, `site/docs/tools/impact.md`: one
  short paragraph each, saying that example lines of the program's own doc comments are read, how a
  use in an example is named, and (edit) W0604. No development content on the site.
- [X] T026 [P] `CHANGELOG.md`: the change, the value of `in`, W0604, and that `vo check`, `vo run` and
  `vo build` still do not read examples.
- [X] T027 `make test` once, then `tests/run.sh --stress 1` on `tests/cases/query`, `tests/cases/edit`
  and `tests/cases/doc_examples`. Measure SC-005 (`type-at` on a generated 2,000-line program with 200
  examples, native build) and SC-004 (`vo check` on a program with 1,000 example lines, before and
  after). Write the outcomes, the reference's token count and any existing case that changed to
  `specs/067-examples-in-queries/results.md`, and set the spec's status to Implemented.

---

## Dependencies & Execution Order

- Setup (T001, T002) → Foundational (T003 → T004 → T005 → T006) → the stories → Polish.
- **US1** needs the foundation; T011 is the only story code and US3's T016 needs it (W0604).
- **US2**, **US4**, **US5** need only the foundation and are independent of each other and of US1.
- **US3** needs the foundation, and T011 for its unread case.
- Polish: T023 to T026 after the stories; T027 last.

### Parallel Opportunities

- T007 to T010 together, before T011.
- T012 and T013 together; T015 and T016 together; T018 and T019 together.
- After the foundation, the case-writing of US2, US4 and US5 can go side by side with US1.
- T024, T025 and T026 together.

## Implementation Strategy

1. **Foundation first, with its guard**: T003 and T005's verification decide whether dropping
   diagnostics by position holds. If it does not, the design changes there, before any story.
2. **MVP**: US1 (rename). It is the case that leaves a program's tests failing today.
3. **US2 and US3**, then **US4 and US5**: mostly cases; code only where a verification of research R8
   or R6 fails.
4. **Polish**: the reference rewording has one word of room; if it does not fit, shorten it.
