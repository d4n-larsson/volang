# Results: vo spec status from recorded results

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-11

`--results FILE` (`opt_results`, `src/main.c`) for `test` and `spec status`. In `src/testrun.c`:
`res_start` opens the file and writes the fingerprint line (`vo test`), or reads it and compares that line
(`vo spec status`); `res_note` appends a test's line after it ran; `res_status` finds a test's line by its
identifier, so `run_file_tests` passes that status to the report instead of running the test;
`res_finish` flushes the file (T0009 when it cannot be written).

| Criterion | Result |
|---|---|
| Tests | `test_steps/results`. |
| Docs | T0017 in `docs/errors.md` (catalog: 192 sections, 0 problems; contract in `contracts/codes.md`), `site/docs/tools/spec.md`, `test.md`, `exit-statuses.md`, the reference (15,199 of 15,200 tokens: the sentences on W0602/W0603, which their messages give, and on `@allow` as the other annotation were cut). |
