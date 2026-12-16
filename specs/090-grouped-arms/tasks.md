---

description: "Task list for vo-lang spec 090: Several cases in one match arm"
---

# Tasks: Several cases in one match arm

**Input**: Design documents from `specs/090-grouped-arms/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R7), data-model.md, contracts/grouped-arms.md,
quickstart.md

**Tests**: REQUIRED (constitution IV). Golden cases land first and fail (`case a, b` is E0110 today).

**Organization**:
- Foundational: the parser and the flag (both stories parse groups).
- US1 (P1) variant and `result` groups; US3 (P1) formatting, tools, grammar, diagnostics; US2 (P2)
  `int`/`str` value groups.
- Polish: reference with a cut, catalog, guide (with 7b's cleanup pattern), CHANGELOG, results.
  `make test` and the long runs are deferred to the end of the feedback batch (the user's call).

## Conventions

- **Surface**: exactly contracts/grouped-arms.md (grammar, E0416's message verbatim). Decisions:
  research.md R1–R7.
- New golden cases in `tests/cases/match_groups/`; fmt cases as `tests/cases/fmt/*` (`NAME.vo`,
  `NAME.expected.vo`, `.code`, `.cmd` `fmt {}`).
- Between edits: `make quick AREA=match` (check, parse, fmt, run, query, edit, doc, lsp, fmt_corpus).
- **No existing golden case may change**, nor any existing program's formatting.

---

## Phase 1: Foundational (blocking)

- [X] T001 [P] Write `tests/cases/match_groups/key_handler.vo` (`run {}`), `.out`, `.code`: a `Key`
  variant of 12 cases (one with a payload `char(str)`), `on_key` with `case char(c)`, two single arms and
  one group of 9 cases returning `[]`; `main` calls it for several keys and prints the results; and
  `check` of it shows no W0703 (the function has under 50 statements; add a `.cmd`-less case that runs).
- [X] T002 [P] Write `tests/cases/match_groups/errors.vo`, `.cmd` (`check {}`), `.out`, `.code`: a group
  missing a case (E0401, its fix adding one arm), a case twice in one group and once across arms (E0402
  at the repeated pattern each), `case a(x), b` (E0416 at `x`, the contract's message), `case a(_), b`
  clean, a trailing comma `case a, {` (E0110 with the fix removing `,`).
- [X] T003 Run both; confirm failure (E0110 for `case a, b`).
- [X] T004 `src/vo.h`: `#define NF_ARM_JOINED (16384) /* spec 090: N_ARM whose case runs the next arm's
  body (its own C is 0) */` (16384 is free on `N_ARM`: `NF_PAIR`/`NF_FX_PARAM` are on other kinds).
  `src/parse.c` `T_MATCH`: after an arm's pattern (name with optional `(...)`, or a value), if the next
  token is `,`, finish this arm with `NF_ARM_JOINED` and no body (its span through the `,`), push it, and
  parse the next pattern as a new `N_ARM` (`case` is not repeated); a `{` right after `,` is E0110 with a
  fix removing the `,`; a pattern followed by `{` ends the group as today.
- [X] T005 `src/check.c`: in `check_match` and `check_value_match`, for an `N_ARM` with `NF_ARM_JOINED`:
  check the pattern as today (`check_arm` without `check_block`, which must skip a null body; the value
  path likewise), and treat the run of joined arms plus the arm with the body as one group: if any arm
  of the group has a binding (`b`), E0416 at the binding with the contract's message (`$1` the name,
  `$2` another case of the group); termination (`all_end`) counts the group's body once. `has_unknown_arm`
  and `report_missing_cases` unchanged.
- [X] T006 `src/compile.c` `cmatch`: keep a list of pending jumps for the current group; for a joined arm
  emit its test (`OPC_JTAG_NE` or `c_value_arm`), `c_cover(arm, COV_CASE)`, then `c_jump(OPC_JMP, ...)`
  pushed on the group's list, then `c_target(next, c_here())`; for the arm with the body, emit its test
  and coverage, patch the group's pending jumps to here (the body's start) with `c_patch_all`, compile
  the body as today, and clear the list. `c_find_appends` (`compile.c:473`) skips null bodies.
- [X] T007 `src/check_structure.c` `N_ARM`: a joined arm normalizes as `case NAME,` (no body); and any
  other walker over `N_MATCH` arms that reads `arm->c.n` (`grep -n "c.n" src/*.c` near N_ARM/N_MATCH
  uses: lint, effects, coverage, query) skips null bodies.
- [X] T008 `make` (zero warnings); run T001–T002; fix until they pass.

---

## Phase 2: User Story 1 - Variant and result groups (Priority: P1) 🎯 MVP

**Independent Test**: `tests/cases/match_groups/shapes` (variant and result parts).

- [X] T009 [P] [US1] Write `tests/cases/match_groups/shapes.vo` (`run`): vo-postgres' `TcpError`-like
  variant with 6 cases in one group plus 2 single arms; a `result[int]` matched with `case ok(_),
  err(_) { ... }` (one group covering both); vositegen's two-case group (`case usage, check {}`);
  `case some(_), none` on an `Option`; each printing which arm ran for every case. Write `.out` by hand.
- [X] T010 [US1] Run; fix until it passes; `vo query refs` on a case used in a group lists that use;
  `vo edit rename` of that case renames it in the group (add both as `.cmd` cases next to the shapes
  case: `query refs shapes.vo CASE`, `edit rename --dry-run ...`).

---

## Phase 3: User Story 3 - Formatting, tools and diagnostics (Priority: P1)

**Independent Test**: `tests/cases/fmt/grouped_arms*`, `tests/grammars.py`, `tests/fmt_corpus.py`.

- [X] T011 [P] [US3] Write `tests/cases/fmt/grouped_arms.vo` (badly spaced groups: `case a ,b,c{`, a
  group longer than the line width) and `grouped_arms.expected.vo` (`case a, b, c {`; the long one with
  one pattern per line, indented one more level, `{` after the last), `.cmd` `fmt {}`, `.code` 0.
- [X] T012 [US3] `src/fmt.c` `N_MATCH`: for a joined arm print `case` (only for the first of a group),
  the pattern, `, `, and no newline; the last prints the pattern and the block as today; if the whole
  group's text would pass the width the formatter uses for long expressions (find its constant in
  `src/fmt.c`), put each pattern on its own line after `case`, indented one more level. Run T011 and
  `python3 tests/fmt_corpus.py` (idempotent everywhere).
- [X] T013 [US3] `editors/tree-sitter-vo/grammar.js` `match_arm`: `'case'`, then one pattern or a
  comma-separated list of binding-free patterns (the same choices as today: case name with optional
  `(_)` or `()`; a value), then `field('body', $.block)`; a binding `(name)` only in the single-pattern
  form; `make grammars`; add a grouped arm to the grammar test input `tests/grammars.py` uses (find
  where it reads examples); `python3 tests/grammars.py`.
- [X] T014 [US3] LSP: `make quick AREA=match` runs `lsp.py`; open `shapes.vo` through it (hover on a case
  in a group, go to definition) by adding one request to `tests/lsp.py`'s groups if the harness allows a
  file of choice; otherwise confirm hover by hand and note it in results.

---

## Phase 4: User Story 2 - Value groups (Priority: P2)

**Independent Test**: the value part of `tests/cases/match_groups/shapes` (or `values`).

- [X] T015 [P] [US2] Write `tests/cases/match_groups/values.vo` (`run`): veamo's HTML tag groups (`case
  "s", "strike", "del"`, `case "i", "em"`, `case "p", "div"`, `else`), an `int` match with `case 1, 2, 3`
  and a module constant in a group, printing the arm for each input; and in `errors.vo` (T002) a value
  repeated across a group (the value arms' repeat error, E0402).
- [X] T016 [US2] Run; fix the value path (T005/T006 cover it) until it passes.

---

## Phase 5: Polish & Cross-Cutting Concerns

- [X] T017 [P] `docs/reference.md`: the `match` rule gains "several cases or values may share an arm,
  `case a, b { }`, binding nothing (E0416)"; the statements table's `match` example shows a group
  (`case a, b { }`); cut as many words elsewhere; `python3 tests/ref_examples.py` ≤ 15,200, 0 problems.
- [X] T018 [P] `docs/errors.md`: `## E0416 grouped_arm_binding` (summary, Fixable: no, explanation from
  research R2, an example that `catalog.py` checks); a clause in E0401 ("a case listed in a group counts")
  and E0402 ("also within one group"). `python3 tests/catalog.py`.
- [X] T019 [P] `site/docs/guide/records-and-variants.md` "## match": a grouped arm with its `output`;
  `site/docs/guide/results-and-errors.md`: "Ignoring a result on purpose" (spec 090's 7b): the cleanup
  pattern (a `match` with an empty `err` arm, or a helper that logs the error) and why there is no
  `ignore`; `python3 tests/site_examples.py`.
- [X] T020 [P] `CHANGELOG.md` `## Unreleased`: grouped arms and E0416 (spec 090); no `ignore`
  (finding 7b declined).
- [X] T021 `make quick AREA=match` and `AREA=docs`; `tests/run.sh tests/cases` (all golden cases);
  `tests/run.sh --stress 1 tests/cases/match_groups`.
- [X] T022 Write `specs/090-grouped-arms/results.md`; spec.md Implemented (date; not released; long
  tests pending); `docs/reports/feedback-veamo-2026-12-09.md` row 7 "done (spec 090: grouped arms; ignore(r)
  declined)". Commit.

---

## Dependencies & Execution Order

- T001, T002, T009, T011, T015 (tests) can be written first, in parallel.
- T003 → T004 → T005 → T006 → T007 → T008 (parser, checker, compiler: one chain).
- US1 (T010), US3 (T012–T014), US2 (T016) after T008; T012 (fmt.c) and T013 (grammar) in parallel.
- Polish after the stories; T017–T020 in parallel; T021 → T022.

## Parallel Example

```text
Together: T001, T002, T009, T011, T015 (all test files)
Together after T008: T012 (formatter), T013 (tree-sitter grammar)
Together at the end: T017 (reference), T018 (catalog), T019 (guide), T020 (CHANGELOG)
```

## Implementation Strategy

- **MVP**: Phase 1 + US1: variant groups check, run and report errors.
- US3 next (fmt and grammar must keep every program formatting the same); US2 last.
- One commit after T022: "spec 090: several cases in one match arm".
