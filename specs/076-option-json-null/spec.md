# Feature Specification: Option is JSON's nullable value

**Feature Branch**: `076-option-json-null`

**Created**: 2026-12-07

**Status**: Implemented (2026-12-07; not released)

**Input**: found building a webhook relay in vo. Its admin API answers
`{"subscription": 1, "status": "pending", "last_status": null, "last_error": null}`: fields that are
absent until an attempt was made. The record field for that is `option.Option[int]`, but `to_json` and
`json_reply` wrote it as `{"some": 503}` or `"none"` (the generic form of a variant), so the relay built
`json.Json` values by hand to get `null`. `from_row` already read SQL NULL as `none` (spec 026), and
`from_json` refused `null` for an `Option` field. Decided with the user on 2026-12-07: null both ways,
noted as a change that may affect programs written for 0.16.

## User Scenarios & Testing

### User Story 1 - Nullable fields in answers and request bodies (Priority: P1)

A developer declares `last_status: option.Option[int];` in a record and answers it with `json_reply`:
`none` is `null` and `some(503)` is `503`. A request body with `"last_status": null` binds to `none`, and
`503` to `some(503)`.

**Independent Test**: `tests/cases/json_derive/option_null`: to_json and write_json of records, lists
and nested options; from_json of null, a value and a wrong type; a POST body bound and answered by a
std.web route.

**Acceptance Scenarios**:

1. **Given** an `Option[T]` anywhere in a value (a field, a list element, a map value), **When** it is
   converted with `to_json`, `json_reply` or any std.web answer, **Then** `none` is `null` and `some(v)` is
   v's JSON form.
2. **Given** JSON for an `Option[T]`, **When** it is read with `from_json`, a std.web input or `row_as`,
   **Then** `null` is `none` and any other value is `some` of it, read as `T` (a wrong type is the usual
   problem, `expected integer, got string`).
3. **Given** `Option[Option[T]]`, **When** `some(none)` is written, **Then** it is `null`, and reads back
   as `none`: the one value that does not round-trip (documented).

## Requirements

- **FR-001**: to_json and the direct JSON writer (std.web's answers) write `none` as `null`, `some(v)` as v.
- **FR-002**: from_json (every mode) reads `null` as `none` and any other value as `some`.
- **FR-003**: other variants keep their form (`"case"`, `{"case": value}`).
- **FR-004**: the reference, `std.json`'s docs and spec 029's JSON contract state the form.
