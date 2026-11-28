# Feature Specification: Queries and edits see the names in examples

**Feature Branch**: `067-examples-in-queries`

**Created**: 2026-11-28

**Status**: Implemented

**Input**: User description: "Names inside doc comment examples are seen by the query and edit commands
(follow-up to spec 066). Today only `vo test` reads example lines (`#     EXPR is VALUE`), so
`vo edit rename` leaves the old name in examples, `vo query refs` and `vo query callers` do not list uses
in examples, and `vo edit add-field` does not add the field to `new Record { ... }` written in an example;
the example then fails at the next `vo test` with E0201 or a type error. Wanted: `vo query refs` and
`callers` list uses in the program's own example lines (marked as being in an example); `vo edit rename`
renames them in the same edit, with `--dry-run` showing them; `vo edit add-field` adds the default to
record literals in examples; `vo query type-at` answers at a position inside an example line; the
language server's references, rename, hover and go-to-definition do the same since they use the same
queries. `vo check`, `vo run` and `vo build` must still not report anything from example lines (spec 066
FR-005), and an example that does not parse or check must not stop a query or an edit: it is skipped.
Only the program's own files, as in spec 066. JSON stays schema version 1 with fields added only. Out of
scope: applying `vo check` fixes inside examples, names in backticks in description text, examples above
tests."

Background: since spec 066 an example line in a doc comment is code: `vo test` parses it, checks it and
runs it. Every other command still treats it as a comment. On a program whose `dist2` has two examples
and one call:

- `vo query refs main.vo dist2` lists the declaration and the call: 2 references, not 4.
- `vo edit rename main.vo dist2 distance2` changes 2 places. The examples keep `dist2`, and the next
  `vo test` stops with E0201 twice.
- `vo edit add-field main.vo Point "z: float = 0.0"` adds `z: 0.0` to the record literals in the code
  and not to the four in the examples, which then do not check.
- `vo query type-at` at a name inside an example is T0004: nothing to look up.

The edit commands exist so that a change which the checker can follow is made everywhere at once. Since
spec 066 that promise has a hole exactly where the documentation is, and the documentation is what the
edit silently breaks.

What this spec must keep:
- **Spec 066 FR-005**: `vo check`, `vo run` and `vo build` report nothing from example lines, and a
  comment never stops a program from being checked, run or built.
- **Principle II**: the machine-readable answers change only by added fields and values, within schema
  version 1.
- **Principle V**: no new command, option or syntax; the reference stays within its budget.

## User Scenarios & Testing *(mandatory)*

The users: AI coding agents and people changing a vo program with `vo edit` and reading it with
`vo query`, from the command line or through an editor that uses the language server.

### User Story 1 - A rename reaches the examples (Priority: P1)

An agent renames `dist2` to `distance2` with `vo edit rename`. The declaration, the calls and the two
example lines above the function all change in the same edit. `vo test` passes afterwards as it did
before, and the examples are now `main.vo::distance2#1` and `#2`.

**Why this priority**: it is the case where a correct command leaves the program's tests failing. Every
rename of a documented item hits it.

**Independent Test**: golden cases of `vo edit rename` (and `--dry-run`) on programs with examples that
use the renamed function, record, field, variant, case and constant, comparing the changed files and
running `vo test` on the result.

**Acceptance Scenarios**:

1. **Given** a function with example lines that call it, **When** it is renamed, **Then** every use in
   the program's own example lines is renamed with the code, and `vo test` on the result reports what
   it reported before, with the examples' identifiers following the new name.
2. **Given** the same program, **When** the rename is run with `--dry-run`, **Then** the changes inside
   example lines are listed with the others, each at its position in the comment, and nothing is
   written.
3. **Given** a record, a field, a variant, a case or a constant used in an example of another item,
   **When** it is renamed, **Then** its uses in that example are renamed.
4. **Given** an example line that does not parse or does not check, **When** a rename runs, **Then** the
   rename is carried out everywhere else, that line is left as it is, and the output names the line as
   one that was not read.
5. **Given** a rename whose new name is not allowed in the code (it is taken, or has the wrong form),
   **When** it runs, **Then** it is refused as today and no example line is changed.

---

### User Story 2 - References and callers include examples (Priority: P1)

A developer asks `vo query refs main.vo dist2` before changing `dist2`. The answer lists the
declaration, the call in `main` and the two uses in examples, each marked as being in an example, and
says 4 references.

**Why this priority**: `refs` is how a person or an agent learns what a change touches, and `rename`
must agree with it; an answer that leaves out code which `vo test` runs is wrong.

**Independent Test**: golden cases of `vo query refs` and `vo query callers`, text and JSON, on programs
with examples.

**Acceptance Scenarios**:

1. **Given** a function used in examples, **When** `vo query refs` is asked for it, **Then** each use in
   an example line is listed at its position in the comment, with the example's name
   (`dist2#1`) where a use in code names its function or test, and the count includes them.
2. **Given** the same, **When** `vo query callers` is asked, **Then** the calls in examples are listed
   the same way.
3. **Given** `--json`, **When** either query answers, **Then** a use in an example is a record of the
   existing kind with the existing fields, and its `in` names the example (`example "dist2#1"`), as a
   use in a test names the test.
4. **Given** a name that occurs in a comment's description text, in a string, or in an example line
   that does not check, **When** `refs` is asked, **Then** it is not listed, as today.
5. **Given** a program with no example lines, **When** any query runs, **Then** its output is exactly
   today's.

---

### User Story 3 - Adding a field reaches the examples (Priority: P2)

An agent adds a field to `Point` with `vo edit add-field main.vo Point "z: float = 0.0"`. Every
`new Point { ... }` in the program gets `z: 0.0`, including those written in example lines, and
`vo test` passes afterwards.

**Why this priority**: the same hole as the rename, for the other edit command; records are built in
examples more often than anywhere else in a comment, but fields are added less often than names change.

**Independent Test**: golden cases of `vo edit add-field` (and `--dry-run`) on a program whose examples
build the record, comparing the changed file and running `vo test` on the result.

**Acceptance Scenarios**:

1. **Given** examples that build the record with `new`, **When** a field is added, **Then** each such
   literal in an example line gets the field with its default, as the literals in code do.
2. **Given** `--dry-run`, **When** the edit runs, **Then** the additions inside example lines are listed
   with the others.
3. **Given** an example line that does not check, **When** the edit runs, **Then** it is left as it is
   and named in the output, as in a rename.

---

### User Story 4 - Looking things up inside an example (Priority: P3)

A developer hovers `dist2` inside an example line in the editor and sees its signature and
documentation; go-to-definition jumps to the function; find-references started there lists the same
references as from the code.

**Why this priority**: examples are code the reader looks at first; the lookups make them as readable
as the code below them, but nothing breaks without it.

**Independent Test**: golden cases of `vo query type-at` (text and JSON) at positions inside example
lines; the language server's test script asking hover, definition, references and rename at such
positions.

**Acceptance Scenarios**:

1. **Given** a position on a name or an expression inside an example line that checks, **When**
   `vo query type-at` is asked, **Then** it answers as for the same name or expression in code: type,
   declaration and, for a documented item, its `doc`.
2. **Given** a position inside an example line that does not check, on the word `is`, or in the
   description text of a comment, **When** `type-at` is asked, **Then** the answer is today's (nothing
   to look up).
3. **Given** the language server, **When** hover, go-to-definition, references or rename is asked at a
   name inside an example line, **Then** the answer is the one the same request gives at a use of that
   name in code, and references and rename include the uses in examples.

---

### User Story 5 - Impact lists the examples a change affects (Priority: P3)

A developer runs `vo impact main.vo --diff change.diff` on a diff that changes `dist2`. The affected
tests include `dist2#1` and `dist2#2`, the examples that `vo test --diff change.diff` would run.

**Why this priority**: `vo impact` and `vo test --diff` are two views of one answer; since spec 066 the
second includes examples and the first does not.

**Independent Test**: a golden case of `vo impact` (text and JSON) beside `vo test --diff --list` on
the same program and diff.

**Acceptance Scenarios**:

1. **Given** a diff that changes a function used in examples, **When** `vo impact` runs, **Then** the
   examples are listed among the affected tests by their identifiers.
2. **Given** any program and diff, **When** both commands run, **Then** the tests `vo impact` lists
   are the tests `vo test --diff` selects.
3. **Given** a diff that changes only an example line, **When** `vo impact` runs, **Then** that example
   is listed as affected.

### Edge Cases

- **`vo check`, `vo run`, `vo build`, `vo fmt`**: unchanged. None reports a diagnostic from an example
  line, and none is slowed by reading them.
- **The diagnostics of an example**: the query and edit commands never print them. An example that
  does not check is only left out of the answer (queries) or left unchanged and named (edits).
  `vo test` remains the command that reports why.
- **A name that is also a word of the description**: only example lines are read; `dist2` in the
  sentence "dist2 is cheaper" is text and is never listed or renamed.
- **The word `is`**: it belongs to the example's form, not to either expression; it is never a
  reference, and a program's own item cannot be confused with it because renaming looks at checked
  names, not at text.
- **Renaming an item changes the identifiers of its examples** (`dist2#1` becomes `distance2#1`), as
  renaming a test's function does not, because an example is named after its item. A `--test` selection
  written with the old identifier no longer matches; the rename's output shows the new name.
- **Examples above a `test` or a `prop`**: not read, as in spec 066.
- **Files of packages and the standard library**: not read and never changed; an edit already refuses
  to change them.
- **An example that uses an effect its function does not declare**: it does not check (spec 066), so
  it is skipped and named like any other.
- **Several uses on one example line**: each is its own reference and its own change.
- **An edit that would make an example line longer than the formatter's line limit**: the line is
  changed anyway; comments are not reflowed.
- **Unused-item warnings**: a function used only in an example is still unused for `vo check`, which
  does not read examples.
- **A program with errors in its code**: queries and edits behave as today (they answer where they
  can, or refuse); examples change nothing about that.

## Requirements *(mandatory)*

### Functional Requirements

**What is read**

- **FR-001**: `vo query refs`, `vo query callers`, `vo query type-at`, `vo impact`, `vo edit rename` and
  `vo edit add-field` MUST read the example lines of the doc comments of the program's own functions,
  records, variants, fields and cases: the same lines, by the same rules, that `vo test` runs
  (spec 066).
- **FR-002**: An example line that does not have the form `EXPR is VALUE`, or whose expressions do not
  check, MUST be left out of every query's answer and left unchanged by every edit; it MUST NOT make
  the command fail, and none of these commands may print its diagnostics.
- **FR-003**: `vo check`, `vo run`, `vo build` and `vo fmt` MUST behave exactly as before this spec.
- **FR-004**: Example lines in package files and in the standard library MUST NOT be read by these
  commands.

**Queries**

- **FR-005**: `vo query refs` MUST list every use of the target inside a read example line, at its
  position in the comment, and count it; `vo query callers` MUST do the same for calls and uses as a
  value.
- **FR-006**: A use in an example MUST be told apart from a use in code by what it is in: where a use
  in code names its function or test, a use in an example names the example (`example "dist2#1"`), in
  text and in the existing `in` field of JSON; no field is added, removed or changes meaning.
- **FR-007**: `vo query type-at` at a position on a name or expression inside a read example line MUST
  answer as for the same name or expression in code, including the `doc` object of spec 023.
- **FR-008**: `vo impact` MUST list, among the affected tests, the examples that `vo test --diff` with
  the same diff selects, by the identifiers `vo test --list` prints.

**Edits**

- **FR-009**: `vo edit rename` MUST rename every use of the target inside read example lines in the
  same edit as the code; `--dry-run` MUST list those changes with the others and write nothing.
- **FR-010**: `vo edit add-field` MUST add the field with its default to every literal of the record
  inside read example lines, as it does in code; `--dry-run` likewise.
- **FR-011**: When an edit leaves an example line unread (FR-002) in a file it may change, it MUST
  report each such line as a warning with a stable code, the line's span and a one-sentence message, in
  text and in JSON, so that the caller knows the edit may not have reached it; the edit still succeeds
  and its exit status does not change.
- **FR-012**: An edit that is refused today MUST be refused in the same way, and MUST change no example
  line.
- **FR-013**: After an edit of a program whose examples all checked and passed, `vo test` MUST report
  the same results as before the edit, apart from the names an edit changed.

**The language server**

- **FR-014**: Hover, go-to-definition, find-references and rename in the language server MUST give, at
  a name inside a read example line, what they give at a use of that name in code, and find-references
  and rename MUST include the uses in examples.

**The whole**

- **FR-015**: The JSON schema version MUST stay 1; the change adds values and one warning code only.
- **FR-016**: For a program with no example lines, the output of every command MUST be byte-identical
  to today's.
- **FR-017**: No command, option or syntax is added. The reference's statement that queries never match
  comments MUST be made true again (examples are the exception) within the token budget; the tools
  pages of the site and the changelog MUST describe the change.

### Key Entities

- **Example line**: as in spec 066: a line `#     EXPR is VALUE` in the doc comment of an item of the
  program, with a name (`ITEM#N`) and positions in the file. *Read* when it has the form and checks;
  *unread* otherwise.
- **Reference in an example**: a use of an item at a position inside a read example line, belonging to
  that example as a reference in code belongs to its function or test.
- **Unread line note**: the warning an edit prints for an example line it could not read.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: In the golden programs, after every `vo edit rename` and `vo edit add-field` on a program
  whose examples all pass, `vo test` passes with the same number of tests; before this spec the same
  edits leave at least one example that does not check.
- **SC-002**: For every item in the golden programs, the positions `vo query refs` lists are exactly
  the positions `vo edit rename --dry-run` would change.
- **SC-003**: For every golden program and diff, the tests `vo impact` lists equal the tests
  `vo test --diff --list` lists.
- **SC-004**: Every existing golden case of `query`, `edit`, `impact` and the language server on a
  program without example lines keeps its output byte for byte; `vo check` on a program with 1,000
  example lines takes no longer than before (within measurement noise).
- **SC-005**: `vo query type-at` on a 2,000-line program with 200 example lines answers in under
  100 ms, the limit spec 023 set for hover.
- **SC-006**: The reference does not grow.

## Assumptions

- "Checks" for an example means what `vo test` requires of it (spec 066): its expressions parse, its
  names resolve, both sides have one type, and it needs no effect its function does not declare.
- An unread example line is reported by edits and not by queries: a query's answer is a list of what
  was found, and `vo test` is where a broken example is reported; an edit that silently skips a line it
  was meant to change is the failure this spec removes, so it says so.
- Decided in planning (research R5, R6): no JSON field is added to references, because `in` already
  says what a use is in; the unread-line note is a warning of the catalog, W0604.
- The language server needs no change of its own beyond what the queries give it; if it keeps its own
  list of references, that list is built from the same reading of examples.
- `vo impact`'s other roles (functions, requirements) do not change; an example has no requirement.
- Renaming an item's examples' identifiers with the item is accepted: identifiers are derived names,
  and spec 066 already says they are not stable under changes to the item.

## Out of Scope

- Applying the fixes of `vo check` diagnostics inside example lines (for instance when imports change
  form, as in the migration to module imports).
- Names in backticks, or anywhere else, in the description text of a comment.
- Example lines above a `test` or a `prop`.
- Reading or changing examples in packages and the standard library.
- Counting a use in an example as a use for the unused-item warnings of `vo check`.
