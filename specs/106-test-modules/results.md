# Results: Modules of tests/ that test files import

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-11

`load_imports` (`src/loader.c`) hands an import whose file is under the entry's `tests/` to
`tests_import`: from a file that is not test code it is E0217; otherwise a new file takes the entry's
directory as its own and joins the test files (`tests_add`), so `file_in_tests` holds for it (W0705,
spec 103's limits). `load_tests` skips a file an import already loaded.

| Criterion | Result |
|---|---|
| Tests | `test_steps/test_modules`, `imports/tests_from_program`; the 175 imports, imports_v03, multi, structure and test cases and the 6 test steps pass. |
| Docs | E0217 in `docs/errors.md` (catalog.py: 191 sections, 0 problems; its contract in `contracts/codes.md`), `site/docs/tools/test.md`, the reference's sentence on `tests/` (15,200 of 15,200 tokens: "and `expect_eq` reports both values" cut, which the next paragraph says). |
