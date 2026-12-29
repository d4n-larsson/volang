# Feature Specification: keywords as field names

**Created**: 2026-12-29

**Status**: User Story 1 implemented (D1, 2026-12-29), see [results.md](results.md). User Story 2 waits for a program that needs it.

**Input**: the agent that built the game `spy_vs_spy`: "I wanted `result` as a field name in a message to the page
and had to use `outcome`. `match` and `record` are also natural names in a game."

`record Reply { result: int; }` is E0110, "Expected a name, found `result`". Spec 040 met the same with `bytes` and
`test`.

**The JSON key is already free.** An annotation gives a field another key (spec 084):

```
record Reply {
    @json("result") outcome: int;
}
```

encodes as `{"result":3}` and reads back. So no message format is out of reach. What is left is that the error
doesn't say so, and that the name in the source is not the one its author wanted.

## Decisions for review

- **D1. Recommended: only the hint (User Story 1).** The error names the annotation, and the agent goes on after one
  round. This changes no grammar. User Story 2 can be added later without breaking a program; the reverse is
  not true.
- **D2. If the language changes, only record fields do** (User Story 2). After a `.`, before the `:` in
  `new Name { ... }`, and in a record's declaration, a keyword can be nothing but a name, so the parser needs no
  guessing.
- **D3. The fields of a variant's case are a record's fields** (spec 060): `case go(g)` binds one value, read as
  `g.places`, and `@json` works on them. So the error and D2 hold there too. (The draft said otherwise.)
- **D4. Not functions, parameters, variables or constants.** Those stand where a statement or an expression begins.
- **D5. What User Story 2 costs:** the parser, `vo fmt`, `vo edit rename` and `add-field`, `vo query`, the
  language server, and three editor grammars, two of which colour by word and would show such a field as a keyword.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - The error says what to do (Priority: P1)

1. **Given** a record field named by a keyword, **when** it is checked, **then** there is one error that says the word
   is a keyword and shows `@json("result")` above a field of another name, and no second error follows from it.
2. **Given** the same in a variant's case with fields, **then** the error is the same.
3. **Given** `r.match` or `new R { match: 1 }` where no record declares such a field, **then** the error is the one for an
   unknown field.

### User Story 2 - A keyword names a record's field (Priority: P2, not recommended now)

1. **Given** `record Reply { result: int; match: int; }`, **when** a program builds one, reads `r.result`, sets
   `set r.match = 2;` and encodes it, **then** it works as with any other name.
2. **Given** that program, **then** `vo fmt` leaves it unchanged, and `vo edit rename` renames the field to and from
   a keyword.

### Edge Cases

- **A row or settings record** uses the fields' own names, not `@json` (spec 084). A column named `match` is read with
  `select match as match_id`; an environment variable can't be renamed that way. The plan checks whether the hint should
  say so.
- **A call through a field**, `r.match(x)`: reads as a call of the function in the field (User Story 2).

## Requirements *(mandatory)*

- **FR-001**: User Story 1, with a case in `tests/cases/parse` for each scenario.
- **FR-002**: User Story 2 only if D1 is decided the other way. Then a plan comes first, with the grammars.

## Success Criteria *(mandatory)*

- **SC-001**: One error for each such field, and following it gives a program that checks and has the wanted JSON key.
- **SC-002**: `make test` passes.

## Assumptions

- The list of keywords doesn't change.
