# Feature Specification: Statements before an example's expression

**Feature Branch**: `091-example-statements`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released; long tests pending)

**Input**: finding 9 of `docs/feedback-veamo-2026-12-09.md`, reviewed critically with the user on
2026-12-09. std's doc comments hold 102 examples that start with statements
(`#     let w: Worker[int, str] = ...; tell(w, 21) == err(...) is true`). The same form in a program's
doc comment is E0110 "Expected an expression, found `let`", so veamo rewrote such examples as `test`
blocks.

Review: the two disagree because they are run by different code. A program's example line is parsed
by `vo test` (spec 066) as one expression, `is`, and a value. std's examples never reach that parser:
`tests/doc_conformance.py` splits everything before the last `; ` off as setup statements and runs the
rest as the example (spec 014). So the language accepts a form in std that it refuses in programs, and
`vo doc` shows agents that form. Options weighed with the user: rewriting std's 102 examples as single
expressions (several would need helper functions or would be lost), or documenting the difference
(std keeps showing a refused form). Decided: programs accept the form std uses.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Setup statements in a program's example (Priority: P1)

A developer documents a function whose example needs a value built first, in one example line, as std
does.

**Why this priority**: it is the finding.

**Independent Test**: a program with `#     let b = new Box { n: 2 }; twice(b) is 4` passes `vo test`;
the same with a wrong value fails naming the example; `vo test --list` lists it.

**Acceptance Scenarios**:

1. **Given** an example line of the form `STATEMENT; ...; STATEMENT; EXPR is VALUE`, **When** `vo test`
   runs, **Then** the statements run in order and `EXPR` is compared with `VALUE` as for a one-expression
   example.
2. **Given** any statement a test body may contain (`let`, `var`, `set`, a call such as `push(s, 1)`,
   `try` where the documented function's effects allow it), **When** used before the expression,
   **Then** it is accepted with the same rules as in a test.
3. **Given** a statement with an error (an unknown name, a type mismatch), **Then** the diagnostic
   points into the example line, as one in the expression does today.
4. **Given** an example whose last segment is not `EXPR is VALUE` (`let a = 1; let b = 2;`), **Then**
   E0605 as today, its message saying the form (statements, then `EXPR is VALUE`).
5. **Given** a `;` inside a string, a block or a function literal in the example, **Then** it does not
   split the example: only top-level `;` separate statements.

---

### User Story 2 - One rule for std and programs (Priority: P1)

The toolchain and the documentation describe one example form, used the same way in std and in
programs.

**Independent Test**: every example in std passes when run the way `vo test` runs a program's examples
(the same parser), not only through `doc_conformance.py`.

**Acceptance Scenarios**:

1. **Given** std's 102 examples with statements, **When** parsed by the program example parser, **Then**
   all parse (a check over std that fails if one does not).
2. **Given** the reference and E0605's catalog entry, **Then** they state the form once:
   statements first, then `EXPR is VALUE`.

### Edge Cases

- `#     x is 1` (no statements) behaves exactly as today.
- An example whose statements end with `;` and then nothing (`let a = 1;`) is E0605.
- A `return` or `break` among the statements is refused as in a test body.
- Names declared by the statements are local to that example; each example line is its own test.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: A program's doc example line may start with statements, each ending with a top-level
  `;`, followed by `EXPR is VALUE`.
- **FR-002**: The statements run before the comparison, in the example's own scope, with the rules of
  a test body; diagnostics point into the example line.
- **FR-003**: Example lines without statements behave as today; malformed ones are E0605 with a message
  naming the full form.
- **FR-004**: std's examples parse with the same parser (checked by the test suite).
- **FR-005**: The reference's doc-comment sentence and E0605's entry state the form, within the
  reference's budget (a cut of the same size).
- **FR-006**: The finding's status records it done.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: The finding's example program passes `vo test`; a wrong value fails with the example's
  name.
- **SC-002**: All 102 std examples with statements parse with the program example parser.
- **SC-003**: Every existing golden case is unchanged.
- **SC-004**: The reference stays within its token budget.

## Assumptions

- The split rule is std's existing one (statements before the last top-level `;`), so std's examples
  need no change.
- No new error code: E0605 covers a malformed example, its message extended.
