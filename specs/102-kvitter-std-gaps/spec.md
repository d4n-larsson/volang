# Feature Specification: Small library gaps from kvitter's tests

**Feature Branch**: `102-kvitter-std-gaps`

**Created**: 2026-12-11

**Status**: Implemented (2026-12-11; not released)

**Input**: finding 10 of `docs/reports/feedback-kvitter-2026-12-11.md`: no start offset for `find` (the comment
remover in `src/tests/languages.vo` slices first), no list concatenation, no structural JSON comparison
(tests compared bodies as exact strings, which depends on key order, or searched them with `find`), and a
decode with a type argument needs an annotated `let`.

Review (2026-12-11):
- **`text.find_from(s, sub, from)`**, not a third argument to the builtin `find` (builtins have one
  arity); `std.text` already has `rfind`.
- **`lists.concat(xs, ys)`**, not `xs + ys` (an operator for lists is a language change for one use).
- **`json.covers(whole, part)`** for "these fields have these values": objects by key, arrays by
  position and length, other values equal. **No `json.equal`**: `==` on `Json` values already compares
  objects without regard to key order (they are maps); `std.json` now says so, which is what kvitter
  lacked.
- **Deferred:** type arguments on a call (`body_as[kvitter.Page](a)`): a language change, and
  `value_or(from_json(j), default)` (spec 101) now takes the type from the default.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Checking replies and scanning text (Priority: P1)

**Independent Test**: `tests/cases/library/kvitter_gaps`.

**Acceptance Scenarios**:

1. `find_from(s, sub, from)` is the first match at or after byte `from`, or -1; a `from` below 0 is 0.
2. `concat(xs, ys)` is a new list, `xs` then `ys`.
3. `covers(whole, part)`: true when every key of an object in `part` is in `whole` with a covering
   value, every array has the same length with covering elements, and every other value is equal.
4. `parse_json(a) == parse_json(b)` is true for objects with the same members in another order.
