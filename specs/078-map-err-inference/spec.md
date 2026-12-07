# Feature Specification: Expected types through map_err

**Feature Branch**: `078-map-err-inference`

**Created**: 2026-12-07

**Status**: Implemented (2026-12-07; not released)

**Input**: found building a webhook relay in vo. `push(ws, try map_err(workers.start_worker(fn(link) {
... }), workers.worker_error_text))` was refused: E0343, "`In` of `workers.start_worker` is known only
from this function's parameters", although the list's element type says `Worker[int, int]`. The same
call returned directly, or bound to a typed `let`, was accepted: the expected type stopped at
`map_err`, a builtin, and at `try` over it. The workaround was a typed `let` holding the anonymous
function with its whole function type.

## User Scenarios & Testing

**Independent Test**: `tests/cases/lambda_types/through_map_err`: a typed `let`, a `push` and a
`return` of `map_err(start_worker(fn(link) {...}), text)` (with and without `try`) check and run.

**Acceptance Scenarios**:

1. **Given** `map_err(f(...), g)` where the result's expected type is `result[T, E]` and `f`'s call
   needs it (a generic call whose type parameters its arguments do not fix, or one with an untyped
   anonymous function), **When** it is checked, **Then** `f(...)` is checked against `result[T, ?]`
   (its error type left open), as it would be alone.
2. **Given** `try map_err(...)` in such a place, **When** it is checked, **Then** `try` passes its
   expected type on, as it does for such calls written alone.
3. **Given** any other first argument (`ok(1)`, a variable, a call that fixes its own types), **When**
   `map_err` is checked, **Then** nothing changes.
4. **Given** `map_err(map_err(f(...), g), h)`, **When** it is checked, **Then** the hint passes through
   both (`tests/cases/lambda_types/through_map`).
5. **Given** `map(xs, fn(x) => f(...))` or `concurrent_map` where the resulting list's type is expected,
   **When** it is checked, **Then** the function's body is checked against the element type, so `f(...)`
   gets it (`tests/cases/lambda_types/through_map`).
