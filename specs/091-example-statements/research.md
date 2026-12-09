# Research: Statements before an example's expression

As of `a294e54c`.

## R1. Where the change goes: `parse_example_only` (`src/parse.c`)

Today it parses one expression, `is`, a value, and builds an `N_TEST` (`NF_EXAMPLE`) whose block is one
`expect_eq(EXPR, VALUE)` statement (spec 066). `src/doc.c` lexes each example line (`lex_range`) and
calls it; `vo test` runs the tests, `vo check`/`vo query` read them quietly (spec 067, diagnostics
dropped).

**Decision**: before parsing the expression, find the last `;` at bracket depth 0 among the line's
tokens. If there is one, parse statements with the ordinary statement parser until that position (each
consumes its own `;`), push them into the test's block, then parse `EXPR is VALUE` from the remaining
tokens as today and append the `expect_eq`. Statements are then checked and run exactly as a test
body's (FR-002); their diagnostics carry the example line's positions (the tokens come from the line).

**Rationale**: the split rule is the one std's examples already follow (`doc_conformance.py`, spec 014:
everything before the last `; `), so std's 102 examples parse unchanged; depth counting keeps a `;` in
a block or function literal (`fn() { ...; }`) inside its statement; a string's `;` is inside one token.

**Alternatives**: trying `parse_expr` and falling back to statements on failure (error recovery is
global state in the parser: messy); splitting the text on `; ` as the Python script does (wrong for a
`; ` inside a string or block).

## R2. Errors

- Nothing after the last `;` (`let a = 1;`), or no `is`: E0605 as today, with the message extended:
  "An example is `EXPR is VALUE`, after any statements: `let b = ...; f(b) is 4`."
- A statement the test body refuses (`return`) is refused by the checker as in a test.
- No new code.

## R3. Checking std's examples with the program parser (FR-004)

std files cannot be run as a program (their `__` builtins are std-only), and a new CLI flag for this
would be surface for a test. **Decision**: `tests/example_forms.py` reads every std example from
`vo doc --json`, writes them as example lines of one documented function in a scratch program, runs
`vo test --json` on it, and requires no syntax diagnostic (E01xx, E0605) among the results; name errors
(std's unqualified names) are expected and ignored. It is wired into `make test` and the `docs` quick
area.

## R4. Reference

The doc-comment sentence's "`#     EXPR is VALUE`: an example, which `vo test` runs" gains "(statements
may come first: `let b = ...; f(b) is 4`)": about 8 words, with a cut of the same size.
