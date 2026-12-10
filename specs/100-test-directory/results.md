# Results: A program's tests in a tests/ folder beside its entry file

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-10

`check_program` (`src/loader.c`) loads the entry file's imports and then, except for `vo run` and
`vo build` (mode 1), `load_tests`: the `.vo` files of `tests/` beside the entry, in name order. Each is
loaded with the entry's directory as its own, so its imports resolve as the entry's do, and its
dependencies are loaded as usual; all of them join the program's files (`ld_files`), so `vo test`,
`vo check`, `vo effects`, `--list` and `--test` see them with no change of their own. `file_in_tests`
answers for W0705 (`src/check_structure.c`), which returns early for them.

| Criterion | Result |
|---|---|
| SC-001 | `test_steps/test_dir` failed first (only `money.vo`'s example ran, and `vo.effects` had no line of the folder) and passes: the folder's three tests run after the program's own, are listed as `tests/money.vo::...`, are recorded as `tests/money.vo:...`, `vo check` is clean (W0705 would report both tests of `tests/money.vo`), and `vo run` prints 1200. |
| SC-002 | kvitter's end-to-end tests moved from `main.vo` to `src/tests/` (offline, accounts, live) with their helpers in `served.vo`: `vo check` reports only its older W0702 on `messages.vo`, and `main.vo` no longer imports the test package, so `vo build` packs 41 files instead of 42. |
| SC-003 | The reference stays at ~15199 tokens of 15200: the sentence on `vo test` grew, and two in the same section were made shorter. `make test` passes: 1658 golden cases, 315 + 109 steps, 94 scripts. |

Deviations: none.
