---

description: "Task list for vo-lang spec 087: Starting a program that outlives the call"
---

# Tasks: Starting a program that outlives the call

**Input**: Design documents from `specs/087-detached-processes/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R6), data-model.md,
contracts/start-detached.md, quickstart.md

**Tests**: REQUIRED (constitution IV). The golden case and `tests/detached.py` land first and fail.

**Organization**:
- Foundational: the two builtins and the signature code `L` (every story needs them).
- US1 (P1) start and go on; US3 (P1) tests and recordings; US2 (P1) `inherited` (independent vo
  code; done last as it needs nothing else).
- Polish: docs, reference with a cut, wiring. `make test`, instrumented, stress and the three
  architectures are deferred to the end of the feedback batch (the user's call).

## Conventions

- **Surface**: exactly contracts/start-detached.md: `start_detached`, `inherited`, `started` in
  `std/process.vo`; recording event `detach`. Decisions: research.md R1–R6.
- **Never a real browser or desktop program.** Every test uses fake programs written to a scratch
  directory (`#!/bin/sh` scripts) put first on `PATH` or named by path.
- Between edits: `make quick AREA=fs` (it covers `src/process.c` and `std/process.vo`).
- **No existing golden case may change.**

---

## Phase 1: Foundational (blocking)

- [X] T001 `src/check_expr.c` `code_type`: add `case 'L': return ty_list(ty_list(t_str)); /* spec 087 */`
  and the letter to the comment above `builtin_sigs`.
- [X] T002 Register two builtins: `src/vo.h` `B_RUN_DETACHED (135)` (`__run_detached(all, env) ->
  result[void]`) and `B_STARTED (136)` (`__started() -> list[list[str]]`), `B_LAST` 136;
  `src/check_expr.c` `B_COUNT` 136, names after `"__anchor"`, signatures `[135] = "SS>u"`,
  `[136] = ">L"`; `src/rt_call.c` `BU_RUN_DETACHED`, `BU_STARTED` (static assert's first terms
  `BU_STARTED == B_LAST && BU_RUN_DETACHED == B_RUN_DETACHED && BU_ANCHOR == B_ANCHOR`), dispatch to
  `io_run_detached((List *)a0, (List *)a1)` and `rt_started()`; `src/check_effects.c`
  `[B_RUN_DETACHED] = EF_PROCESS`.
- [X] T003 `src/replay.c` and `src/vo.h`: `EVK_DETACH (49)`, `EVK_LAST` 49, `"detach"` in `ev_names`,
  `d_table` ("starts `$1` without waiting"), `n_table` ("a detached start of `$1`"); in `io_replay`
  treat `EVK_DETACH` as `EVK_RUN` for the argument comparison and description (`kind == EVK_RUN ||
  kind == EVK_DETACH` at the three places), but not for the directory test (no directory); check the
  event validation (`replay.c` near "spec 017: path or program") accepts it (kind ≥ `EVK_INFO`).
- [X] T004 Stub `io_run_detached` and `rt_started` in `src/process.c` returning err "not yet" and `[]`;
  `make` with zero warnings.

---

## Phase 2: User Story 1 - Starting a program and going on (Priority: P1) 🎯 MVP

**Goal**: `start_detached` starts a program that outlives the call and vo, without a shell.

**Independent Test**: `tests/detached.py --group survive,leaks,errors` passes.

### Tests for User Story 1

- [X] T005 [P] [US1] Create `tests/detached.py` (docstring: spec 087, groups, `--quick`; helpers as
  `tests/anchored_scopes.py`'s: scratch dir per group, `VO_BIN` honoured, a fake program `helper`
  `#!/bin/sh\nsleep "$1"; echo "$2" > "$3"`). Groups:
  - `survive`: a vo program `start_detached("./helper", ["0.5", "done", OUT], [])` then, by argument,
    returns normally, raises a runtime error (`exit(1)` is not one: use `let x = [1][5];`), loops until
    `--timeout 1`, or blocks on stdin while the script SIGKILLs it after 0.2 s; in each of the four
    cases plus a plain return, 10 runs (`--quick` 2): the vo program ends first, then within 3 s OUT
    holds `done`. Also: the call returns within 0.3 s although the helper sleeps 0.5 s.
  - `leaks`: one vo program starts `./helper 0 x /dev/null` 1,000 times (`--quick` 100), then prints
    the number of its own children still present (`/proc/self/task/*/children` read via `process.run`
    of `cat` is not possible from vo without a grant: instead the script reads
    `/proc/PID/task/*/children` and `/proc/PID/fd` of the vo process while it waits on stdin after the
    loop): no child, and the descriptor count equals the one printed before the loop by the same method.
  - `errors`: a program not found gives the err `run` gives for it (compare with `run` of the same
    name in the same program); an ungranted program is R0010 (exit 70); a NUL in an argument is R0007.
  - Standard streams: the helper variant `ls -l /proc/self/fd > OUT` shows 0, 1, 2 → `/dev/null` and
    nothing else but its own descriptor for OUT; `ps -o sid= -p PID` differs from vo's session.
- [X] T006 [US1] Run it; confirm it fails (`start_detached` is E0201).

### Implementation for User Story 1

- [X] T007 [US1] `src/process.c` `rt_run_detached(List *argv, List *env)` per research R1:
  `resolve_program` + `exec_path(path, -1)` ("not found" err as `rt_run`); `av`/`ev` arrays as `rt_run`;
  an error pipe with `O_CLOEXEC`; `fork`; in the first child: `setsid()`, `fork` again; the second
  child: open `/dev/null` `O_RDWR`, `dup` to 0, 1, 2, move the error pipe to 3 with `O_CLOEXEC`,
  `close_range(4, ~0)`, clear the signal mask, `execve`, on failure write the errno to the pipe and
  `exit_group(127)`; the first child `exit_group(0)` right after its `fork`. The parent closes the
  write end, `wait4(first child)`, reads the pipe until EOF: 4 bytes → the err text `rt_run` makes
  for that errno (reuse its formatting), else `ok`. Do not call `sys_die_with_parent` or `setpgid`.
- [X] T008 [US1] `io_run_detached(List *all, List *env)`: `split_dir`, `run_check` (with `io_pend(EVK_DETACH, program)`:
  parametrize `run_check`'s pending kind), then by mode: replay → `io_replay(EVK_DETACH, ...)`; test →
  T012; else `rt_run_detached` and `io_record(EVK_DETACH, program, 0, argv, r)`.
- [X] T009 [US1] `std/process.vo`: `start_detached` with the contract's doc comment and an example that
  runs without starting anything (an ungranted or invalid call is not possible in an example; use
  `started() == new list[list[str]] is true` on `started`, and leave `start_detached` without an
  example if the doc checker allows, else an example under the doc runner's test mode, where nothing
  starts: `start_detached("true", [], []) == ok() is true`). Body: `return __run_detached(["./",
  program] + arguments, vars);` (as `run` builds `dir_argv`).
- [X] T010 [US1] Run T005's groups; fix until they pass; `make quick AREA=fs`.

---

## Phase 3: User Story 3 - Tests and recordings never start anything (Priority: P1)

**Goal**: under `vo test` nothing starts and `started()` lists what was asked; replay starts nothing.

**Independent Test**: `tests/cases/process/detached_test` and `tests/detached.py --group replay,tests`.

- [X] T011 [P] [US3] Write `tests/cases/process/detached_test.vo`, `.cmd` (`test {}`), `.out`, `.code`:
  `fn open(url: str) -> result[void] uses process("xdg-open")` calling `start_detached("xdg-open",
  [url], [])`; test "asks to start" (uses process("xdg-open")) expects `open("https://x.test/a b") ==
  ok()` and `started() == [["xdg-open", "https://x.test/a b"]]`; test "starts empty" expects
  `started() == new list[list[str]]`. Add groups to `tests/detached.py`: `tests` (a `vo test` of a
  test that starts `./helper 0 started OUT`: OUT never appears), `replay` (record a run that starts the
  helper with `--record`, delete OUT, replay: same output, OUT not made again; the recording has one
  `detach` event).
- [X] T012 [US3] `src/process.c`: under `rt_testing()` `io_run_detached` appends a copy of `argv`
  (`[program, args...]`) to a static `List *test_starts` and returns `ok` without resolving or
  starting; `rt_started()` returns `test_starts` (or an empty list); reset `test_starts = 0` at each
  test's start (call a new `proc_test_reset()` beside `rt_log_reset()` in `src/testrun.c` and
  `src/prop.c`). `std/process.vo` `started()` with the contract's doc comment and example
  `started() == new list[list[str]] is true`.
- [X] T013 [US3] Run T011's case and groups; fix until they pass; `make quick AREA=fs` and
  `AREA=recorded`.

---

## Phase 4: User Story 2 - Passing on chosen environment variables (Priority: P1)

**Goal**: `inherited(names)`.

**Independent Test**: `tests/detached.py --group env` and the `opener` group.

- [X] T014 [P] [US2] Add groups to `tests/detached.py`: `env` (a vo program `uses console,
  env("A_SET", "B_SET", "C_UNSET")` printing `join(process.inherited(["B_SET", "C_UNSET", "A_SET"]),
  ";")` with A_SET=1, B_SET=2: `B_SET=2;A_SET=1`; asking `D_OTHER` outside the scope is R0010) and
  `opener` (quickstart's `open` with a fake `xdg-open` first on `PATH` writing `$1` and `$DISPLAY` to
  OUT; `DISPLAY=:9` in vo's environment: OUT holds the URL and `:9`; the program's effects mention
  `process("xdg-open")` and no `sh`).
- [X] T015 [US2] `std/process.vo` `inherited(names) -> list[str] uses env`: loop, `env(name)`, push
  `name + "=" + v` on ok. Doc comment from the contract; example: `inherited(new list[str]) == new
  list[str] is true`.
- [X] T016 [US2] Run the groups; `make quick AREA=fs`.

---

## Phase 5: Polish & Cross-Cutting Concerns

- [X] T017 [P] `docs/reference.md` std.process row: add `start_detached` (no wait; outlives vo) and
  `inherited(names)` (env); cut as many words elsewhere; `python3 tests/ref_examples.py` ≤ 15,200, 0
  problems.
- [X] T018 [P] `site/docs/guide/files-and-processes.md` "## Running programs": a paragraph and example
  (a `vo-test` block: the opener and a test reading `started()`), saying the exit status is never seen,
  that the program outlives vo, and that nothing starts in tests; `python3 tests/site_examples.py`.
- [X] T019 [P] `CHANGELOG.md` `## Unreleased`: the three functions and the `detach` event (spec 087).
- [X] T020 Wire `"detached.py --quick"` into `Makefile`'s test list and `tools/quick.sh`'s `fs` area
  scripts and file map (`tests/detached.py` → fs); `python3 tests/detached.py` passes in full.
- [X] T021 Write `specs/087-detached-processes/results.md` (as spec 086's); spec.md Implemented (date;
  not released; long tests pending); `docs/reports/feedback-veamo-2026-12-09.md` row 4: "done (spec 087; no
  std.desktop)". Commit.

---

## Dependencies & Execution Order

- T001–T004 first (one chain). T005, T011, T014 (tests) can be written in parallel with them.
- US1 (T006–T010) → US3 (T012–T013; shares `io_run_detached`) → US2 (T015–T016, independent vo code).
- Polish after the stories; T017–T019 in parallel; T020 → T021.

## Parallel Example

```text
Together: T001–T004 (builtins), T005 (detached.py), T011 (golden case)
Together after the stories: T017 (reference), T018 (guide), T019 (CHANGELOG)
```

## Implementation Strategy

- **MVP**: Phase 1 + US1: a program can start and leave a helper.
- US3 before release: tests must never open windows.
- US2 is a small vo helper.
- One commit after T021: "spec 087: starting a program that outlives the call".
