# Results: Small library gaps from kvitter's tests

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-11

All in vo: `std/text.vo` `find_from` (byte by byte, as `rfind`), `std/lists.vo` `concat`, `std/json.vo`
`covers` (two private helpers, `object_covers` and `array_covers`, as vo has no `_` arm) and a
sentence on `==` in `Json`'s documentation. Each has a documented example (`doc_conformance.py`: 0
failures).

| Criterion | Result |
|---|---|
| kvitter's uses | `library/kvitter_gaps`: the end of an HTML comment after an offset, a concatenation, a reply checked for a nested field, a wrong value, a shorter array and a missing key, and `==` across key order. |
| Reference | unchanged (`vo doc` lists the functions). |

Deviation: kvitter proposed `json.contains`; std names are unique across modules (`tests/std_names.py`) and `text.contains` exists, so it is `json.covers`.
