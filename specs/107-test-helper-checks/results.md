# Results: Checks in the functions of tests/

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-11

- `check_fn` (`src/check.c`) checks a function of a `tests/` file with `ck_in_test` 3, so `expect` and
  `expect_eq` are allowed (W0603 applies); `assume` stays for properties. A call from a test to such a
  function counts for W0602 (`src/check_expr.c`, beside `ensures`).
- `tf_at` (`src/rt_test.c`) records the failing check and walks the frames to the test's: the call made
  in the test's frame is `tf_call` when the check lies outside the test's text. `report_test`
  (`src/testrun.c`) prints it after the failure's details and writes `called_at`.

| Criterion | Result |
|---|---|
| Tests | `test/helper_checks`; `test/expect_outside` (the new message); 266 test, check, structure and prop cases pass. |
| Docs | E0410 in `docs/errors.md`, `site/docs/tools/test.md`, the reference ("only in tests and functions of `tests/`"; 15,199 of 15,200 tokens: "(they return no result)" cut). |
