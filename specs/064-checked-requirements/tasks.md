---

description: "Task list for vo-lang spec 064: Checked Requirements"
---

# Tasks: Checked Requirements

**Input**: Design documents from `specs/064-checked-requirements/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R12), data-model.md, contracts/vo-spec.md,
contracts/reports.md, contracts/codes.md, quickstart.md

**Tests**: REQUIRED (constitution IV). Each phase's golden cases land first and fail before its code.

**Organization**:
- Setup: the new source file and the test area.
- Foundational: `vo.spec` is found and its entry lines read into a table of IDs. Everything needs it.
- US1 (P1) checked home: malformed lines, repeated IDs, unknown IDs in `@spec` on tests.
- Links (Phase 4): `@spec` on `fn`, the link table, `vo query specs`. Not a story of its own (it is
  US4's first scenario), but US2's JSON, US3 and US4 all read it.
- US2 (P1) status: holes with IDs, the command, states.
- US3 (P2) budgets. US4 (P2) impact. US3 and US4 are independent of each other and of US2.
- Polish: documentation, example, speed, architectures, results.

## Format: `[ID] [P?] [Story] Description`

## Conventions

- **Formats, outputs, codes**: contracts/. Rules quoted verbatim where a task builds them. Decisions:
  research.md R1 to R12. States and roll-up: data-model.md.
- **All new logic that knows `vo.spec` goes in `src/spec.c`**; other files gain calls into it.
  Prototypes in `src/vo.h`. Models to read first: `rec_parse`, `find_up`, `rec_entries`, `rec_via`,
  `rec_review` in `src/effects_record.c`; `check_annotations` in `src/check.c`; `q_specs` in
  `src/query.c`.
- **Own files only**: links in files of the standard library and of packages do not count; the test
  is the one `q_specs` uses (`fr->std || pkg_relpath(fr->path)`).
- **Golden cases**: a case that needs a `vo.spec` is a directory under `tests/cases/spec/` (model:
  `tests/cases/effects/no_record/`: sources, `main.cmd`, `main.code`, `main.out`). Accept with
  `--accept` and review the diff. Each case that prints diagnostics has a `--json` twin where a new
  field or code appears.
- **No existing golden case may change**, except: `tests/cases/spec/misplaced*` (E0117's message),
  the command listings (usage text, `tests/mcp.py`), and cases that print the reference or catalog.
- **Without `vo.spec` nothing changes**: T008 holds this; rerun it after every phase.
- **C rules**: zero warnings; every heap pointer held across an allocation is rooted; after each C
  task that touches run-time code (T020, T024) run `tests/run.sh --stress 1` on the cases it touches.
- **Shortcuts are marked** with a `ponytail:` comment naming ceiling and way up: the linear
  closest-ID scan (T011); the status table's linear test lookup (T025); impact not following a
  removed requirement (T036).
- `make quick AREA=spec` between edits; `make test` once, in T047; the gate is not run. Never two
  suites at once.

---

## Phase 1: Setup

- [X] T001 Create `src/spec.c` with its header comment (what it holds: the requirements file, the ID
  table, links, budgets, the status report) and add it to `Makefile` wherever `src/effects_record.c`
  is listed.
- [X] T002 [P] Add the area `spec` to `tools/quick.sh`: files `src/spec.c`, `src/check.c`,
  `src/query.c`, `src/testrun.c` map to the cases `tests/cases/spec`, `tests/cases/hole`,
  `tests/cases/query`, `tests/cases/annotations`.

---

## Phase 2: Foundational (the file is found and read)

- [X] T003 Golden cases in `tests/cases/spec/`, failing first: `known/` (a `vo.spec` with a comment,
  an empty line, `FR-001`, `FR-002`, `US1/AC1`; tests naming all three; `vo check` prints nothing,
  exit 0), `known_parent_dir/` (`vo.spec` one directory above the entry), `unnamed/` (a requirement
  nothing names: no diagnostic, story 1 scenario 6).
- [X] T004 In `src/spec.c`: `req_load(int entry)`: find the file with `find_up(entry, "/vo.spec",
  ...)`; read lines as `rec_parse` does; for now accept comment lines (`#` first), empty lines and
  entry lines `ID`, one space, sentence; build `Req {id, sentence, file, start, end, budget_start,
  budget_end, budget (EffSet *), has_budget}` in file order plus an index sorted by ID;
  `req_find(Str *id)` by binary search; `req_active()` is 1 when a `vo.spec` was found. Export
  `spec_id_ok` from `src/check.c` for the ID shape.
- [X] T005 Call `req_load` from `check_program` in `src/loader.c` before any file is checked (once
  per program; reset the table in `ck_init` or beside `fx_program_begin`). T003 passes.

**Checkpoint**: a program with a well-formed `vo.spec` checks as before.

---

## Phase 3: User Story 1 - Requirements have a checked home (P1) 🎯 MVP

**Goal**: every ID is known; typos and dangling references are check errors.

**Independent Test**: the cases of T006–T008: all known (clean), unknown ID with and without a fix,
each malformed line, and no `vo.spec` (identical to `build-base/vo`).

- [X] T006 [P] [US1] Golden cases for E0123 in `tests/cases/spec/bad_lines/` (text and `--json`
  twin), one line each, all reported in one run: an ID with no sentence; an ID of the wrong shape
  (`FR 1.`, `a//b`); `uses` and `pure` as an ID at column 1 with a sentence after; a budget line
  with no entry above it; a second budget line; a tab instead of four spaces; a budget with two
  spaces in front (fix: four); two spaces after the ID (fix: one); a trailing space (fix); a
  carriage return at the end (fix); a control character inside the sentence; a line of 1,025 bytes.
  A separate case `too_big/` generated by its `.cmd`: a file over 1 MiB gives one E0123 at 1:1.
- [X] T007 [P] [US1] Golden cases in `tests/cases/spec/`: `repeated/` (E0124 at the second `FR-001`,
  related note at the first); `unknown/` (`@spec("FR-020")` with FR-002 defined: E0125 at the ID
  with the fix `FR-002`; `@spec("FR-00")` with FR-001 and FR-002: no fix, message says to add the
  requirement to `vo.spec` or correct the ID; `@spec("ZZ-9")`: no fix), with a `--json` twin;
  `removed/` (two tests name an ID the file no longer defines: E0125 at each); `all_mistakes/`
  (E0123, E0124, E0125 and one ordinary type error in one run, SC-002); `in_package/` (a package
  whose test names an ID the program's `vo.spec` does not define: no diagnostic).
- [X] T008 [P] [US1] Identity check `tests/spec_identity.py` (in `make test`): for every directory in
  `tests/cases/spec/` that has a `vo.spec`, and for `tests/cases/annotations`, `tests/cases/hole`
  and `examples/`, run `check`, `test`, `query specs` (text and `--json`) with `vo.spec` hidden,
  using `bin/vo` and `build-base/vo`; the outputs and exit statuses must be equal, except for cases
  listed in the script as using what this spec newly accepts (`@spec` on `fn`, `todo(id, what)`).
- [X] T009 [US1] In `src/spec.c`: the full line rules of contracts/vo-spec.md, verbatim: "`ID`: parts
  of letters, digits, `-` and `_`, separated by `/` (spec 012). Not `uses`, not `pure`. Each ID
  once."; "`sentence`: to the end of the line; not empty; no control character; no space at either
  end."; "`budget`: only on the line right after an entry, at most one."; "A line is at most 1,024
  bytes; the file at most 1 MiB." (read the size with statx before the text; over the limit: E0123
  at offset 0 and nothing else is read). The kind of a line comes from its first token after any
  spaces: `#`, `uses`/`pure`, else an entry. Budget lines are only located here (their span stored);
  their text is read in T029. Each mistake has its own message under E0123.
- [X] T010 [US1] In `src/spec.c`: the spacing fix of R1: when a line fails only on spacing (it reads
  correctly after removing leading and trailing spaces, tabs and a final carriage return, collapsing
  the space after the ID to one, and prefixing a budget with four spaces), attach a fix replacing
  the whole line with that text. E0124 with `diag_add_related` at the first definition; the second
  definition is not added to the table.
- [X] T011 [US1] In `src/spec.c`: `req_check_id(Node *id)`: when `req_active()` and the file is the
  program's own and `req_find` misses, E0125 at the ID: "`vo.spec` defines no `$1`." plus, when no
  fix, " Add the requirement to vo.spec or correct the ID." The fix: `levenshtein` against every
  defined ID; when the smallest distance is at most 2 and exactly one ID has it, replace the ID's
  text (inside its quotes). Call it from `check_annotations` in `src/check.c` for each `@spec` ID
  that passed `spec_id_ok`. T006–T008 pass.
- [X] T012 [P] [US1] Catalog entries in `docs/errors.md` for E0123, E0124, E0125 (name, exit and
  trigger from contracts/codes.md; a broken and a fixed example each); `tests/catalog.py` passes.
- [X] T013 [US1] Add `vo.spec` to the fuzzer's inputs in `tests/fuzz.py` (a program with a `vo.spec`
  whose bytes are mutated: no crash, no hang, exit 0 or 65) and run it.

**Checkpoint**: US1 works alone: `make quick AREA=spec`.

---

## Phase 4: Links (`@spec` on functions, the link table, `vo query specs`)

- [X] T014 Golden cases, failing first: `tests/cases/spec/on_fn/` (`@spec("FR-001")` above a `fn`
  checks clean and the function runs unchanged; with no `vo.spec` too); update the expected message
  in `tests/cases/spec/misplaced*` and add `@spec` above a `record`, `variant`, `const` and `import`
  (E0117: "`@spec` goes on a `fn`, `test` or `prop`, on the line right above it."); a `vo fmt` case
  in `tests/cases/fmt/` with `@spec` above a `fn`; `tests/cases/query/specs_links/` (text and
  `--json`): the output of contracts/reports.md "vo query specs" for a program with a `vo.spec`, an
  annotated function, a test and an unnamed requirement, IDs in file order; `specs_links_nofile/`
  (annotated function, no `vo.spec`: IDs sorted, no `requirement` lines).
- [X] T015 In `src/check.c` `check_annotations`: accept `N_FN` as a target of `@spec`; new E0117
  message. In `docs/errors.md` update E0117's text.
- [X] T016 In `src/spec.c`: `spec_ids_above(Vec *items, long index)` (the `@spec` IDs of the
  annotations right above an item, each once) and `req_links(Vec *files)`: one pass over the items
  of the program's own files giving, per ID (defined ones in file order when `req_active()`, else
  those named, sorted by bytes): `fns`, `tests` (source order). Holes are added in T020.
- [X] T017 In `src/query.c`: rewrite `q_specs` on `req_links`: text lines `ID  LOC kind text` in the
  order requirement, functions, holes, tests, with kind `requirement` (the sentence as a string
  literal, at its line of `vo.spec`), `fn`, `hole`, `test`, `prop`; the JSON `spec` record keeps
  `id` and `tests` and gains `sentence`, `functions` (`name`, `file`, `start`), `holes` (`file`,
  `start`, `description`), each present when not empty. Existing `tests/cases/query` and
  `tests/cases/spec` outputs for programs without `vo.spec` must not change. T014 passes.

**Checkpoint**: `vo query specs` shows what was asked for and what names it.

---

## Phase 5: User Story 2 - The state of the work comes from the program (P1)

**Goal**: `vo spec status` gives each requirement one of open, failing, unproven, proven.

**Independent Test**: golden status outputs, text and JSON, with one requirement per state; then after
a hole is filled, a test added, a test fixed, each moving exactly one requirement.

- [X] T018 [P] [US2] Golden cases in `tests/cases/hole/`, failing first: `with_id` (check: W0601
  "Hole for `FR-001`: `"append the note"` needs a value of type `int`."), `with_id_json`
  (`"spec":"FR-001"` in the record), `with_id_run` (R0011 "Hole reached (FR-001): append the
  note.", text and JSON with `"spec"`), `id_bad` (first of two arguments not a literal, or
  `"FR 1"`: E0118; three arguments: the existing arity error); and in `tests/cases/spec/`:
  `hole_unknown/` (E0125 with the same fix as for `@spec`), `hole_other_fn/` (a hole naming a
  requirement its function is not annotated with: clean).
- [X] T019 [P] [US2] Golden cases in `tests/cases/spec/`, failing first, each text and `--json`:
  `status_four/` (FR-001 open with a hole, FR-002 proven, FR-003 unproven, FR-004 with one passing
  and one failing test: the exact text of contracts/reports.md, exit 1); `status_steps_a/`, `_b/`,
  `_c/` (the same program after the hole is filled: FR-001 unproven; after a test is added; after
  FR-004's test is fixed: all proven, exit 0); `status_rollup/` (US1 with US1/AC1 proven and US1/AC2
  open: US1 open; `vo spec status main.vo US1` shows only the three; US2 that nothing names
  directly with all children proven: proven; `US3/AC1` defined with no `US3`: listed alone);
  `status_open_wins/` (a hole and passing tests: open); `status_fn_only/` (named only by a
  function: unproven); `status_unnamed_hole/` (`todo("...")`: summary says `1 hole names no
  requirement`, no state changes); `status_error_timeout/` (a test that errors and one that times
  out with `--timeout 1`: failing, lines `ERROR` and `TIMEOUT`); `status_empty/` (comments only: the
  summary line, exit 0); `status_nofile/` (T0015, exit as a missing input file); `status_bad_id/`
  (`vo spec status main.vo FR-9`: T0011 with the closest IDs); `status_check_error/` (a type error:
  its diagnostic, exit 65, nothing runs); `status_ten/` (SC-001: ten requirements, 2 with a hole, 2
  with no test, 1 failing: exactly those five are not proven).
- [X] T020 [US2] Holes with IDs. `src/check_expr.c` `check_todo`: accept one or two arguments; with
  two, the first must be a string literal passing `spec_id_ok` (else E0118: "The first of two `todo`
  arguments is the requirement ID, a string literal such as \"FR-001\"."), then `req_check_id`; the
  description is the last argument; W0601's message and a new diagnostic field (model: `D_SCOPE` in
  `src/vo.h`, `diag_set_scope` and the record writer in `src/diag.c`) carry the ID; append `Hole
  {call, id or 0, description, expected type name, enclosing item}` to a program-wide list for own
  files. `src/rt_call.c` `BU_TODO` and the compile of the call: the description is the last
  argument, the message is "Hole reached (ID): desc." and the runtime error record gains
  `"spec"`. `req_links` adds `holes` per ID and the list of holes with no ID. T018 passes;
  `tests/run.sh --stress 1 tests/cases/hole`.
- [X] T021 [US2] `src/main.c`: the command `spec` (command table, usage texts, `cmd_name`), with the
  one form `vo spec status ENTRY [ID]`; any other first word is a usage error naming `status`. It
  accepts `--json` and the run options of `test` (`--timeout`, `--seed`, `--clock-ms`,
  `--max-memory`, `--ca-file`, `--record`, `--redact`, `--replay`) and refuses `--filter`, `--test`,
  `--spec`, `--diff`, `--list`, `--coverage`, `--mutate` through the existing `only_with` checks.
  After loading: no `vo.spec` is T0015 ("This program has no vo.spec: create `vo.spec` beside the
  entry file with one line per requirement, `ID sentence`."); an `ID` that is not defined is T0011
  with the closest IDs (model: `closest_note` in `src/testrun.c`).
- [X] T022 [US2] `src/main.c` and `src/testrun.c`: run status as `cmd_test` does for one entry
  (extract the shared body of `cmd_test` into a function rather than copying it): check in test
  mode; on errors `finish_check`; a new selection in `test_selected`: when status runs, a test is
  selected when one of its `@spec` IDs is a shown requirement (all defined IDs, or the given ID and
  its descendants); warnings are not printed before the run.
- [X] T023 [US2] `src/testrun.c` `report_test`: when status runs, hand `(test, status)` to
  `req_result` in `src/spec.c` and print nothing (captured output is dropped); `test_summary` is
  skipped.
- [X] T024 [US2] `src/spec.c`: states, from data-model.md verbatim: own state, first match: "open: a
  hole names it; failing: a test or property that names it did not pass (fail, error or timeout);
  unproven: no test or property names it; proven."; "A requirement that has children and that no
  hole, test or property names directly has no own state. Its state is the least advanced, in the
  order open, failing, unproven, proven, of its own state (when it has one) and its children's
  states."; parent: "the longest such ID; an undefined prefix is skipped".
- [X] T025 [US2] `src/spec.c`: the report of contracts/reports.md. Text: state padded to 8, ID,
  sentence; detail lines indented by 4: every hole of an open requirement (`hole LOC in FUNCTION:
  description (TYPE)`), every test that did not pass (`FAIL`/`ERROR`/`TIMEOUT` and its identifier);
  the summary line `N requirements: A open, B failing, C unproven, D proven; H holes name no
  requirement` (singular forms `1 requirement`, `1 hole names`). JSON: the `requirement` record
  with `id`, `sentence`, `state`, `file`, `start`, `parent` (when it has one), `holes`, `tests`,
  `functions` (always present), `budget` and `effects` (written in T031; absent until then), and the
  summary through `summary_emit` with `requirements`, `open`, `failing`, `unproven`, `proven`,
  `unnamed_holes`. Exit 0 when every shown requirement is proven, else `EXIT_FAIL`. T019 passes.
- [X] T026 [P] [US2] Catalog entry for T0015 and the changed texts of E0118, W0601, R0011, T0011 in
  `docs/errors.md`; a `spec` tool in `src/mcp.c` (`entry` required, `id` optional, the run options
  of the `test` tool) and its expectations in `tests/mcp.py`.

**Checkpoint**: quickstart sections 1 and 2.

---

## Phase 6: User Story 3 - A requirement can bound what its code may reach (P2)

**Goal**: a budget line holds every function annotated with its requirement.

**Independent Test**: golden cases: inside the budget (clean), an effect outside it, a wider scope, a
broken `pure`, two budgeted requirements on one function.

- [X] T027 [US3] First, settle R2: read `lex` in `src/lex.c` and decide whether it can lex a byte
  range of a registered file into a token array that `parse_uses` in `src/parse.c` can read with
  spans in that file. If it takes more than about 30 lines, use the fallback of R2 (`rec_parse_set`
  extended with the entry file's top-level `str` constants; every malformed budget is E0123). Write
  the outcome into research.md R2.
- [X] T028 [P] [US3] Golden cases in `tests/cases/spec/`, failing first (text; `--json` for the
  first breach): `budget_ok/` (FR-010 `uses net("api.stripe.com")`, `charge` declaring exactly
  that; a requirement with no budget whose function uses anything; a budget naming a `const` of the
  entry file); `budget_breach/` (`charge` gains `file.write("log/")` through a helper: E0514 at
  `charge` naming FR-010, the budget and `file.write("log/")`, with a related note at the call);
  `budget_scope/` (`net` with no scope, and `net("example.com")`: E0514 each); `budget_pure/`
  (`pure` broken by `console`); `budget_two/` (a function under two budgets breaking both: two
  E0514; breaking one: one); `budget_evar/` (`uses E, net("api.stripe.com")`: clean);
  `budget_test/` (a test under the requirement using `console`: clean); `budget_bad/` (an unknown
  effect, an invalid scope, an unknown constant, an effect parameter, text that does not parse: each
  an error at that line of `vo.spec`, in one run); `budget_in_status/` (`vo spec status` with a
  breach: E0514, exit 65, nothing runs; without one: `budget` and `effects` in the JSON record, and
  a budgeted requirement with no function has no `effects`).
- [X] T029 [US3] Build the budgets: in `src/loader.c`, at the end of checking the entry file while
  its top-level scope is current, call `req_budgets()` in `src/spec.c`: `pure` is the empty set;
  `uses ...` is read as T027 decided and built with `fx_build_set` (or the fallback); an effect
  parameter in the result is E0123 ("A budget cannot name an effect parameter.").
- [X] T030 [US3] `req_review(int entry, Vec *files)` in `src/spec.c`, called beside `rec_review` in
  `cmd_check` (`src/main.c`), in `src/build.c`, and in the status command before anything runs, only
  for a program that checked clean: for each entry of `rec_entries(files)` that is a function with
  `@spec` IDs whose requirement has a budget: `outside = es_missing(budget, set)` with the set's
  effect parameters removed first; when not empty, E0514 at the function's name: "`$1` is outside
  the budget of $2 (`$3`): it also uses $4." (`$3` from `rec_uses_text` without its leading space),
  then `rec_via(d, 0, entry, budget)`. Tests and properties are skipped.
- [X] T031 [US3] `src/spec.c`: `budget` (`pure` or `uses ...`) and `effects` (the union with
  `es_union` over the requirement's functions, same rendering; absent with no functions) in the
  status JSON record. Catalog entry for E0514 and the note that E0506 and E0509 may point into
  `vo.spec`, in `docs/errors.md`. T028 passes.

**Checkpoint**: quickstart section 4.

---

## Phase 7: User Story 4 - A change says which requirements it touches (P2)

**Goal**: `vo impact --diff` lists the requirements a diff touches.

**Independent Test**: golden impact outputs for diffs that change an annotated function, a function
it calls, an annotated test, and `vo.spec` itself.

- [X] T032 [P] [US4] Golden cases in `tests/cases/query/` (models: the existing `impact*` cases),
  failing first, text and `--json`: `impact_req_fn/` (the diff changes `save`: `requirement FR-001
  via save (vo.spec:1)` after the other lines; summary ends `, 1 requirement`);
  `impact_req_callee/` (changes a function `save` calls); `impact_req_test/` (changes an annotated
  test); `impact_req_none/` (only unannotated items: output equal to `build-base/vo`'s);
  `impact_req_specfile/` (the diff changes FR-002's sentence, and in a second run its budget line:
  `requirement FR-002 (vo.spec:3)`, then the function and the test naming it `via FR-002`;
  `vo.spec` is not listed as ignored); `impact_req_nofile/` (tests with `@spec`, no `vo.spec`:
  output equal to `build-base/vo`'s).
- [X] T033 [US4] `src/query.c`: when `req_active()`, `df_parse` keeps the added and removed lines of
  the program's `vo.spec` under its file id instead of pushing the path to `df_ignored`.
- [X] T034 [US4] `src/query.c`: after `im_callers` in `im_from_diff` (only when `req_active()`, and
  not for `impact_for_test`'s use by `vo test --diff`): for each requirement whose entry or budget
  line has added or removed lines (`df_count_in` as `im_items` uses it), `im_add(req, r_requirement,
  0)` and, for each function and test that names it and is not yet listed, `im_add(item, r_affected
  or r_test, req)`, then `im_callers` again for those; then for each listed item (not removed or
  ignored names) each defined ID above it not yet listed: `im_add(req, r_requirement, item)`.
- [X] T035 [US4] `src/query.c`: `im_name` and `im_print` for a requirement entry (name: the ID;
  file and position: its line in `vo.spec`; `via` an item's name or an ID); `cmd_impact` prints the
  role last; the text summary gains `, N requirement(s)` and the JSON summary `"requirements":N`
  only when N is not 0. T032 passes.
- [X] T036 [US4] Mark with a `ponytail:` comment in `src/query.c`: a requirement the diff removes
  from `vo.spec` is not listed (what still names it is E0125 in the check); list removed IDs if
  reviews need them.

**Checkpoint**: quickstart section 5.

---

## Phase 8: Polish & Cross-Cutting

- [X] T037 `docs/reference.md`: replace the `@spec` paragraph (near line 1093) with a "Requirements"
  section: `vo.spec` (entry and budget lines), `@spec` on `fn`/`test`/`prop`, `todo(id, what)`, `vo
  spec status` with a short executed example and its output, budgets and E0514; the `todo` row and
  the Holes section mention the ID; the command lists gain `vo spec status [--json] ENTRY [ID]` and
  `vo query specs`' new meaning; the JSON section names the `requirement` kind and the `requirement`
  role. At most 350 added tokens; cut as many elsewhere so that `tests/ref_examples.py` passes
  (words × 1.3 ≤ 15,000; 14,998 before this change). List the cuts in `CHANGELOG.md` and in
  results.md.
- [X] T038 [P] Correct every place in `docs/` and `site/docs/` that repeats spec 012's statement that
  the toolchain reads no requirement documents (`grep -rn -i "requirement" docs site/docs`).
- [X] T039 [P] `examples/notes-api/`: a `vo.spec` with its requirements, at least one with a budget;
  `@spec` on its functions and tests; `vo spec status` exits 0; `tests/build_examples.py` passes.
  Golden case `tests/cases/spec/example_breach/`: a copy reduced to the budgeted function, changed
  to reach outside its budget: E0514 naming the requirement (SC-005).
- [X] T040 [P] One guide page `site/docs/guide/requirements.md` (the file, links, status, budgets,
  impact; no spec numbers, no roadmap); add it to the guide's index as the other pages are; `make
  site-check`.
- [X] T041 [P] `CHANGELOG.md`: the feature, the five codes, the new command, the reference's size
  before and after.
- [X] T042 [P] `tests/spec_speed.py` (model and limit: `tests/structure_speed.py`): a generated
  program with 1,000 requirements, 1,000 annotated functions (100 with budgets) and 1,000 annotated
  tests; `vo check` with `vo.spec` at most 10% slower than with it moved away, median of 31 pairs.
  Add it to the gate in `Makefile` beside `structure_speed`.
- [X] T043 [P] LSP: a case in `tests/lsp.py` that a program with a malformed `vo.spec` and an unknown
  ID publishes E0123 for `vo.spec` and E0125 for the source file; fix `src/lsp.c` only if it drops
  diagnostics for files that are not open.
- [X] T044 `tests/catalog.py`: every new code has a golden case (E0123, E0124, E0125, E0514, T0015);
  `tests/message_style.py` passes on the new messages.
- [X] T045 Build and run `make quick AREA=spec` on ARM64 and RISC-V (`build-aarch64`,
  `build-riscv64`): outputs byte-identical to x86-64 (FR-015). Run the instrumented build on the
  same cases.
- [X] T046 Walk through quickstart.md sections 1 to 6 by hand with `bin/vo`; fix any difference in
  the document or the code.
- [X] T047 `make test` once; then write `specs/064-checked-requirements/results.md`: each SC with its
  evidence, the reference's size, the cuts, R2's outcome, anything left open.
- [ ] T048 Ask the user before running, then record in results.md: SC-003 (three isolated agent runs:
  no tools, empty directory, no user settings; the reference and ten requirements in prose; each
  must reach "all proven") and SC-004 (one voledger feature built with `vo.spec` and `vo spec
  status` in place of a tasks file; the agent's problem report).

---

## Dependencies

```text
Setup (T001–T002) → Foundational (T003–T005) → US1 (T006–T013) → Links (T014–T017)
Links → US2 (T018–T026)
Links → US3 (T027–T031)      US3's T031 writes two fields into US2's JSON record (T025)
Links → US4 (T032–T036)
US2, US3, US4 → Polish (T037–T048)
```

- US3 and US4 do not need US2 except `budget_in_status/` (T028) and T031's JSON fields; without US2
  those two are left for when US2 lands.
- Within a phase the golden-case tasks come first and must fail.

## Parallel opportunities

- T001 and T002.
- US1: T006, T007, T008 (cases, different directories); T012 beside T009–T011.
- US2: T018 and T019; T026 beside T021–T025.
- After Links: US2, US3 and US4 by different people (they meet in `src/spec.c`: US2 the report, US3
  `req_budgets`/`req_review`, US4 nothing; and in `src/query.c` only US4).
- Polish: T038–T043.

## Implementation strategy

1. **MVP**: Setup, Foundational, US1. Silent typos and dangling IDs end; nothing else changes.
2. Links, then US2: the status command, the reason for the feature. Stop and try it on a real
   program (quickstart 1 and 2).
3. US3 and US4 in either order.
4. Polish; the reference cuts (T037) are the task most likely to need a decision from the user.
