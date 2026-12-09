# Implementation Plan: A lenient read takes `null` as absent

**Branch**: `094-lenient-null-default` | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

## Summary

`from_record` (`src/json_derive.c`) reads a record's keys in document order and afterwards fills the
fields not seen with their `@default`, `none` or the `missing` problem. Under `from_json_lenient`
(mode bit 32), a key whose value is `null` and whose field has `@default` is skipped like an undeclared
key: the field stays unseen, so the existing default pass fills it. One condition, no new code paths.
Documentation: `from_json_lenient`'s doc comment, the guide's std.json paragraph, spec 084's contract
(a note). The reference's std.json row stays as is (budget at 15,200; it already says only what the
lenient read is for).

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One rule an agent can predict: in a lenient read, `null` for a defaulted field is the default. | Pass |
| II. Machine-readable feedback | No new code; the problems a strict read gives are unchanged. | Pass |
| III. Determinism | Depends on the document only. | Pass |
| IV. Test-first | `json_derive/lenient_null_default` first, failing. | Pass |
| V. Minimal surface | No new syntax or annotation; strict reads unchanged. | Pass |
| VI. Backend services | A server's input stays strict; a client reads other services' `null`s without `Option` boilerplate. | Pass |

## Project Structure

`src/json_derive.c`, `std/json.vo` (doc comment, line count kept), `site/docs/guide/standard-library.md`,
`tests/cases/json_derive/lenient_null_default.*`, CHANGELOG.

## Complexity Tracking

None.
