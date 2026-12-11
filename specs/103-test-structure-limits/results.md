# Results: Structure limits for tests

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-11

`src/check_structure.c`: `F_TEST_LINES` 800 for a file for which `file_in_tests` holds, `S_TEST_STATEMENTS`
100 for an item that is not a `fn` (a test or property) or is in such a file; the messages take the limit.
`docs/errors.md` (W0702, W0703), `site/docs/guide/structure.md` and the reference's structure paragraph
say so.

| Criterion | Result |
|---|---|
| Tests | `structure/test_too_long` now has 101 statements (it had 51, which no longer warns); `structure/tests_dir` is new. All 32 structure cases pass. |
| Reference | "(W0703; tests 800 and 100)"; 15,193 of 15,200 after specs 101-105. |
