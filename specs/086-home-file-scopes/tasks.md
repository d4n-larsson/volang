---

description: "Task list for vo-lang spec 086: File scopes in the user's home and configuration directories"
---

# Tasks: File scopes in the user's home and configuration directories

**Input**: Design documents from `specs/086-home-file-scopes/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R7), data-model.md,
contracts/anchored-scopes.md, quickstart.md

**Tests**: REQUIRED (constitution IV). Golden cases and `tests/anchored_scopes.py` land first and fail.

**Organization**:
- Foundational: anchored scopes in the effect sets (parse, normalize, cover, render) and the anchors'
  bases (found once, recorded, replayed). Every story needs them.
- US1 (P1) configuration anchor end to end; US3 (P1) tests and recordings; US2 (P2) home anchor (most
  of it falls out of US1; its own rule is FR-009).
- Polish: docs, reference with cuts, `make test` (deferred with the other long tests at the user's
  request: run after the feedback batch).

## Conventions

- **Surface**: exactly contracts/anchored-scopes.md: scopes `"config:DIR/"`, `"config:"`,
  `"home:DIR/"`; `fs.home_path(p)`, `fs.config_path(p)` (`-> result[str]`, no effect); E0506 messages
  verbatim from its table; recording event `anchor`. Decisions: research.md R1–R7.
- **Never touch the real home.** Every test and script sets `HOME` (and unsets `XDG_CONFIG_HOME`
  unless the case is about it) to a scratch directory; `vo test` cases rely on the test home (R4).
- Anchors apply to file bits only (`file.read`, `file.write`, `file.delete`).
- Between edits: `make quick AREA=effects` (and `AREA=fs` when std.fs changes). Long runs (`make test`,
  instrumented, stress) at the end of the feedback batch, not per task.
- **No existing golden case may change** except the E0506 generic message's five cases (T005), each
  diff read line by line.

---

## Phase 1: Foundational (blocking)

- [X] T001 [P] Write `tests/cases/effects/anchored_bad.vo`, `.cmd` (`check {}`), `.out`, `.code`
  (65): functions declaring `file.write("home:")`, `file.read("home:./")`, `file.read("~/notes/")`,
  `file.read("/home/u/x/")`, `file.read("config:../x/")`, `file.read("config:/x/")`, and one that checks
  clean with `file.read("config:"), file.write("config:veamo/"), file.read("home:notes/")` plus
  `net("config:x")` (a host). Messages from the contract's E0506 table; the `~/` line has `fix: replace
  with `home:``.
- [X] T002 [P] Write `tests/cases/effects/anchored_cover.vo`, `.cmd` (`check {}`), `.out`, `.code`:
  a callee `uses file.write("config:veamo/x/")` called from a caller with `file.write("config:veamo/")`
  (clean); one from a caller with `file.write("./")` (E0503); one with `file.write("home:.config/")`
  (E0503); one with `file.write("config:veamo2/")` (E0503).
- [X] T003 Run both; confirm failures (E0506 for every anchored scope today).
- [X] T004 In `src/effects.c` `es_add_scope`, for file bits: if the text starts with `home:` or
  `config:` (helper `int scope_anchor(Str *s)` returning 0, 1 home, 2 config, and the prefix length),
  normalize only the rest as today (refuse a rest starting with `/`, any `..`); result `PREFIX` + normalized
  rest (`"config:"` + `""` allowed; `"home:"` + `""` refused → 0). Declare `scope_anchor` in
  `src/vo.h`.
- [X] T005 In `src/check_effects.c` the E0506 branch for file bits: `"home:"`-with-empty-rest message
  "\"home:\" grants the whole home directory: name a directory under it, such as \"home:notes/\"."; text
  starting `~/`: the generic message plus `diag_add_fix` replacing the two bytes `~/` with `home:`
  (the literal's span + 1 for the quote); the generic message becomes the contract's ("...without `..`,
  a directory under the home or configuration directory (\"home:notes/\", \"config:app/\"), or a
  non-empty name."). Update the five golden `.out` files that quote the old message
  (`grep -rl "is not a valid scope: write a relative directory" tests/cases`) and `docs/errors.md` E0506.
- [X] T006 In `src/effects.c` `es_pair_covered` (prefix branch): skip a covering scope whose
  `scope_anchor` is 0 when `str`'s is not 0 (and the reverse cannot match by text). In
  `src/check_effects.c` `fx_report_literals`: an anchored scope's `dir` is 0 (do not call `rt_resolve`
  on it).
- [X] T007 `make`; `tests/run.sh tests/cases/effects/anchored_bad tests/cases/effects/anchored_cover`
  pass after reading each line; `make quick AREA=effects` passes.
- [X] T008 Anchor bases in `src/rt_effects.c`: `Variant *anchor_base(int kind)` (1 home, 2 config):
  cached per process (and per test, T016); outside tests read `HOME` from `envp` directly (not
  `rt_env`: no grant needed), require it absolute (else err "unavailable: HOME is not set" / "unavailable:
  HOME is not an absolute path"); config: `XDG_CONFIG_HOME` if absolute else `HOME` + `/.config`.
  Recording: new `EVK_ANCHOR (48)` in `src/vo.h` (`EVK_LAST` 48), `"anchor"` in `ev_names` of
  `src/replay.c`, added to the kinds at `replay.c:1365` that carry a name and a value; record
  `rcd_event(EVK_ANCHOR, name "home"/"config", -1, value "ok PATH" or "err TEXT", 0)` on the first
  resolution of a kind in a run; in replay (`rcd_mode == 2`) take it with `rp_take` and parse the value
  (as `src/tls_front.c:141` does). Document the event in the recording-format contract that lists the
  others (find it: `grep -rl '"tls"' specs/*/contracts`).
- [X] T009 `Str *scope_dir(Str *scope)` in `src/rt_effects.c`: unanchored → `rt_resolve(scope)`;
  anchored → `anchor_base` ok → `rt_resolve(base + "/" + rest)`, err → 0. Replace `rt_resolve(sc->str)` at
  `grant_has_path` and in `open_parent`'s loop. In `open_parent`, when the chosen outermost `scope` is
  anchored, open its directory by the resolved absolute `dir` (`""` → `"/"`) with `AT_FDCWD` instead of
  `scope->data` relative to `base`. Comment both with "spec 086".
- [X] T010 Builtin `__anchor(kind: int, p: str) -> result[str]`: `B_ANCHOR (134)`, `B_LAST`/`B_COUNT`
  134, name and signature `"is>r"` in `src/check_expr.c`, `BU_ANCHOR` in `src/rt_call.c` (static assert
  term), no effect bit. Runtime `rt_anchor_path(kind, p)`: `p` empty, starting `/`, or with a `..`
  component → err "invalid path: P"; else `anchor_base` and join with one `/`.
- [X] T011 `make` (zero warnings); `make quick AREA=effects`.

**Checkpoint**: anchored scopes check, cover, render, and resolve at run time; no std surface yet.

---

## Phase 2: User Story 1 - The configuration directory (Priority: P1) 🎯 MVP

**Goal**: declare `"config:veamo/"`, build paths with `fs.config_path`, read and write there from any
start directory; everything else refused.

**Independent Test**: `tests/anchored_scopes.py --group use,escape,unset` and
`tests/cases/effects/anchored_record` pass.

### Tests for User Story 1

- [X] T012 [P] [US1] Create `tests/anchored_scopes.py` (docstring: spec 086, groups, `--quick`;
  helpers as `tests/scope_paths.py`'s; every run with `env={"HOME": scratch, "PATH": ...}` and no
  `XDG_CONFIG_HOME` unless set by the case; `VO_BIN` honoured). Groups:
  - `use`: quickstart's program run from the scratch dir and from a subdirectory: prints `{}`, the file is
    at `HOME/.config/veamo/session.json`; with `XDG_CONFIG_HOME=/abs/other` it lands there; with
    `XDG_CONFIG_HOME=rel` it lands under `HOME/.config`.
  - `escape`: under `file.write("config:veamo/")`, writes to `config_path("other/x")`, to
    `config_path("veamo") + "/../x"`, to an absolute path elsewhere, through a link `veamo/l -> /tmp/x`,
    and a link swapped after the check (as `scope_paths.py` does): each R0010, nothing written outside.
  - `unset`: `HOME` unset, empty, `rel`: `config_path("a")` gives the contract's errs; an operation under
    the scope with a hand-written absolute path is R0010 (nothing is granted).
- [X] T013 [P] [US1] Write `tests/cases/effects/anchored_record/` (a directory case as
  `tests/cases/effects/record/`): `main.vo` with `effects Storage = file.read("config:veamo/"),
  file.write("config:veamo/");`, its `vo.effects` showing `"config:veamo/"`; a second variant widening
  to `"config:"` is E0504 (as `record_shrink`/`net_port_widened` show the layout).
- [X] T014 [US1] Run them; confirm failure (`fs.config_path` is E0201).

### Implementation for User Story 1

- [X] T015 [US1] `std/fs.vo`: `home_path(p)` and `config_path(p)` with the contract's doc comments and
  one executed example each that does not depend on the machine: `config_path("/x") ==
  err("invalid path: /x") is true`, `home_path("a/../b") == err("invalid path: a/../b") is true`.
  Bodies `return __anchor(1, p);` / `__anchor(2, p)`.
- [X] T016 [US1] Run T012–T013; fix code until they pass; `make quick AREA=effects` and `AREA=fs`.

**Checkpoint**: veamo's storage can be declared and works outside tests.

---

## Phase 3: User Story 3 - Tests and recordings (Priority: P1)

**Goal**: `vo test` never touches the real home and starts each test empty; replay ignores `HOME`.

**Independent Test**: `tests/cases/effects/anchored_test` and `tests/anchored_scopes.py --group
replay,tests` pass.

- [X] T017 [P] [US3] Write `tests/cases/effects/anchored_test.vo`, `.cmd` (`test {}`), `.out`,
  `.code`: test `writes` makes `config_path("veamo")`, writes `session.json`, reads it back; test
  `starts_empty` asserts `fs.info(config_path("veamo/session.json"))` is `missing`; test `paths` checks
  the two invalid-path errs; no test prints an absolute path.
- [X] T018 [P] [US3] Add groups to `tests/anchored_scopes.py`: `replay` (record the quickstart program
  with `HOME=A`, replay with `HOME=B` and with `HOME` unset: same output; the recording has one `anchor`
  event), `tests` (`vo test` of `anchored_test` with `HOME` a scratch dir: the scratch dir's listing and
  `ls /tmp/vo-test-*` unchanged before and after; also after a test that fails mid-way and one that
  times out).
- [X] T019 [US3] In `src/testrun.c`: before each test body (beside `rt_effects_start(1)`), set the test
  home path (`$TMPDIR` if absolute else `/tmp`, + `/vo-test-PID-N`) in `src/rt_effects.c`
  (`rt_test_home(Str *path)` resetting the cached bases; `anchor_base` in a test returns it, made 0700 on
  first use, and `.config` under it for kind 2). After the test (beside `proc_sweep()`), remove it with
  `rm_tree` (new, `src/testrun.c`): `openat(O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)`, `getdents64`, `unlinkat`
  (with `AT_REMOVEDIR` for directories), recursion depth ≤ 256, never following links; a `ponytail:`
  comment naming the depth limit. Make sure workers started in a test see the same path (set before
  they fork).
- [X] T020 [US3] Run T017–T018; fix until they pass; `make quick AREA=effects` and `AREA=testing`.

**Checkpoint**: P1 stories complete.

---

## Phase 4: User Story 2 - The home directory (Priority: P2)

**Goal**: `"home:DIR/"` scopes with `fs.home_path`.

**Independent Test**: `tests/anchored_scopes.py --group home` passes.

- [X] T021 [US2] Add group `home` to `tests/anchored_scopes.py`: `file.write("home:notes/")` with
  `home_path("notes/a.txt")` from two start directories; `home_path("other/x")` write is R0010;
  `"home:notes/"` does not cover `config:` paths and the reverse (a `config_path` write under a
  home-only grant is R0010).
- [X] T022 [US2] Run it; it should pass with Phase 1–2's code; fix if not.

---

## Phase 5: Polish & Cross-Cutting Concerns

- [X] T023 [P] `docs/reference.md` scopes sentence: add "or under the home or configuration directory
  (`\"home:notes/\"`, `\"config:app/\"`, paths from `std.fs.home_path(p)`, `config_path(p)`)"; cut the
  same number of words elsewhere; `python3 tests/ref_examples.py` ≤ 15,200 and 0 problems.
- [X] T024 [P] `site/docs/guide/effects.md`: a section "State in the user's home" with the quickstart
  program, the two anchors, the test home, and "print paths relative to the anchor in tests";
  `python3 tests/site_examples.py` passes (the example must not depend on the machine: show the
  program, and output only of `vo test`).
- [X] T025 [P] `CHANGELOG.md` `## Unreleased`: anchored scopes, `home_path`/`config_path`, the test
  home, the new recording event (spec 086).
- [X] T026 Wire `tests/anchored_scopes.py --quick` into `Makefile`'s test list and `tools/quick.sh`'s
  `effects` area; `python3 tests/anchored_scopes.py` passes in full.
- [X] T027 Run quickstart.md's end-to-end program with a scratch `HOME`.
- [X] T028 Write `specs/086-home-file-scopes/results.md` (as spec 085's): what ran, what is deferred
  (`make test`, instrumented, stress, three architectures: after the feedback batch), the reference
  count, changed golden files. Mark spec.md Implemented (date; not released; long tests pending);
  `docs/reports/feedback-veamo-2026-12-09.md` row 3: "done (spec 086)".

---

## Dependencies & Execution Order

- T001, T002, T012, T013, T017 (tests) can be written first, in parallel.
- Phase 1 in order T003 → T011 (T004–T006 touch effects/check; T008–T010 the runtime).
- US1 (T014–T016) after Phase 1. US3 (T018–T020) after US1's T015 (its cases call `config_path`).
  US2 (T021–T022) after US1.
- Polish after the stories; T023–T025 in parallel; T026 → T027 → T028.

## Parallel Example

```text
Together: T001, T002, T012, T013, T017 (all test files)
Together after the stories: T023 (reference), T024 (guide), T025 (CHANGELOG)
```

## Implementation Strategy

- **MVP**: Phase 1 + US1: veamo's case works outside tests.
- Then US3 before anything ships: tests must not touch real homes.
- US2 is a few checks on what is already built.
- One commit after T028: "spec 086: file scopes in the home and configuration directories".
