# Feature Specification: Richer doc comments without new syntax

**Feature Branch**: `066-richer-doc-comments`

**Created**: 2026-11-28

**Status**: Implemented

**Input**: User description: "Richer doc comments without new syntax (follow-up to spec 023 hover docs).
Three changes: (1) `vo test` runs every `#     EXPR is VALUE` example line in the program's own doc
comments as a test, reporting a failing example with file, line, expected and actual value; today only
std's examples are checked, by tests/doc_conformance.py. (2) An item may have several example lines;
today only the topmost is kept. `vo doc`, `vo query type-at --json` hover docs and the site show all of
them; the JSON change must stay within schema version 1 (field added, existing `example` field kept).
(3) Paragraphs in descriptions: a bare `#` line starts a new paragraph instead of all lines being joined
by spaces; the summary is shown in lists, the full text by `vo doc NAME` and on hover. No tags, no markup
(Principle V); the reference grows by a sentence or two and stays in its token budget. Out of scope:
checking backticked names, @deprecated, @param/@return tags, block or trailing comments."

Background: a doc comment in vo is the comment lines directly above an item, and a line
`#     EXPR is VALUE` is its example (spec 023). Compared with Javadoc this is small, and three limits
show in use:

- An example in a program is only text. Nothing runs it, so it can say `dist2(p, q) is 25.0` long after
  `dist2` changed. The standard library's examples are run, but by a script of the toolchain's own test
  suite, not by anything a user has.
- An item has one example: the topmost example line is kept and the others are dropped without a word. A
  function cannot show its normal case and its edge case.
- A description is one run of text: every line is joined to the one before with a space, so a longer
  explanation cannot be divided, and a list of items shows all of it.

What this spec must keep:
- **Principle V**: no new doc syntax. No tags, no markup. The three changes give a meaning to what can
  already be written (an example line, a second example line, an empty comment line).
- **Principle II**: the machine-readable answers change only by added fields, within schema version 1.
- **One source**: what `vo doc`, hover and the site show for an item is the same record.

## User Scenarios & Testing *(mandatory)*

The users: people writing and reading vo programs, and AI coding agents, which read doc comments through
`vo doc` and `vo query` to understand code they did not write and run `vo test` after every change.

### User Story 1 - An example that is wrong fails the tests (Priority: P1)

A developer changes `dist2` so that it returns the distance instead of the squared distance, and runs
`vo test`. The comment above `dist2` still says `dist2(origin(), new Point { x: 3.0, y: 4.0 }) is 25.0`.
The run reports the example as failed, with its file and line, the value the comment promises and the
value the expression gave.

**Why this priority**: documentation that is checked is the one thing here Javadoc does not have, and it
is what makes the other two changes worth using: more examples and longer descriptions are only better
when they stay true.

**Independent Test**: golden cases running `vo test` on programs whose doc comments have an example that
holds, one that does not, one that stops with a runtime error and one that does not check, comparing the
report and the exit status.

**Acceptance Scenarios**:

1. **Given** a function with an example line whose expression gives the stated value, **When** `vo test`
   runs, **Then** the example is counted among the tests that passed.
2. **Given** an example line whose expression gives another value, **When** `vo test` runs, **Then** the
   run fails and the report names the example's file and line, the expected value and the actual value,
   as a failing `expect_eq` does.
3. **Given** an example line whose expression stops with a runtime error, **When** `vo test` runs,
   **Then** the example fails with that error's code and the example's file and line, and the other
   tests still run.
4. **Given** an example line that is not `EXPR is VALUE`, or whose expression or value does not check
   (an unknown name, a wrong type), **When** `vo test` runs, **Then** it reports a diagnostic at the
   example's line with a code, the span and a fix where one exists, and runs nothing, as for a test that
   does not check; `vo check` and `vo run` on the same program are unaffected.
5. **Given** a program with examples, **When** `vo test --list` runs, **Then** each example is listed
   with its own identifier, the kind `example` and its location, and `--test ID` runs that one.
6. **Given** an example above an item that is not exported, **When** `vo test` runs, **Then** the
   example runs: it can name everything the file it stands in can name.

---

### User Story 2 - Several examples for one item (Priority: P2)

A developer documents `pad_left` with its normal case and with the case where the text is already long
enough. Both lines are examples: `vo doc` prints both, hovering a call shows both, and `vo test` runs
both.

**Why this priority**: one example shows the usual case; the second is where the reader learns what the
function does at the edge. Today the second is dropped without notice.

**Independent Test**: golden cases of `vo doc ENTRY NAME`, `vo doc --json` and
`vo query type-at --json` on an item with three example lines; a `vo test` case where the second
example fails.

**Acceptance Scenarios**:

1. **Given** an item with three example lines, **When** `vo doc ENTRY NAME` runs, **Then** it prints all
   three in the order written.
2. **Given** the same item, **When** `vo doc --json` or `vo query type-at --json` answers for it,
   **Then** the record has `examples`, a list of the three in the order written, and `example`, the
   first one, as today.
3. **Given** an item with one example, **When** the record is printed, **Then** `example` is as today and
   `examples` has that one entry.
4. **Given** an item with three examples of which the second is wrong, **When** `vo test` runs, **Then**
   the first and third pass and the second is reported alone.
5. **Given** a standard-library item with several example lines, **When** the documentation site is
   built, **Then** its page shows all of them.

---

### User Story 3 - Descriptions with paragraphs (Priority: P3)

A developer writes two lines saying what `settle` does, an empty comment line, and three lines on how
rounding is shared out. `vo doc ENTRY settle` and hover show two paragraphs. The list of the file's
items shows the first paragraph only.

**Why this priority**: it lets a description be as long as the item needs without making every list
long; it matters less than the examples because a long description can be read today, only less easily.

**Independent Test**: golden cases of `vo doc` (one item, and a list) and of `type-at`, text and JSON, on
items whose comments have an empty comment line; the existing cases for one-paragraph comments are
unchanged.

**Acceptance Scenarios**:

1. **Given** a comment with an empty comment line (`#` alone) between two groups of lines, **When**
   `vo doc ENTRY NAME` runs, **Then** it prints two paragraphs with an empty line between them; inside a
   paragraph the lines are joined as today.
2. **Given** the same item, **When** a list of items is printed (a module, a package, `vo doc` with no
   name), **Then** the item's line shows the first paragraph only.
3. **Given** the same item, **When** `vo doc --json` or `type-at --json` answers for it, **Then**
   `description` holds the full text with the paragraphs separated by an empty line, and `summary`, an
   added field, holds the first paragraph.
4. **Given** a comment with no empty comment line, **When** any of these commands answers, **Then** the
   text and `description` are exactly today's, and `summary` equals `description`.
5. **Given** a comment with paragraphs and examples, **When** the item is printed, **Then** the examples
   are not part of any paragraph, wherever in the comment they stand.

### Edge Cases

- **A program whose examples were never true**: existing programs can have example lines that do not
  hold or do not check, because nothing ran them. Their `vo test` starts to fail on those lines. This is
  the purpose of the change; the changelog says so, and the report gives the line and both values.
- **An indented comment line that is not meant as an example**: a line starting `#` and five spaces is an
  example today, whatever it says. It stays one: when it is not `EXPR is VALUE`, `vo test` reports it as
  in US1/AC4, and the fix is to indent it differently or make it an example.
- **An example that needs effects** (it reads a file, the clock, the network): an example of a function
  may use the effects that function declares, and `--list` shows them; it runs under the fixed clock and
  seed of `vo test`. An example that cannot hold on every machine should be a sentence in the
  description, not an example line.
- **Examples above fields and cases**: comment lines above a record field or a variant case are shown on
  hover (spec 023); an example line there is run like any other.
- **Examples above a `test` or a `prop`**: a test's comment is its documentation in `--list`
  (spec 018), not an item's doc comment; example lines there are not run and nothing else changes.
- **Examples in packages and the standard library**: `vo test` runs the examples of the program's own
  files only, as it runs only the program's own tests; a package's examples are run when the package
  itself is tested.
- **Several empty comment lines in a row, or one at the top or the bottom of the comment**: they
  separate paragraphs once; no empty paragraph is made.
- **An empty comment line between two example lines**: both are examples of the item; the empty line
  changes nothing.
- **A blank line** (not a comment line) between the comment and the item, or inside the comment, ends the
  doc comment as today: what is above it does not document the item, and its example lines are not run.
- **`vo fmt`**: keeps empty comment lines and example lines as written.
- **Selection**: `--spec ID` never selects an example (it has no `@spec`); `--diff FILE` selects an
  example when it selects tests that use the example's item.

## Requirements *(mandatory)*

### Functional Requirements

**Examples that run**

- **FR-001**: `vo test` MUST run every example line in the doc comments of the program's own items
  (functions, records, variants, fields, cases) in the entry file and the files of the program it
  imports, in addition to the program's tests.
- **FR-002**: An example `EXPR is VALUE` MUST pass exactly when a test containing `expect_eq(EXPR, VALUE)`
  written in the same file would pass.
- **FR-003**: A failing example MUST be reported with the file and line of the example line, the expected
  value and the actual value, in the form a failing `expect_eq` uses, in text and in JSON.
- **FR-004**: An example that stops with a runtime error MUST be reported as a test that does, with the
  error's code and the example's line, and MUST NOT stop the other tests and examples from running. An
  example that is not of the form `EXPR is VALUE`, or whose expression or value does not check, MUST be
  an ordinary diagnostic of `vo test` at the example's line (code, span, fix where one is unambiguous),
  reported in the same pass as the program's other diagnostics.
- **FR-005**: `vo check`, `vo run` and `vo build` MUST NOT report or be failed by anything in an example
  line.
- **FR-006**: Each example MUST have a stable identifier built from its file, its item and its place
  among the item's examples; `--list` MUST list it with the kind `example`, its location and its
  effects, and `--test ID` MUST run it alone.
- **FR-007**: The summary of a run MUST count examples with the tests; the exit status MUST be the
  failing one when an example fails.
- **FR-008**: Examples of standard-library and package items MUST NOT be run by `vo test` on a program
  that uses them.

**Several examples**

- **FR-009**: Every example line of a doc comment MUST be kept, in the order written.
- **FR-010**: The doc record (`vo doc --json`, and the `doc` object of `vo query type-at --json`) MUST
  add `examples`, a list of every example in order, and MUST keep `example` as the first of them; an
  item with no example has neither field.
- **FR-011**: `vo doc NAME` and `vo doc ENTRY NAME` MUST print every example, one per line, in order.
- **FR-012**: The documentation site MUST show every example of a standard-library item.

**Paragraphs**

- **FR-013**: In a doc comment, an empty comment line MUST end a paragraph; the description lines
  between two such lines MUST be joined as today.
- **FR-014**: The doc record MUST keep `description` as the full description, its paragraphs separated by
  an empty line, and MUST add `summary`, the first paragraph; an item with no description has neither.
- **FR-015**: Where items are listed (`vo doc` with no name, a module, a package), each item's line MUST
  show the summary; where one item is shown (`vo doc NAME`, `vo doc ENTRY NAME`, `type-at`, the site's
  page of an item), the full description MUST be shown with its paragraphs kept apart.
- **FR-016**: For a doc comment with no empty comment line and at most one example, every output MUST be
  exactly today's, apart from the added fields `examples` and `summary`.

**The whole**

- **FR-017**: The JSON schema version MUST stay 1; the change only adds fields and the kind `example`.
- **FR-018**: No new comment syntax, tag or markup MUST be introduced.
- **FR-019**: The reference MUST state, within its budget, that `vo test` runs example lines, that an
  item may have several, and that an empty comment line separates paragraphs; the guide page on tests
  and the changelog MUST say the same with an example.

### Key Entities

- **Doc comment**: the comment lines directly above an item (or above its annotations). Its parts are
  description lines, empty comment lines and example lines.
- **Example**: one example line, `EXPR is VALUE`, with its file and line, its item and its place among
  the item's examples. It is shown as documentation and run as a test.
- **Description**: the description lines of a doc comment as paragraphs. Its first paragraph is the
  summary.
- **Doc record**: the record `vo doc --json` prints for an item (spec 023). It gains `examples` and
  `summary`.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: In the golden programs, every example line that states a wrong value, stops with a runtime
  error or does not check is reported by `vo test` with its own file and line; none is missed and no
  example that holds is reported.
- **SC-002**: For every item with several examples in the golden programs and the standard library,
  `vo doc`, hover and the site show the same examples in the same order, and none is dropped.
- **SC-003**: Every existing golden case of `vo doc`, `vo query type-at` and `vo test` whose doc comments
  have one paragraph and at most one example keeps its output, apart from the added fields.
- **SC-004**: A reader finding out what an item does from a list of 30 items reads one paragraph per
  item, however long the items' descriptions are.
- **SC-005**: Running 200 examples adds less than one second to `vo test` on a program.
- **SC-006**: The reference grows by at most 60 tokens and stays within its budget.

## Assumptions

- The summary is the first paragraph, not the first sentence. Javadoc takes the first sentence, which
  needs a rule for where a sentence ends ("e.g.", "1.5", "R0007 unless n is 0 to 63."), and the standard
  library's one-paragraph descriptions carry facts in their second sentence that a list must keep
  showing. A writer who wants a one-sentence summary writes one sentence and an empty comment line.
- `VALUE` is an expression, as in the standard library's examples; the example compares values, not
  printed text.
- Example problems are reported by `vo test` only. A comment can therefore never stop a program from
  being checked, run or built, and the cost is that a wrong example is found when the tests run, not
  when the file is checked.
- An example that does not check is a diagnostic, not a failed test (changed in planning, research R3):
  it gets the code, span and fix every other diagnostic has, and `vo test` runs nothing until it is
  corrected, exactly as when a `test` does not check.
- The standard library's examples keep being run by the toolchain's own suite; moving that check onto
  this feature is possible later and is not part of this spec. Every example line of a standard-library
  item is run there, not only the first.
- The IntelliJ plugin renders `examples` and the paragraphs of `description` itself; a client that does
  not know the new fields keeps working with `example` and `description`.
- The exact form of an example's identifier is decided in planning; it does not contain the line number,
  so that it stays the same when lines are added above.

## Out of Scope

- Checking that a name in backticks in a doc comment refers to something, and linking it.
- Marking an item as deprecated.
- Tags for parameters, results and errors; any markup in descriptions.
- Block comments and comments after code on a line.
- A doc comment for a file or a module of the program.
