# Feature Specification: Several cases in one match arm

**Feature Branch**: `090-grouped-arms`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released; long tests pending)

**Input**: finding 7 of `docs/feedback-veamo-2026-12-09.md`, reviewed critically with the user on
2026-12-09. The finding had two parts.

**7a, grouped arms (taken).** A `match` on a variant lists every case (`else` is E0415, so that a case
added later is reported, E0401), and an arm takes one case. A key handler that ignores ten keys spends
twenty lines on `case home { return []; }` and the like; in veamo this pushed `on_key` over the
50-statement limit (W0703) twice. Evidence across the vo programs written so far: of 210 `match`
statements, 12 groups of binding-free arms share a body (23 arms would go): veamo's key handler (8
arms), vo-postgres' TCP errors (6), vositegen (2) on variants, and string matches in veamo's HTML
converter, view and events (2–3 arms each). Grouping keeps every case named, so E0401's guarantee is
unchanged.

**7b, ignoring a result (declined).** The finding proposed `ignore(r)` or allowing `let _ = r;`
(E0404). Of 44 empty `case err(_) {}` arms in those programs, 9 belong to a `match` that ignores the
whole result, all cleanup or best-effort calls (closing a socket, a rollback, QUIT, a worker message);
the other 35 use the `ok` value and drop the error, and most of those are veamo's JSON fallbacks, which
spec 084 removes. E0404 exists so an error is never lost silently, and a one-word way to drop one would
be what an agent reaches for to make E0404 go away instead of `try`. Decided: E0404 stays as it is; the
guide shows the cleanup pattern (a `match` with an empty `err` arm, or a helper that logs the error).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Several cases of a variant with one body (Priority: P1)

A developer handling a variant writes the cases that share a body in one arm, still naming each case.

**Why this priority**: it is the finding's case (the key handler).

**Independent Test**: a `match` with `case home, end, insert { return []; }` runs that body for each of
the three cases; leaving out a case anywhere is still E0401; naming a case twice (in one arm or in two)
is E0402.

**Acceptance Scenarios**:

1. **Given** a variant `match` with an arm listing several cases without bindings, **When** the value is
   any of them, **Then** that arm's body runs.
2. **Given** such a `match` that omits a case, **When** checked, **Then** E0401 as today, its fix adding
   the missing case as its own arm.
3. **Given** a case named twice, in the same arm or in two arms, **When** checked, **Then** E0402.
4. **Given** a grouped arm whose cases carry values, **When** written as `case a(_), b(_)` (values
   ignored), **Then** it is allowed; **When** any case in a group binds a name (`case a(x), b`), **Then**
   a new error says that a grouped arm cannot bind names, because the name would not exist for the other
   cases, and suggests separate arms.
5. **Given** `result`, **Then** the same rules: `case ok(_), err(_)` is allowed (it matches everything,
   which is a full `match`).

---

### User Story 2 - Several literals with one body (Priority: P2)

A developer matching an `int` or a `str` writes the literals that share a body in one arm.

**Independent Test**: `case "s", "strike", "del" { ... }` runs for each of the three strings; a
literal repeated anywhere is E0414's sibling (the existing duplicate-arm error).

**Acceptance Scenarios**:

1. **Given** `match tag { case "i", "em" { ... } else { ... } }`, **When** `tag` is `"em"`, **Then** the
   first arm runs.
2. **Given** a literal that appears twice in the `match`, **When** checked, **Then** the existing error
   for a repeated arm.
3. **Given** constants in a group, **Then** they work as constant arms do today.

---

### User Story 3 - Formatting, tools and diagnostics (Priority: P1)

A developer formats, queries and edits programs with grouped arms, and gets the same quality of
diagnostics.

**Independent Test**: `vo fmt` is stable on grouped arms; `vo query`, `vo edit rename` (renaming a case
in a group) and the LSP handle them; the tree-sitter grammar parses them; errors point at the case in the
group.

**Acceptance Scenarios**:

1. **Given** grouped arms, **When** formatted, **Then** `case a, b, c {` with `, ` between cases, kept on
   one line while it fits the formatter's line width, else one case per line with the `{` after the last.
2. **Given** a rename of a variant case used in a group, **When** `vo edit rename`, **Then** the group's
   occurrence is renamed.
3. **Given** a diagnostic about one case in a group (unknown case, repeated case, a binding), **Then**
   its span is that case, not the whole arm.

### Edge Cases

- A group with one case is an ordinary arm.
- Cases with fields (`case moved { x, y }`, spec 060) bind names, so they cannot be grouped; `case
  moved {}` without names is grouped like a value-less case if that form exists, else not.
- `else` remains refused for variants (E0415) and required last for literals (E0414).
- E0401's fix keeps adding one arm per missing case (it does not extend an existing group).
- A trailing comma (`case a, b, {`) is a syntax error with a fix removing it.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: A `case` may list several patterns separated by `,`, each a value-less case, a case with
  its value ignored (`name(_)`), a literal or a constant; the arm's body runs when any of them matches.
- **FR-002**: No pattern in a group may bind a name: a new error code, with the message saying why and a
  suggestion to write separate arms.
- **FR-003**: Exhaustiveness (E0401), repetition (E0402 and the literal arms' rule), `else` (E0414,
  E0415) are checked over all patterns of all arms as today.
- **FR-004**: `vo fmt`, the tree-sitter grammar, `vo query`, `vo edit`, the LSP and the reference handle
  grouped arms.
- **FR-005**: The reference's `match` rule and table row state the form, within the token budget (a cut
  of the same size).
- **FR-006**: The finding's status records 7a done and 7b declined, with the reasons.

### Key Entities

- **Arm**: one or more patterns, an optional binding (only when it has one pattern), a body.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: veamo's key handler's 8 arms returning `[]` become one arm, and its `on_key` falls under
  the 50-statement limit without `@allow` (shown by a program of the same shape).
- **SC-002**: The 12 groups found in the vo programs can each be written as one arm (a test program per
  shape: variant, `result`, `str`, `int`).
- **SC-003**: `vo fmt` is idempotent over all golden cases and the new ones; every existing golden case
  is unchanged.
- **SC-004**: The reference stays within its token budget.

## Assumptions

- **A second spelling is accepted** (Principle I): separate arms with identical bodies stay valid. A
  formatter rule merging them, or a warning asking for a group, would change existing programs and the
  order of arms; neither is part of this spec.
- **No bindings in groups**: a name bound in one pattern of a group would not exist when another
  matched; requiring the same name with the same type in every pattern (as some languages do) is more
  rules for 23 arms.
- **7b**: `let _ = r;` for results stays E0404; no `ignore` builtin.
