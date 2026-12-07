# Implementation Plan: Option is JSON's nullable value

**Spec**: [spec.md](spec.md)

## Summary

`src/json_derive.c` knows std.option's `Option` already (`is_std_variant`, used by `from_row`). One
`is_option` test in each of the three walkers: `to_j` (Json values), `jt_value` (JSON text for std.web's
answers) and `from_j`, whose existing nullable-column branch loses its "database row only" condition.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One form for an absent value in JSON, the one every API uses; no new syntax. | Pass |
| II. Machine-readable feedback | No new code; a wrong type is reported as before. | Pass |
| III. Determinism | A pure change of encoding. | Pass |
| IV. Test-first | `json_derive/option_null` failed before (`{"some":503}`, null refused). | Pass |
| V. Minimal surface | The reference row says `(none is null)`; the `std.sqlite` row's "`Option[V]` for NULL" is dropped as implied: net +0 words. | Pass |
| VI. Backend services | Write: nullable fields of an API without building Json by hand. Review: the record says which fields may be absent. | Pass |
| Compatibility | A program that wrote `Option` to JSON gets `null`/the value instead of `"none"`/`{"some": v}`, and one that read `{"some": v}` back now gets a problem. CHANGELOG states it; no golden case or example in the repository relied on the old form. | Accepted with the user |
