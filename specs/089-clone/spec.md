# Feature Specification: An independent copy of a value

**Feature Branch**: `089-clone`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released; long tests pending)

**Input**: finding 6 of `docs/feedback-veamo-2026-12-09.md` ("a record copied with some fields
changed"), reviewed critically with the user on 2026-12-09.

The finding: records are shared references, and there is no syntax for "this record with these fields
changed", so copying means listing every field. In veamo, `rich.with_text` exists only to copy a
9-field `Span` with new text; and a test changed `story.id` on a record already stored in a list, which
silently changed the stored one too. The finding proposed `new Span { ..s, text: t }`.

Review of the proposal:
- **How often**: across the vo programs written so far (veamo, vorelay, voledger, vositegen, kvitter
  and others), 3 of 282 `new` expressions copy most fields from one value (veamo `Span` 8 of 9,
  `Typing` 3 of 4; vorelay `Job` 8 of 10).
- **Principle I**: `..s` is a second way to build a record.
- **Field additions**: `vo edit add-field` puts a new field into every `new` so a reviewer sees each
  place; a spread copies it silently, which is wrong exactly where the copy should not carry it (an id,
  a timestamp).
- **Aliasing**: a spread is shallow. A copied `Span` with a list field still shares the list, so the
  surprise behind veamo's test bug remains one level down, while the syntax suggests a copy.
- **Cost**: grammar, parser, checker, formatter, tree-sitter grammar, LSP and reference tokens at a full
  budget.

Decided with the user: no new syntax. A builtin that makes an independent (deep) copy of a value,
after which the fields to change are set: `let c = clone(s); set c.text = t;`. It covers the 3 copy
sites and the aliasing case (copy before changing), for records, lists and maps alike.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A changed copy of a record (Priority: P1)

A developer needs a record like an existing one with a field or two different, without changing the
original and without listing every field.

**Why this priority**: it is the finding's case.

**Independent Test**: `clone` of a record, then `set` on the copy: the copy has the new value, the
original is unchanged, `==` between them is false.

**Acceptance Scenarios**:

1. **Given** a record value, **When** cloned and a field of the clone is set, **Then** the original's
   field is unchanged.
2. **Given** a record with list, map and record fields, **When** cloned and a nested value of the clone
   is changed (`push` to its list, `set` in its map, `set` on its nested record's field), **Then** the
   original's nested values are unchanged: the copy is independent all the way down.
3. **Given** any clone, **Then** it is `==` to the original until one of them changes.

---

### User Story 2 - Changing a value taken from a collection without changing the collection (Priority: P1)

A developer (or a test) takes a record out of a list or map to make a variant of it, and must not
change what the collection holds.

**Why this priority**: veamo's test bug; the same mistake is natural for anyone used to value records.

**Independent Test**: a record stored in a list is cloned, the clone changed and pushed: the list holds
both, the first unchanged.

**Acceptance Scenarios**:

1. **Given** `let s = clone(xs[0]); set s.id = 2;`, **Then** `xs[0].id` is unchanged.
2. **Given** a list or map, **When** cloned, **Then** changing the clone (`push`, `set`, `remove`)
   leaves the original as it was.

---

### User Story 3 - What cannot or need not be copied (Priority: P2)

A developer clones values that hold functions or handles and gets a defined, documented result.

**Independent Test**: clone of a record with a function field and with a database handle field checks
and runs as documented.

**Acceptance Scenarios**:

1. **Given** immutable values (`int`, `float`, `bool`, `str`, `bytes`, variants without mutable
   parts, function values), **When** cloned, **Then** the same value (nothing to copy).
2. **Given** a value that names an outside resource (a database, a connection, a worker, a socket),
   **When** cloned, **Then** the clone names the same resource; the resource itself is not duplicated.
   Documented in the builtin's description.
3. **Given** a value with a cycle (a record reachable from itself through fields), **When** cloned,
   **Then** the same structured runtime error as `==` gives for values nested too deeply (R0005), never a
   hang.
4. **Given** two fields of one value pointing at the same list, **When** cloned, **Then** each gets its
   own copy (sharing inside the value is not kept). Documented.

### Edge Cases

- Ordered collections (`ordered_map`, `set`, `deque`, ...) clone like maps and lists.
- `Option` and `result` values clone their payload.
- Generic code: `clone(v)` with `v: T` works for any `T`.
- Large values: cloning is linear in the value's size; memory limits apply (R-code on exhaustion).

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: A builtin `clone(v)` returns a value of the same type, equal to `v` (`==`), sharing no
  mutable part with it.
- **FR-002**: Immutable values and function values are returned as they are; handles to outside
  resources are copied as names of the same resource.
- **FR-003**: Cycles and over-deep values stop with R0005, as `==` does.
- **FR-004**: The name `clone` is free in all programs written so far (no local, parameter or function
  uses it), so no program breaks; `copy` was rejected because programs (and the reference's own
  example) use it as a local name, which a builtin name forbids.
- **FR-005**: The reference's record paragraph says how to change a copy (`clone`, then `set`), and the
  builtin table lists `clone`, within the token budget (a cut of the same size).
- **FR-006**: The finding's status records the decision: no spread syntax, and why.

### Key Entities

- **Clone**: a value equal to the original whose mutable parts (records, lists, maps, collections) are
  new.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: veamo's `with_text` becomes `let c = clone(s); set c.text = t; return c;` and the 3 copy
  sites found shrink to two lines each (shown by a test program of the same shape).
- **SC-002**: For 1,000 generated values of nested record, list and map types, the clone is `==` to the
  original, and a random change to the clone at any depth leaves the original `==` to a saved snapshot.
- **SC-003**: Every existing program and golden case is unchanged.
- **SC-004**: The reference stays within its token budget.

## Assumptions

- Deep, not shallow: a shallow copy would leave the aliasing surprise one level down, which is what
  the review found wrong with the spread.
- A builtin, not a std function: it works on every type, generic code included, and the runtime
  already walks values by their static type (for `==`, JSON and the workers' transfer form).
