# Implementation Plan: Expected types through map_err

**Spec**: [spec.md](spec.md)

## Summary

`src/check_expr.c`: `map_err_arg(e)` is true for `map_err(a, g)` whose `a` passes `needs_expected` or
`lambda_arg` (the tests `try` already uses for calls written alone); `check_try` adds it to its
condition. `map_err_hint` gives `result[T, <error>]` from the expected `result[T, ...]` (the error type
is a wildcard in `ty_unify`, so the call's own error type stands); `check_map_err` checks `a` against it
instead of against nothing. Only such calls get the hint, so builtins like `ok(...)` never adopt the
wildcard.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | The obvious form is accepted; the workaround (a typed `let` for the function) is no longer needed. | Pass |
| II. Machine-readable feedback | Fewer false E0343/E0310 reports; no new code. | Pass |
| III. Determinism | Checker only. | Pass |
| IV. Test-first | `lambda_types/through_map_err` failed with 15 errors before. | Pass |
| V. Minimal surface | No reference change. | Pass |
| VI. Backend services | Write: a pool of workers started in a loop reads as it should. | Pass |
