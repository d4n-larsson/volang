# Research: Checked Requirements (spec 064)

What was read: `src/check.c` (`check_annotations`, `spec_id_ok`), `src/check_expr.c` (`check_todo`),
`src/rt_call.c` (`BU_TODO`), `src/effects_record.c` (`find_up`, `rec_parse`, `rec_parse_set`,
`rec_entries`, `rec_via`, `rec_review`), `src/effects.c` (`es_missing`), `src/check_effects.c`
(`fx_build_set`), `src/query.c` (`q_specs`, the impact code), `src/testrun.c` (the `sp_*` table,
selection, `report_test`), `src/main.c` (`cmd_check`, `cmd_test`), `src/loader.c` (`check_program`),
`src/mcp.c` (the tool table), `tests/ref_examples.py`, `tests/structure_speed.py`, specs 012, 018, 031.

## R1. The layout of `vo.spec`

**Decision**: lines, as `vo.effects`. The first token of a line says what it is.

```text
# a comment line
FR-001 A note is saved and gets a new id.
    uses file.read("data/"), file.write("data/")
FR-002 Notes are listed newest first.
    pure
US1/AC1 Saving a note and listing notes shows it first.
```

- `#` first: a comment. An empty line: nothing.
- `uses` or `pure` first: the budget of the entry on the line above (at most one per entry). It is
  written with exactly four spaces in front.
- Anything else: an entry, `ID`, one space, the sentence to the end of the line. Written from column 1.
  The ID has the shape spec 012 defines; `uses` and `pure` cannot be IDs.
- The sentence is not empty, is valid UTF-8, holds no control character, and does not start or end
  with a space.
- Limits: a line is at most 1,024 bytes, the file at most 1 MiB (its size is read before its text).

Spacing other than the above is an error with a fix (the line as it must be written) whenever the line
reads correctly once its spacing is put right; that one rule covers a tab, a wrong indent, two spaces
after the ID, a trailing space and a carriage return.

**Rationale**: the same reading loop as `rec_parse`; one way to write each entry (Principle I); the
kind of a line comes from its first token, so the indent carries no meaning, it is only the one
spelling. A reviewer's diff shows one changed line per changed requirement.

**Alternatives**: budget on the entry's line (the sentence is free text, so nothing can end it
safely); a keyed format (TOML, JSON): more syntax and a second parser for no content the spec asks
for; declarations in `.vo` files: rejected in the spec's Assumptions.

## R2. Reading a budget

**Found**: `rec_parse_set` reads the notation of `vo.effects`: string scopes only, no constants, no
named effect sets, and it answers only "malformed". `fx_build_set` builds the set of a parsed `uses`
clause in the current scope, with constants (spec 031), effect sets (spec 030) and E0506/E0509 at the
exact scope or name.

**Decision**: a budget line is read by the language's own code: the lexer is given the byte range of
that line in the registered `vo.spec` file, `parse_uses` parses it, and `fx_build_set` builds the set
when the entry file's top-level scope is current (at the end of checking the entry file, which is
checked last). So a budget is exactly what the same text would be after a function's `)` in the entry
file: its constants, its effect sets, its imports; and a bad scope or an unknown effect is the
existing E0506 or E0509 at its column in `vo.spec`. An effect parameter (`uses E`) has no meaning in
a budget and is E0123. `pure` is the empty set.

**Outcome**: confirmed. `lex` became `lex_range(file, first, len)` with `lex(file)` calling it (8 changed
lines), and `parse_uses_only` in `src/parse.c` (20 lines) parses a `uses` clause from such tokens and
restores the parser's state. Lexing and parsing a budget are muted and a failure is one E0123; building
the set reports E0506, E0509 and E0201 (an unknown constant) at their columns in `vo.spec`. An effect
parameter cannot be in scope at the top level, so `uses E` is E0509 there, not E0123. The fallback was
not needed.

**To confirm in the first task**: that the lexer can be started on a range (today `lex(file)` takes a
whole file). If that costs more than about 30 lines, fall back to `rec_parse_set` extended with
names of the entry file's top-level `str` constants; malformed budgets are then all E0123.

**Alternatives**: a budget parser of its own: a second definition of scope syntax, which then drifts.

## R3. When `vo.spec` is read and what it changes

**Decision**: `check_program` looks for `vo.spec` with `find_up` (as `vo.effects`: the entry's
directory and up) before any file is checked. Its lines are read in one pass (E0123, E0124). From
then on:

- `check_annotations` and `check_todo` look each ID up; a miss is E0125. Files of the standard
  library and of packages are not matched (the test `q_specs` uses: `f->std || pkg_relpath(path)`).
- Budgets are built at the end of the entry file's check (R2).
- The budget comparison (R6) runs where `rec_review` runs, for a program that checks clean: `vo check`
  and `vo build`, and the status command.

So unknown IDs and a malformed file stop every command that checks, as any check error does; a budget
breach stops `check`, `build` and `spec status`, as E0504 does for the effects record. With no
`vo.spec`, none of this code runs (FR-004).

Lookup: the IDs sorted once, binary search. Closest ID: `levenshtein` over all IDs, only when an ID is
unknown; a fix when the smallest distance is at most 2 and exactly one ID has it (the rule E0116
uses).

**Changed in the implementation**: the fix is offered only when that one closest ID also has the same
digits as the unknown one. With numbered IDs, `FR-003` is within two edits of `FR-001`, but it is
another requirement and not a typo; a mechanical fix there would link a test to the wrong requirement
and turn a check error into a silent mistake. `FR_001`, `FR001` and `Fr-001` still get their fix.

## R4. `@spec` on functions

**Decision**: `check_annotations` accepts a `fn` target for `@spec`; E0117's message becomes "`@spec`
goes on a `fn`, `test` or `prop`, on the line right above it." Nothing is stored on the function: the
annotation is the item before it, as for tests. One helper returns the `@spec` IDs above an item; the
new code uses it (the three existing loops in `testrun.c` and `query.c` are left alone, except
`q_specs`, which is rewritten on the links of R5).

`vo fmt` already prints annotations above a `fn` (`@allow`); a golden case fixes it for `@spec`.

## R5. Holes with IDs, and the links

**Decision**: `todo("FR-001", "append the note")`: with two arguments the first is the ID, a string
literal of the ID shape (else E0118), the second the description. One argument is today's hole,
unchanged. No other form.

- W0601: "Hole for `FR-001`: `"append the note"` needs a value of type `int`.", and `"spec":"FR-001"`
  in the diagnostic record.
- R0011: "Hole reached (FR-001): append the note.", and `"spec":"FR-001"` in the runtime error record.
- `check_todo` appends every hole of the program's own files to one list: the call, the ID or none,
  the expected type's name, the enclosing item.

The links of a program are then one table, built once after the check by a pass over the items of
its own files: per defined ID, the functions and tests whose `@spec` names it and the holes that name
it; plus the holes with no ID. `vo query specs`, the status command, the budget comparison and impact
all read this table.

**Alternatives**: the ID second (`todo("desc", "FR-001")`): a one-argument hole and the first
argument of a two-argument hole would then mean the same, which reads better, but the spec's sketch
and W0601's "Hole for FR-001" both lead with the ID, and the ID is what tools select on. A new
builtin (`todo_for`): a second name for one thing.

## R6. The budget comparison

**Found**: `rec_entries(files)` gives every function of the program with its effect set and item;
`es_missing(d, r)` is the part of `r` that `d` does not cover, by the rule that decides whether a
callee fits its caller; `rec_via(diag, 0, entry, old_set)` adds a related note for each call that
brings in effects beyond `old_set` (E0504's notes).

**Decision**: for each function entry whose item has `@spec` IDs with budgets:
`outside = es_missing(budget, set without its effect parameters)`; when not empty, E0514 at the
function's name: "`charge` is outside the budget of FR-010 (`uses net("api.stripe.com")`): it also
uses file.write("log/")." with `rec_via(d, 0, entry, budget)` for the calls. One diagnostic per
function and requirement, so two budgets broken are two errors (FR-012). Tests and properties are
skipped. No fix: widening the budget and removing the effect are both possible.

A function with a hole is compared too, on what it declares.

## R7. The status command

**Decision**: `vo spec status ENTRY [ID]` is `vo test` on one entry with a fixed selection and another
reporter:

- it checks as `vo test` does, then runs the budget comparison; any error: the diagnostics, exit 65,
  nothing runs;
- it selects the tests and properties, in the files `vo test ENTRY` would run, whose `@spec` names a
  shown requirement; each runs once;
- `report_test` hands each result to the status table instead of printing; captured output is dropped;
- the run options of `vo test` apply (`--timeout`, `--seed`, `--clock-ms`, `--max-memory`,
  `--ca-file`, `--record`/`--replay`); the selecting and reporting ones (`--filter`, `--test`,
  `--spec`, `--diff`, `--list`, `--coverage`, `--mutate`) are refused as today's options are for a
  command they do not belong to.

States and roll-up: see data-model.md. Exit 0 when every shown requirement is proven (also for none),
else the exit status of a failing test run. No `vo.spec`: T0015, with the exit status of a missing
input file.

**Rationale**: no second test runner; fixed clock, seed, grants and recordings are the ones the tests
were written under.

**Alternatives**: `vo test --status`: the user's description names `vo spec status`, and the command
takes an ID where `vo test` takes paths. Reading a saved `vo test --json` report instead of running:
a status that can be stale is the thing this spec removes.

## R8. `vo query specs` and `vo impact`

**Decision, query**: one line per link, as today's test lines, in the order requirement, functions,
holes, tests: `ID  LOC kind text` with kind `requirement` (the sentence, at its line of `vo.spec`),
`fn`, `hole`, `test`, `prop`. With a `vo.spec` every defined ID has at least its `requirement` line,
and IDs come in the order of the file; without one, IDs are sorted as today. The JSON `spec` record
gains `sentence`, `functions` and `holes` (present when not empty). A program with no `vo.spec`, no
annotated function and no hole with an ID prints what it prints today.

**Decision, impact**: only for a program with a `vo.spec` (see the note below). After the callers are
found, each defined ID named by an entry in the impact list is added once with the role
`requirement`, `via` the first such entry. The diff's lines in `vo.spec` (today reported as an
ignored file) are matched against each requirement's lines (entry and budget) with the same counting
as for items; a requirement so changed is added with no `via`, and the functions and tests that name
it join the list as `affected` / tests `via` the ID. The text summary and the JSON summary gain a
requirements count only when it is not 0.

**Note (a narrowing of FR-013)**: a program that has `@spec` on tests but no `vo.spec` gets today's
impact output. FR-004 and SC-006 require byte-identical output without a `vo.spec`, and FR-003 makes
"requirement" mean a defined ID. FR-013's wording alone would also allow listing bare IDs.

## R9. Codes

**Decision**: four diagnostic codes and one toolchain code; see contracts/codes.md. Malformed lines
share one code (E0123) with a message per mistake, as E0510 does for `vo.effects`; a repeated ID has
its own (E0124) because it carries a related note at the first definition. E0118 also covers a hole's
ID. E0117 keeps its meaning with a wider set of targets. No code is reused.

## R10. Documentation and the token budget

**Found**: `docs/reference.md` measures 14,998 of 15,000 (words × 1.3, `tests/ref_examples.py`). The
`@spec` paragraph (line 1093) and the Holes section already exist.

**Decision**: the `@spec` paragraph becomes a short "Requirements" section: the file, the three
links, the status command, budgets, one example with its status output. The added text is at most
350 tokens and is paid for by cuts of the same size elsewhere in the reference, listed in the change
(as spec 063 did); `tests/ref_examples.py` enforces the total. Also: `docs/errors.md` (five entries,
each with a broken and a fixed example), the command lists in `main.c` usage and `mcp.c` (a `spec`
tool), one guide page under `site/docs/guide/`, `CHANGELOG.md`, and spec 012's sentence that the
toolchain reads no requirement documents wherever the docs repeat it.

## R11. Speed (FR-016)

**Decision**: `tests/spec_speed.py`, built as `tests/structure_speed.py` is and with its limit: a
generated program with 1,000 requirements, 1,000 annotated functions (a tenth with budgets) and
1,000 annotated tests checks at most 10% slower than the same program with `vo.spec` moved away and
the IDs' checks therefore off. In `make gate`, not `make test`.

## R12. Evaluation (SC-003, SC-004, SC-005)

- SC-005: `examples/notes-api` gets a `vo.spec` with a budgeted requirement; a golden case holds the
  breaking change and its E0514.
- SC-003: three isolated agent runs (no tools, empty directory, no user settings) given the reference
  and ten requirements in prose. They cost tokens: run only when the user says so.
- SC-004: one voledger feature built with `vo.spec`; the agent's problem report is the result.
