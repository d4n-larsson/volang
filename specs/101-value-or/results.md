# Results: value_or

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-11

`value_or` is builtin 139 (`B_VALUE_OR`): `src/check_expr.c` checks it (the default first when the
result's type must come from its place), `src/rt_call.c` returns the payload of an `ok` (tag 0) or the
default. The reference has its row under the collections' `clone`, and the paragraph on several steps
names it; to stay under the budget, three sentences elsewhere were shortened (the list of mutations, the
line that a `result[T]` error propagates through a `result[U]` function, "covering `ok` and `err`").

| Criterion | Result |
|---|---|
| Values | `value_or/values`: a JSON field and a missing one, `parse_int`, a typed error, `from_json` with its type from the default (a list and a record), an `ok` literal. |
| Errors | `value_or/not_result`, `value_or/wrong_default`: E0301. |
| Docs | `vo doc value_or`; `doc/all` and `doc/all_json` list it; `doc_conformance.py` 0 failures (563 examples). Reference 15,193 of 15,200 after specs 101-105. |

Deviation: the name. `or_else` was implemented first and broke `std.option` (E0202 on its `or_else`).
