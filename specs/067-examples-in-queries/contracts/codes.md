# Contract: catalog codes (spec 067)

The new code has an entry in `docs/errors.md` with a broken and a fixed example, and step cases
(`tests/cases/edit/rename_example_unread`, `tests/cases/edit/add_field_example_unread`). No existing
code changes meaning.

| Code | Name | Exit | Fixable | Trigger |
|---|---|---|---|---|
| W0604 | `example_not_read` | 0 | no | `vo edit` succeeded, and an example line of the program's own doc comments does not have the form `EXPR is VALUE` or does not check, so the edit could not see its names. At the line's text, in the coordinates of the edit's change lines. One per line, before the change lines. Reported by `vo edit` only. |
