# Data Model: Checked Requirements (spec 064)

Nothing here exists at run time except the ID a hole reports in R0011.

## Requirement

One per entry of `vo.spec` (format: [contracts/vo-spec.md](contracts/vo-spec.md)).

| Field | Meaning | Rules |
|---|---|---|
| `id` | the ID | shape of spec 012 (`PART(/PART)*`, parts of letters, digits, `-`, `_`); not `uses`, not `pure`; defined once (E0124) |
| `sentence` | the text after the ID | not empty, one line, valid UTF-8, no control character |
| `at` | its line in `vo.spec` | where E0124 and the `requirement` lines of reports point |
| `budget` | none, or an effect set | `pure` (the empty set) or what the same `uses` text gives in the entry file; no effect parameters |
| `parent` | the defined ID that this one extends by `/` parts | the longest such ID; an undefined prefix is skipped (`US1/AC1` with no `US1` has no parent) |

IDs are opaque: `FR`, `SC`, `US` mean nothing to the toolchain (FR-003).

## Link

| Kind | Written as | Means | Counts for |
|---|---|---|---|
| code | `@spec("ID", ...)` above a `fn` | the function is part of the requirement's code | budget, `functions`, effects used, impact |
| proof | `@spec("ID", ...)` above a `test` or `prop` | the test proves it | failing, unproven, proven; impact |
| hole | `todo("ID", "what")` | part of it is not written | open |

Only links in the program's own files count (not the standard library, not packages). A hole's ID and
the `@spec` of the function around it are independent. A link to an ID that `vo.spec` does not define
is E0125; with no `vo.spec` IDs are checked by shape only.

## Hole

| Field | Meaning |
|---|---|
| `at` | the `todo` call |
| `id` | the requirement it names, or none |
| `description` | its text |
| `expected` | the type its place needs (W0601's) |
| `function` | the name of the function or test around it |

## State

Derived, never written. A requirement's **own** state, first match:

1. **open**: a hole names it;
2. **failing**: a test or property that names it did not pass (fail, error or timeout);
3. **unproven**: no test or property names it;
4. **proven**.

A requirement that has children and that no hole, test or property names directly has no own state.
Its **state** is the least advanced, in the order open, failing, unproven, proven, of its own state
(when it has one) and its children's states. A requirement named only by functions is unproven.

Transitions happen only by editing the program or `vo.spec`:

```text
open --fill the last hole--> unproven --add a test--> failing or proven
failing --fix the test or the code--> proven
any --add a hole naming it--> open
```

## Budget check

For a function `f` annotated with requirement `r` that has a budget: every effect of `f`, its effect
parameters left out, must be covered by `r.budget` by the rule that decides whether a callee fits its
caller's declaration (a scoped effect covers the same or a narrower scope; an effect without a scope
covers every scope). Otherwise E0514 at `f`, once per requirement. Tests and properties are not
checked.

## Status report

Per shown requirement: `id`, `sentence`, `state`, `holes`, `tests` (identifier, kind, result),
`functions`, `budget`, `effects` (the union of its functions' effects). Then a summary: the number of
requirements in each state and the number of holes that name no requirement. Shown: all, in the order
of `vo.spec`; or, with an ID, that requirement and its descendants.
