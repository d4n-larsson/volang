# Results: keywords as field names (2026-12-29)

User Story 1. The parser reads a keyword as a field's name where only a field can stand: before the `:` of a declaration
or a literal, and right after a `.`. The declaration gets the one error; a use is then an ordinary field, or an unknown one.

| | Result | How it was checked |
|---|---|---|
| FR-001 | met | `tests/cases/parse/keyword_field`, `keyword_field_unknown`, `keyword_field_dot` |
| SC-001 | met | three such fields used eight times give three errors; `tests/cases/json/keyword_key` is the program the error advises |

A row or a settings record doesn't use `@json` (spec 084). The error speaks only of the JSON key, so it promises nothing there.

What User Story 2 would still need: dropping the error, and the work of D5 in the formatter, the edits, the language server
and the grammars.
