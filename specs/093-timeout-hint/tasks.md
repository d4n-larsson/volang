---

description: "Task list for vo-lang spec 093: R0009 says when its limit was the default"
---

# Tasks: R0009 says when its limit was the default

## Phase 1: User Story 1 - A long-running program stopped by the default limit (Priority: P1) 🎯 MVP

- [X] T001 [P] [US1] `tests/cases/run/timeout_default.vo` (a loop that never ends), `.cmd` `run {}` (no
  `--timeout`), `.err` with the `vo run` message of the spec, `.code` 124.
- [X] T002 [P] [US1] `tests/cases/test/timeout_default.vo` (a test that never ends), `.cmd` `test {}`,
  `.out` with the test message, `.code`.
- [X] T003 [US1] Run both; confirm they fail (today's message).
- [X] T004 [US1] `src/main.c`: `long opt_timeout_given;` set to 1 where `--timeout` is parsed; declared in
  `src/vo.h`. `src/interp.c` `rt_timeout`: when `!opt_timeout_given`, the test message under
  `t_running`, else the `vo run` message; otherwise today's.
- [X] T005 [US1] Run T001–T002 and every case that reaches R0009 (`grep -rl R0009 tests/cases`); all
  unchanged but the two new ones.

## Phase 2: Polish

- [X] T006 [P] `docs/errors.md` R0009: the defaults (10 s for `vo run` and per test, none for a built
  executable), `--timeout 0`, `vo build`; `python3 tests/catalog.py`.
- [X] T007 [P] `CHANGELOG.md`: R0009's message names the default and the ways out (spec 093).
- [X] T008 `tests/run.sh tests/cases` (all); results.md; spec Implemented; feedback row 12 done; commit.
