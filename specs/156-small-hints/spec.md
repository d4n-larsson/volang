# Feature Specification: four small things in an agent's way

**Created**: 2027-01-01

**Status**: Implemented (2027-01-01), see [results.md](results.md)

**Input**: the notes of the agent that built vodling (an organism grown from one cell) with vo 0.47.0, points 1, 6, 8 and 10. Each cost it
a search or a workaround; none needs a new concept.

## Decisions

- **D1. A requirement says which one holds it back.** A parent takes the least advanced state of itself and its children (spec 064).
  `tick` with a passing test was `unproven` because of `tick/speed`, and nothing said so. The rule stays; the report names the
  requirement the state comes from.
- **D2. `expect(false)` is no W0603.** The warning is there for a check that cannot fail. `expect(false)` cannot pass: it marks the
  branch that must not be reached, such as `case err(_)` of a result that should be `ok`, and a test that reaches it fails. No
  `expect_ok` builtin: it would be a second way to write this.
- **D3. `_` is a parameter of an anonymous function.** Spec 059 kept it out "as today", without a reason of its own. It is the
  discard name everywhere else a name is bound and not wanted, and `map_err(r, fn(_) => "...")` is what agents write. This
  replaces that line of spec 059.
- **D4. Not of a named function.** There the name is the documentation that callers and `vo doc` read.
- **D5. The reference says how `embed_dir` wants its endings**: `"html"`, without the dot.

## Requirements

- **FR-001**: in `vo spec status`, a requirement whose state is not its own gets a line `    held back by ID`, with ` and N more` when
  several are in that state. ID is the first in the file's order, and it is where the state comes from: a requirement
  between the two is not named. In JSON the record has `held_back_by`, all of them, only when there are any. A `proven` requirement has neither.
- **FR-002**: `expect(false)` gives no W0603. `expect(true)`, `expect(not true)` and the other fixed checks do, as before.
- **FR-003**: `_` may stand for any number of an anonymous function's parameters. It names nothing: two of them, and one inside
  another, do not clash. The parameter has the type and the place it would have with a name. A runtime error's locals leave it
  out; a trace shows its value as `_`.
- **FR-004**: `_` as a parameter of a named function is E0110, as before.
- **FR-005**: the reference and the site say all of this, and the reference stays within its budget.

## Success Criteria

- **SC-001**: vo's own tests pass, and the programs at hand check as before.
