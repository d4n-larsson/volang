# Feature Specification: `vo fmt` breaks groups that hold a block function literal

**Feature Branch**: `095-fmt-block-lambdas`

**Created**: 2026-12-10

**Status**: Implemented (2026-12-10; not released)

**Input**: found 2026-12-09 while bringing the site's examples up to date (commit `6867b4d8`):
`vo fmt` on `examples/secure-notes/src/store.vo` rewrites a record literal whose fields include
function literals with block bodies from one field per line into fields packed onto the closing lines
of those bodies, one of them 112 columns, past the 100-column limit. The output is stable (`vo fmt
--check` accepts it), so the file is left unformatted for now.

Reproduction (`fn(int) -> int` fields `keep` and `drop`, a `str` field `label`):

```vo
fn make(name: str) -> Ops {
    return new Ops {
        name: name,
        keep: fn(x) {
            let y = x + 1;
            return y;
        },
        drop: fn(x) {
            let y = x - 1;
            return y;
        },
        label: "a label long enough to matter here, and some more words"
    };
}
```

is written as

```vo
fn make(name: str) -> Ops {
    return new Ops { name: name, keep: fn(x) {
        let y = x + 1;
        return y;
    }, drop: fn(x) {
        let y = x - 1;
        return y;
    }, label: "a label long enough to matter here, and some more words" };
}
```

**Cause** (`src/fmt.c`): a statement is printed, then printed again with one group (a list literal,
record literal or argument list) written one item per line, as long as some line is over the limit.
`fm_pick` only considers a group on the line where the group *starts*. A block function literal makes
its group span several lines; the first fits, so a later line over the limit is never broken. And
nothing keeps items from following a body's closing `}` on the same line (`}, drop: fn(x) {`), which
hides where one field ends and the next starts even when every line fits.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Formatting a record of handlers (Priority: P1)

A developer (or agent) writes a record literal, list or call whose items include function literals with
block bodies, such as `security.Browser`'s `keep`, `find` and `end`, and runs `vo fmt`. The result has
one item per line, every line within 100 columns where a break is possible.

**Why this priority**: it is the bug; std.security and std.web ask for records of functions, so the
shape is common in services.

**Independent Test**: the reproduction above, in either form, formats to the first form; `vo fmt` on
`examples/secure-notes/src/store.vo` leaves its `security.Browser` literal one field per line.

**Acceptance Scenarios**:

1. **Given** a record literal, list literal or argument list with a block function literal that is not
   its last item, **When** formatted, **Then** it is written one item per line, even when it would fit
   otherwise (`[fn(x) { ... }, fn(x) { ... }]` included).
2. **Given** such a group whose only block function literal is its last item, **When** formatted,
   **Then** unchanged: `concurrent_map(xs, 2, fn(u) {` ... `})` and `new T { a: 1, f: fn() {` ...
   `} }` keep their first line, as long as it fits.
3. **Given** any line over 100 columns inside a group that spans several lines (after a block body),
   **When** formatted, **Then** the group crossing it is broken as one starting on that line would be.
4. **Given** the output of `vo fmt`, **When** formatted again, **Then** unchanged.

### Edge Cases

- A function literal with an expression body (`fn(x) => x + 1`) is one line; it does not trigger
  scenario 1.
- A group nested in a block body (a call inside a handler): its lines are its own statement's and are
  broken there, as today.
- A line that cannot be broken (a long string, an operator chain) stays long, as today.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: A list literal, record literal or argument list that has a block-bodied function literal
  before its last item is written one item per line.
- **FR-002**: No line a group writes at its own level is over 100 columns where a break is possible.
  (With FR-001 this needs no change of its own: a group's lines after a block body are then closing
  lines, or start a group of their own, which is already broken. The lines inside a body belong to its
  statements; an unbreakable long line there does not break the enclosing call.)
- **FR-003**: `vo fmt` stays idempotent and never changes what a program means (the existing checks of
  formatted output).
- **FR-004**: A group whose block function literal is its last item keeps today's layout.

## Success Criteria *(mandatory)*

- **SC-001**: The reproduction formats to the one-field-per-line form; `examples/secure-notes/src/store.vo`
  is formatted with it and passes `vo fmt --check`.
- **SC-002**: Every golden `fmt` case passes unchanged except where its expected output has a block
  function literal before a group's last item; of the repository's other `.vo` files, only those with
  that shape would format differently.

## Assumptions

- One item per line for such a group is the canonical form even when it fits: it is the form people
  write (`examples/secure-notes/src/store.vo` was written so), and it shows where each item ends.
