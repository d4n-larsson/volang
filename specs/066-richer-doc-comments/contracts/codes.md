# Contract: catalog codes (spec 066)

The new code has an entry in `docs/errors.md` with a broken and a fixed example, and golden cases
(`tests/cases/doc_examples/form*`). No existing code changes meaning.

| Code | Name | Exit | Fixable | Trigger |
|---|---|---|---|---|
| E0605 | `example_form` | 65 | no | an example line (`#` and five spaces) in the doc comment of a function, record, variant, field or case of the program is not an expression, the word `is` and an expression, with nothing after. At the line's text. Reported by `vo test` only. |

## Changed triggers of existing codes

| Code | Change |
|---|---|
| E0501, E0503 | also for an example that needs an effect its function does not declare; the item is named `example "NAME#N"` and there is no fix. |
| any check code | may be reported at a span inside an example line, by `vo test` only. |
