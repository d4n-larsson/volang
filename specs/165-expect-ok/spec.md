# Feature Specification: expect_ok

**Created**: 2027-01-01

**Status**: Implemented (2027-01-01), see [results.md](results.md)

**Input**: point 13 of the notes of the agent that built vofka with vo 0.49.0, and the user's decision. A test that needs the value of a
result had to `match`, with `expect(false)` in the other branch. A helper that returns the value had to return something there too, and called itself.

## Decisions

- **D1. This replaces the part of spec 156 (D2) that said no to it.** `expect(false)` marks a branch; it gives no value, so it did not do the same.
- **D2. It returns the value**, of any type, `void` too. Its type can come from its use, as for `value_or`.
- **D3. The value may be left unused.** E0405 is there for a result somebody forgot. Here the check is the purpose.
- **D4. A failure shows the expression and the `err`**, in the form of an operand of `expect`, so JSON readers need nothing new.
- **D5. No `expect_err`.** `expect_eq(r, err(...))` says more: which error.

## Requirements

- **FR-001**: `expect_ok(r)` in a test, a property or a function of `tests/` gives the value of an `ok`. An `err` fails the test at that place, with the
  expression and the `err`. Elsewhere it is E0410, and on what is no result E0301.
- **FR-002**: it counts as a check (W0602).
- **FR-003**: E0406 in a test names it.
- **FR-004**: the reference, the site, `vo explain` and the changelog say this, and the reference stays within its budget.
