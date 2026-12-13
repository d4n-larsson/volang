---

description: "Task list for vo-lang spec 114: First batch of shared std functions"
---

# Tasks: First batch of shared std functions from the apps sweep

**Input**: design documents in `specs/114-std-first-batch/`

**Prerequisites**:
- plan.md, spec.md;
- research.md (R1–R16);
- data-model.md, contracts/functions.md, quickstart.md.

**Tests**: required (constitution IV). Each story's golden cases and script group land first and
fail.

**Organization**:
- Phase 1 sets up the shared test script and the quick areas.
- There is no foundational phase: the stories share no code.
- One phase per story, in priority order: US1 html, US2 text, US3 http (all P1); US4 path, US5 fs,
  US6 retry (P2); US7 intervals, lists and time (P3).
- Each story is one change (R1): tests, code, docs, then `make test` once.

## Conventions

- **Surface:** exactly `contracts/functions.md`, with behaviour as in spec.md and decisions as in
  research.md.
- **Where new items go:** new exported items go at the end of each std file, so existing trace line
  numbers do not move (std line numbers appear in golden traces). Where an existing item must change
  in place (`align_*`, `Url`, `parse_url`, `set_mode`), run the affected areas and accept only
  diffs that are line numbers alone, reading each one.
- **Doc comments:** every new item gets one, in the house style: the first line says what it is, and
  `#     EXPR is VALUE` examples follow, which `vo test` runs.
- **Golden cases:**
  - one per story, `tests/cases/library/<name>.{vo,cmd,out,code}`, with `run {}` or `test {}` in
    `.cmd`;
  - one `print` per contract row, grouped by a comment line;
  - each R0012 path is its own small case (`<name>_<what>.*`, exit code as R0012 gives), because a
    runtime error ends the program.
- **SC-001 rows:** each story's golden case also reproduces the examples of the program functions
  SC-001 names for that story, as rows commented with `# kvitter: escaped` and so on.
- **Testing:** `make quick AREA=...` between edits. `make test` once at the end of each story, never
  two suites at once.
- **Reference:** `python3 tests/ref_examples.py` must stay at 15,200 tokens or below after every
  reference edit.
- **Commits:** one per story, only when the user asks.

---

## Phase 1: Setup

- [X] T001 Create `tests/std_batch.py`, the cross-check script for spec 114.
  - Docstring: spec 114, with groups `html`, `text`, `http`, `paths` and `dates`.
  - Options: `--group G`; `--quick` uses 1,000 items instead of 10,000; `VO_BIN` is honoured as in
    `tests/std_gaps.py`.
  - Use a seeded `random.Random(114)` and the same pattern as `tests/std_gaps.py`: one vo program per
    group reads its inputs as JSON strings, one per line, and prints results that the script
    compares.
  - Leave each group's body `raise NotImplementedError` until its story fills it in.
- [X] T002 Add quick areas in `tools/quick.sh`.
  - Areas `html` and `path`: run, check and doc steps, the cases `library/html_text` and
    `library/paths`, and the scripts `ref_examples.py`, `doc_conformance.py` and `std_batch.py
    --group html|paths --quick`.
  - File mappings: `std/path.vo` → path (the html area was folded into `text` with US1's move).
  - Add `path` and `html` to the "known" list.
  - Leave the existing areas alone until each story adds its case names.

---

## Phase 2: User Story 1 - Escaping and reading HTML text (Priority: P1) 🎯 MVP

**Goal**: `text.html_escape` and `text.html_unescape`. It also includes the reference cuts that pay
for every row in the batch (R2).

**Changed during implementation (2026-12-13):** the functions are in std.text, not a new `std.html`.
Spec 053 removed a `std.html`, and `tests/cases/check/std_html_gone` asserts the module does not
exist; the user chose std.text (research R3). `&lang;` and `&rang;` use HTML 5's code points
(research R4).

**Independent Test**: `tests/cases/library/html_text` and `python3 tests/std_batch.py --group html`.

- [X] T003 [P] [US1] Create `tests/cases/library/html_text.{vo,cmd,out,code}` (`run {}`, exit 0): the
  rows for escaping, named, numeric and bad references, decoding once, round trips, and the SC-001
  rows of kvitter (`escaped`, `clean`, `unescaped`), veamo (`from_text`, `decode`) and vositegen
  (`escape`).
- [X] T004 [P] [US1] Fill group `html` in `tests/std_batch.py`: 10,000 random round trips, plus all
  253 names against Python's `html.unescape`. The lines are exchanged as JSON, because escaped text
  may contain newlines.
- [X] T005 [US1] Run T003 and T004 and confirm they fail (E0205 at first; E0201 after the move).
- [X] T006 [US1] Create `tools/html_entities.py`: it fetches the three HTML 4.01 entity sets, pinned
  by SHA-256, and writes `html_entity_code` (one `match`, `else` → -1) between markers at the end of
  `std/text.vo`, plus `apos` and HTML 5's `lang`/`rang`. `--check` compares with the committed
  block.
- [X] T007 [US1] Append to `std/text.vo`: `html_escape`, `html_unescape` (a single scan with
  `find_from`) and the private `html_reference`, which computes numbers itself so that std.text keeps
  no imports. Private helpers carry their comment inside the body (doc_conformance).
- [X] T008 [US1] There is no module to wire in. `tools/quick.sh`: the `text` area runs `library`,
  `html_entities.py --check` and `std_batch.py --group html`, and `tools/html_entities.py` maps to
  `text`.
- [X] T009 [US1] Edit `docs/reference.md`: cut 27 words of argument lists and item names from the
  std.websocket, std.sse, std.workers, std.security and std.log rows. That took it from 11,693 to
  11,666 words (~15,167 tokens). No new row is needed.
- [X] T010 [US1] Run `make quick` and `make test`.
  - Accepted `doc/module_text*` (the listing of std.text grows).
  - Regenerated the `vo doc std.text` block of `site/docs/tools/doc.md`, which shows the whole
    module, and must be regenerated whenever std.text grows: again after US2.
  - Then everything passes.

**Checkpoint**: a service can escape and decode HTML text with std.

---

## Phase 3: User Story 2 - Text by columns, character classes and control characters (Priority: P1)

**Goal**: the std.text items of the contract, and `align_*` by columns.

**Changed during implementation (2026-12-13):**
- `text.fit` is `fit_columns`, because std.image exports `fit` (research R18).
- Misuse is R0012, from `requires`, not R0007 (research R17).
- `truncate` drops trailing white space before the ellipsis, as kvitter's `summary` did (spec story 2).

**Independent Test**: `tests/cases/library/text_columns` and its two error cases, and
`tests/std_batch.py --group text`.

- [X] T011 [P] [US2] Create `tests/cases/library/text_columns.{vo,cmd,out,code}`: every contract row,
  plus the SC-001 rows of kvitter (`summary`, `shortened`, `controls`), veamo (`clip`, `theme.fit`,
  `html.safe`), voke (`cut`, `nearest`) and vositegen (`heading_id`). The expected output was written
  by hand and matched on the first run.
- [X] T012 [P] [US2] Create `text_columns_class.*` (`is_letter("ab")`) and `text_columns_wrap.*`
  (`wrap("x", 0)`), each R0012, exit 70.
- [X] T013 [P] [US2] Fill group `text` in `tests/std_batch.py`.
  - `is_letter` is compared against `unicodedata` on 286,718 code points whose category is the same
    in Python's Unicode 15 and in 16.
  - 10,000 random texts check that `truncate` and `wrap` stay within their width, and that the
    joined `wrap` lines equal the text.
- [X] T014 [US2] Confirm failure (12 × E0201).
- [X] T015 [US2] Extend `tools/unicode_width.py` with `tw_letter` (677 ranges). The existing tables are
  unchanged; only the header line is new.
- [X] T016 [US2] Refactor `src/text_width.c` into one walk that gives the width, and the cells through
  a callback.
  - `rt_text_cells` and `rt_text_letter` are added.
  - A control character is a cell of its own.
  - A flag's two regional indicators are one cell.
- [X] T017 [US2] Wire in the builtins: 143 `__text_cells` (`s>S`) and 144 `__text_letter` (`i>b`) in
  `src/vo.h`, `src/check_expr.c` (`B_COUNT 144`) and `src/rt_call.c`.
- [X] T018 [US2] Add the functions to `std/text.vo`.
  - It gains `import std.option;` for `closest`. That shifts std.text's trace lines by 1, so
    `text/pad_bad_fill` and `text/replace_empty` were re-accepted: line numbers only.
  - The 10,000-item group found that `wrap` dropped a zero-width first word. Fixed by testing
    whether the line text is empty, not its width.
- [X] T019 [US2] Change `align_left` and `align_right` to pad by columns. `text/align` was re-accepted,
  since `align_left("日本", 4)` no longer pads, and its comment now says so.
- [X] T020 [US2] Run quick and test.
  - `text` area: `library`, plus `std_batch.py --group html,text`.
  - `make quick AREA=text,docs` passes.
  - `make test` passed apart from `std_names.py` (the `fit` clash), which passes after the rename.
  - `site/docs/tools/doc.md`'s `vo doc std.text` block was regenerated again.

**Checkpoint**: column-correct text helpers.

---

## Phase 4: User Story 3 - Building requests and reading headers and URLs (Priority: P1)

**Goal**: the std.http and std.web items of the contract, the `Url.user` field, and clients that
refuse credentials.

**Changed during implementation (2026-12-13):** FR-008 is only partly done. These private code paths
stay as they are, and `header_in` and `bearer_token` sit beside them:
- the bodies of `response_header` and `request_header`;
- std.web's private header lookups;
- `auth_step`'s scheme parser, which `api_key_auth` shares.

Rewriting them would move every std.http and std.web trace line in about 30 golden cases for no
change in behaviour.

**Independent Test**: `tests/cases/library/http_helpers` and `tests/std_batch.py --group http`.

- [X] T021 [P] [US3] Create `tests/cases/library/http_helpers.{vo,cmd,out,code}`: every contract
  row, plus the SC-001 rows of kvitter (header lookups, `redirect_target`), veamo (`form_body`) and
  vorelay (`header`). vositegen's `resolve` is a path operation, so it moved to US4. The expected
  output matched on the first run.
- [X] T022 [P] [US3] Fill group `http` in `tests/std_batch.py`.
  - 10,000 pair lists are checked against `urlencode(quote_via=quote)`, and must parse back with
    `parse_qsl`.
  - `resolve_url` is checked against `urljoin`, without network-path references that carry dot
    segments: there urljoin keeps the dots and RFC 3986 removes them.
- [X] T023 [US3] Confirm failure (10 × E0201, and E0304 for `Url.user`).
- [X] T024 [US3] `std/http.vo`, in place.
  - `Url` gains `user` after `tls`.
  - `parse_url` splits the user part at the last `@`, and reads `[IPv6]` hosts, with an optional
    port, without brackets.
- [X] T025 [US3] Add a private `client_url`, which refuses a user part ("credentials in a URL are not
  sent: URL") and an IPv6 host. It replaces `parse_url` in `exchange_raw` and the streaming client.
- [X] T026 [US3] Append `Pair`, `form_encode`, `with_query`, `header_in` and `resolve_url` to
  std.http, with the private `url_parts` and `without_dots` (RFC 3986 appendix B and §5.2.4).
- [X] T027 [US3] Update the `new Url` literals. Only std.http's own doc examples construct one; the
  other occurrences were traces in expected outputs.
- [X] T028 [US3] Append `bearer_token`, `text_reply` and `with_response_header` to `std/web.vo`.
- [X] T029 [US3] Run quick.
  - `http` area: `library`, plus `std_batch.py --group http`.
  - Re-accepted, each checked by a normalizer to differ only in std line numbers and the new
    `user` field: `http/tls_grant`, `https/outside_runtime`, `serve/scope_denied`, `slow`,
    `replay_other_*`, `scope_denied`, `https_steps/*`, `serve/handler_*`,
    `serve_concurrent/generic_own_scope` and `in_handler`.
  - Changed in behaviour, as intended:
    - `https/url_forms` and `http/https_refused`: a user part now gives the credentials error;
    - `library/std_gaps`: `[::1]` now parses, so a comment was added;
    - two recordings, whose fingerprints hash the std sources.
  - `make quick AREA=http,web,web_security` passes.

**Checkpoint**: requests are built and URLs read without concatenation.

---

## Phase 5: User Story 4 - Paths (Priority: P2)

**Goal**: a new `std.path`.

**Changed during implementation (2026-12-13):** `normalize` is `clean`, because std.decimal exports
`normalize`. `join` is `join_path`, because `join` is a builtin (E0202) (research R18).

**Independent Test**: `tests/cases/library/paths` and `tests/std_batch.py --group paths`.

- [X] T030 [P] [US4] Create `tests/cases/library/paths.{vo,cmd,out,code}`: every acceptance and edge
  row, plus the SC-001 rows of voke (`base`, `dir`, `stem`, `valid`, `project_path`, `glob_match`)
  and vositegen (`parent`, `resolve`). The expected output matched on the first run.
- [X] T031 [P] [US4] Fill group `paths` in `tests/std_batch.py`: `relative(r, join_path(r, q))`,
  `clean`, `base` and `dir` against `posixpath`, and `glob_match` against a Python matcher of R10's
  rules, over 10,000 generated paths. The documented differences are leading `//` and `..` above
  the root.
- [X] T032 [US4] Confirm failure (E0205).
- [X] T033 [US4] Create `std/path.vo`.
- [X] T034 [US4] Wire it in: `STD_FILES`, `doc_modules`, and the row in `docs/reference.md` (~15,184
  tokens). `doc/all*` re-accepted (the module list).
- [X] T035 [US4] `make quick AREA=path,docs` passes; then the full `make test`.

**Checkpoint**: path handling without hand-written helpers.

---

## Phase 6: User Story 5 - File operations that do not need a shell (Priority: P2)

**Goal**: the std.fs items of the contract, two native operations, and `set_mode` on directories.

**Changed during implementation (2026-12-13):** there is no new builtin (research R19).
- `__fsb` gains op 4 (atomic) and op 5 (atomic and private, for `copy`).
- `__fs` gains op 9 (`real_path`).
- `delete_tree` of a scope directory stops with R0010, as `delete` does.
- `copy_tree`'s self-check uses paths as written.

**Independent Test**: the step case `tests/cases/fs_steps/operations`, which runs, replays and
checks the scope directory, and `tests/cases/fs/operations_scope`.

- [X] T036 [P] [US5] Create `tests/cases/fs_steps/operations/`.
  - `main.vo` covers every row: `write_atomic` keeping 600, a new file at 644, a missing directory
    with no temporary file left; `delete_tree` through a link out of the scope, missing, and a lone
    file; `copy` keeping 600; `copy_tree` merging, refusing a link and refusing a copy into itself;
    `walk_relative` with a skip; `set_mode` 700 on a directory; and `real_path` through a link inside
    the scope and one out of it.
  - `scope.vo` is `delete_tree("work")`, which gives R0010 with nothing deleted.
  - The kept files are compared.
- [X] T037 [P] [US5] Folded into T036. The same steps run `--record` and `vo replay`, and the 25
  output lines are identical.
- [X] T038 [P] [US5] Create `tests/cases/fs/operations_scope`: 8 × E0503, one per path argument. That
  includes `delete_tree`'s file.read, a row the contract table lacked.
- [X] T039 [US5] Confirm failure (E0201).
- [X] T040 [US5] Add `EVK_WRITE_ATOMIC (52)` and `EVK_REAL_PATH (53)` to `src/replay.c`: their names,
  description words, the `path` field, the `rp_denied` bits, and a value required for `real_path`'s
  ok.
- [X] T041 [US5] Add `fs_atomic` and `io_fs_atomic` to `src/fs.c`, as `__fsb` ops 4 and 5 (research
  R19).
- [X] T042 [US5] Add `fs_real_path`, `__fs` op 9, to `src/fs.c`, with `fs_op_effects` 9 = file.read.
- [X] T043 [US5] Give `fs_chmod` a `dirs` flag, which `set_mode` sets and `set_executable` does not.
- [X] T044 [US5] Add 9 `std_targets` rows to `src/check_effects.c`.
- [X] T045 [US5] Append `write_atomic`, `delete_tree`, `copy`, `copy_tree`, `walk_relative` and
  `real_path` to `std/fs.vo`, plus a private `cleaned`, and update `set_mode`'s doc.
- [X] T046 [US5] Document them in `site/docs/guide/files-and-processes.md`: the table, `write_atomic`
  against `write_file`, `delete_tree` and scopes, and making a private directory. `docs/security.md`
  lists neither operations nor event kinds, so it is unchanged.
- [X] T047 [US5] Run quick, stress and test.
  - `make quick AREA=fs,recorded,docs` passes.
  - Re-accepted, all checked: `fs_steps/mode` (`set_mode` on a directory now works, intended, with
    a comment added), and `record_replay`, `replay_denied` and `replay_link_denied` (line shifts).
  - `make STRESS=1`, then interval 1, is clean on the new cases and the step case.
  - Then the full `make test`.

**Checkpoint**: file operations without shell-outs.

---

## Phase 7: User Story 6 - Retrying with backoff (Priority: P2)

**Goal**: `RetryOptions`, `backoff_ms`, `retry` and `supervise` in std.workers.

**Changed during implementation (2026-12-13):**
- Jitter is always on, and the time limit is `within_ms` (spec story 6, research R12).
- Waits use the `__sleep` builtin directly, as std.time does, so std.workers gains no import and its
  trace lines do not move.

**Independent Test**: `tests/cases/library/retry` (`test {}`) and `retry_options`.

- [X] T048 [P] [US6] Create `tests/cases/library/retry.{vo,cmd}` (`test {}`), with 8 tests:
  - backoff doubling, capping and saturating at `9223372036854775807`;
  - `retry` stopping at ok, at a refused error, at `attempts` and at the budget, with the first attempt
    always running;
  - typed errors by case;
  - `supervise`'s waits of 100, 200 and 400, back to 100 after a long run;
  - the SC-001 rows (veamo `next_wait`, vorelay `after_attempt`).
- [X] T049 [P] [US6] Create `tests/cases/library/retry_options.*` (`attempts: 0`), which gives R0012.
- [X] T050 [US6] Confirm failure (9 × E0201).
- [X] T051 [US6] Append to `std/workers.vo`; `retry_options_valid` is a `requires`.
- [X] T052 [US6] Add `retry` to the std.workers row in the reference (~15,185 tokens), and `library` to
  the `workers` area. `supervise`'s doc example was simplified, because doc_conformance splits
  statements at the last `"; "`. `make quick AREA=workers,docs` passes; then the full `make test`.

**Checkpoint**: one correct retry loop in std.

---

## Phase 8: User Story 7 - Intervals, list helpers, durations, period bounds and business days (Priority: P3)

**Goal**: the std.collections, std.lists and std.time items of the contract.

**Changed during implementation (2026-12-13):** `contains` is `in_interval`, because std.text has
`contains` (research R18).

**Independent Test**: `tests/cases/library/intervals_lists_durations` (`test {}` with `prop`) and
`tests/std_batch.py --group dates`.

- [X] T053 [P] [US7] Create `tests/cases/library/intervals_lists_durations.{vo,cmd}`: 9 tests, three
  of them `prop`.
  - The interval rules, against a point check over -51..51.
  - The list helpers.
  - Durations, with bad inputs.
  - `start_of` and `end_of` in Europe/Stockholm across the 29 March 2026 DST change (a 23-hour day).
  - Business days.
- [X] T054 [P] [US7] Create `lists_chunks`, `duration_negative` and `business_day_time`, each R0012.
- [X] T055 [P] [US7] Fill group `dates` in `tests/std_batch.py`.
  - `start_of` and `end_of` match `zoneinfo` for 1,500 instants in three zones, gaps included.
  - `business_days_between` matches a brute force over 500 ranges.
- [X] T056 [US7] Confirm failure (30 × E0201).
- [X] T057 [P] [US7] Append to `std/collections.vo`: `Interval`, `interval`, `overlaps`,
  `in_interval`, `merge_intervals` and `subtract_intervals`.
- [X] T058 [P] [US7] Append to `std/lists.vo`: `Partition`, `top_k_by`, `unique_by`, `partition` and
  `chunks`.
- [X] T059 [P] [US7] Append to `std/time.vo`: `Period`, `parse_duration`, `duration_text`,
  `start_of`, `end_of`, `add_business_days` and `business_days_between`. None of the three modules
  gained an import.
- [X] T060 [US7] Add `intervals` to the reference (~15,186 tokens), and `library` and `--group dates`
  to the quick areas. `make quick AREA=collections,time,docs` passes.

**Checkpoint**: the pure functions of finding 18 are in std.

---

## Phase 9: Polish & Cross-Cutting Concerns

- [X] T061 [P] Add a `CHANGELOG.md` `## Unreleased` entry: the changed behaviour first (`align_*`,
  `Url.user` and the clients, `set_mode`), then a line per area.
- [X] T062 [P] Update `site/docs/guide/standard-library.md`: std.text's new functions, a std.path
  section, and paragraphs for std.fs, workers, lists, collections and time. "No file permissions,
  links or modification times" was out of date and now says "no way to make a link". The per-module
  pages are generated (`tools/site.py`).
- [X] T063 Add `"std_batch.py --quick"` to `Makefile`'s script list.
- [X] T064 Run the checks: `ref_examples.py` at ~15,186 tokens; `std_batch.py` with 5 groups, 20
  cases and 0 failures.
- [X] T065 Write `results.md`; spec.md is Implemented.
- [X] T066 Mark rows 1–5, 7 and 18 (pure functions) done in the feedback doc.

---

## Dependencies & Execution Order

- **Setup:** T001–T002 come first, and every story uses them.
- **Stories:**
  - The stories are independent. Do them in the order US1 → US7, because US1's reference cuts
    (T009) make room for the rows of US4, US6 and US7.
  - US2, US3 and US7 can run in parallel with each other after US1.
  - US4 must come before US5: `copy_tree` uses `path.relative`.
- **Builtin numbering:** US2 takes builtins 143 and 144, and US5 takes 145. When stories are done in
  another order, take the next free number and keep `B_LAST` and the `_Static_assert` in step.
- **Within a story:** tests first (they must fail), then generators and C, then std vo, then wiring
  and docs, then `make quick` and `make test`.
- **Shared files:**
  - `tools/quick.sh`, `docs/reference.md` and `tests/std_batch.py` are edited by several stories,
    one story at a time;
  - `src/vo.h`, `src/check_expr.c` and `src/rt_call.c` are shared by US2 and US5.
- **Polish:** after the stories. T061 and T062 can run in parallel; then T063 → T064 → T065 → T066.

## Parallel Examples

```text
US1: T003 + T004 together (case and script group); T006 while they are reviewed
US2: T011 + T012 + T013 together; T015 (generator) alongside T016 (walker refactor)
US3: T021 + T022 together
US5: T036 + T037 + T038 together
US7: T053 + T054 + T055 together; T057 + T058 + T059 together (three different files)
Polish: T061 + T062 together
```

## Implementation Strategy

- **MVP:** US1. It is the smallest story with security weight, and it pays the reference cost for the
  whole batch.
- **Then the other P1 stories,** US2 and US3, which cover the most rewritten code across the
  programs.
- **Then P2:** US4, then US5 (which depends on US4), and US6.
- **US7 last.** It has no current user, and it can be dropped or deferred without touching anything
  else.
- **Stopping:** after any story, the batch can stop with the work done so far shipped. results.md
  records what was left.
