# Feature Specification: value_or, a result's value or a default

**Feature Branch**: `101-value-or`

**Created**: 2026-12-11

**Status**: Implemented (2026-12-11; not released)

**Input**: finding 1 of `docs/reports/feedback-kvitter-2026-12-11.md`. There is no short way to turn a
`result[T]` into a `T` with a default: `std.option.or_else` does it for an `Option`, `get_or` for a map
key, and there is no `??`. A helper reading one JSON field, `""` when it is missing, is a nested `match`
of 12 to 17 lines; kvitter has nine of them (`code_of`, `token_of`, `posted_id`, `text_of`, `link_of`,
`quoted`, `unquoted`, `tag_name`, `contents`). The agent first wrote `json.text_field(j, "link") ?? ""`.

Review (2026-12-11):
- **A builtin, `value_or(r, default)`.** The helpers for results are builtins (`map_err`); a module
  cannot be named `result` (a type name). kvitter proposed `or_else`, but a builtin's name is reserved
  everywhere (E0202), and `std.option.or_else` is used in veamo, the guides, the examples and the
  benchmarks: the builtin takes the name C++ gives the same operation, beside `get_or`.
- **Several steps take no new syntax.** kvitter also proposed a `try_or(default) { ... }` block for
  "parse, then read a field, else a default". The reference already says to put the steps in a function
  that uses `try`; `value_or` on that function's result is the default. The reference's paragraph on
  several steps says so.
- **Rejected:** `??` (an operator only for results, a second spelling of a call); `or_else` for both
  results and options (it would replace `option.or_else`, a breaking change for a name).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A field or a default (Priority: P1)

A developer reads a value that may be missing and goes on with a default, in one expression.

**Independent Test**: `tests/cases/value_or/`.

**Acceptance Scenarios**:

1. **Given** `ok(v)`, **Then** `value_or(r, d)` is `v`; **given** `err(e)`, **then** `d`. Any error type.
2. **Given** a call whose type comes from its place (`json.from_json(j)`) or an `ok`/`err` literal,
   **Then** its type is `result[T]` with `T` the default's type.
3. **Given** a first argument that is not a result, **Then** E0301 ("Expected a `result`"); a default of
   another type than `T`, E0301 at the default.

## Requirements *(mandatory)*

- **FR-001**: `value_or(r: result[T, E], default: T) -> T`, pure, listed by `vo doc` and in the reference's
  builtin table.
- **FR-002**: the reference stays under its 15,200 tokens.
