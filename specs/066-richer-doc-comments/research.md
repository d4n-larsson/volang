# Research: Richer doc comments without new syntax

Read for this: `src/doc.c` (`doc_comments`, `doc_item_fields`, `doc_print_item`, the hover records),
`src/testrun.c` (`test_id`, `list_entry`, `run_file_tests`, `report_test`), `src/parse.c` (`test`,
`parse_members`, `parse_uses_only`), `src/check.c` (`check_tests_unique`), `src/check_structure.c`
(`rule_test_placement`), `tools/site.py`, `tests/doc_conformance.py`, `tests/ref_examples.py`, and the
441 example lines of `std/`.

## R1. An example becomes a `test` node

**Decision**: under `vo test`, after a program file is parsed, each example line of an item's doc
comment is turned into an `N_TEST` node with the flag `NF_EXAMPLE`, whose body is the one statement
`expect_eq(EXPR, VALUE);`. The nodes are appended to the end of the file's item list. Everything after
that is the existing path for tests: the checker, the compiler, `run_one_test`, `report_test`, selection,
`--diff`, coverage and `--mutate`.

**Rationale**: FR-002 defines an example by `expect_eq`, so making it one is the definition carried out.
No second runner, no second report. Appending at the end keeps every walk that relies on a comment
standing right before its item (`doc_comments`, `sp_of`, `doc_block`, `vo fmt`) as it is; an appended
node's line is the comment's, which is never the line after the file's last item, so those walks stop
at once.

**Alternatives considered**: a separate pass in `testrun.c` that evaluates example text at run time
(needs its own check, compile and report: three copies of existing code); writing a temporary program
per example as `tests/doc_conformance.py` does (a process per example, and it cannot name items that are
not exported, FR US1/AC6).

## R2. Parsing the example line

**Decision**: `lex_range(file, start + 6, len)` over the comment's own bytes, then a new
`parse_example_only(file, toks)` beside `parse_uses_only` (spec 064), which saves and restores the
parser's state the same way: `parse_expr`, an identifier token spelled `is`, `parse_expr`, end of
tokens. `is` is not a token of the language, so the first `parse_expr` stops in front of it.

**Rationale**: the tokens keep their positions in the file, so every node of the example, and with
them every diagnostic and the failing `expect_eq`'s location, points into the comment line with no
mapping. All 441 standard-library examples have this form and a literal expression as `VALUE`.

**Alternatives considered**: splitting the text at the last ` is ` and parsing two strings (wrong for a
string literal containing ` is `, and positions would need translating).

## R3. An example that does not check is a diagnostic

**Decision**: a line that is not `EXPR is VALUE` is a new diagnostic, **E0605 `example_form`** (the
next free E06xx, confirmed in T009), at
the comment's text. Lex, parse, name and type errors inside the example are the ordinary codes at their
ordinary spans. They are reported by `vo test` only, in the same pass as the program's other
diagnostics, and nothing runs, as when a `test` does not check. The spec's FR-004, US1/AC4 and
Assumptions were changed to say this.

**Rationale**: the spec's first draft made such an example a *failed test* so that the others still
run. That needs the checker to check one item with its diagnostics set aside and turned into a test
result: new machinery, and a second form in which a type error reaches an agent, without the fix a
diagnostic carries (Principle II). A `test` with an unknown name already stops `vo test` with a
diagnostic; an example is a test, so it does the same.

**Alternatives considered**: the first draft (above); checking examples in `vo check` too (a comment
would then stop `vo run` and `vo build`, and existing programs with indented comment lines would stop
building).

## R4. Only under `vo test`, only the program's own files

**Decision**: the nodes are made when the program is checked for `vo test` (`check_program` mode 2,
not `vo spec status`), at the start of each file's check, and the file belongs to the program: not
for the embedded standard library and not for package files, by the predicate spec 061's last change
uses to keep packages' tests out of `vo test`.

**Rationale**: FR-005 and FR-008. It also keeps 441 standard-library examples from being parsed and
checked on every `vo test`. `vo test --list` is `CMD_TEST`, so it lists them; `vo spec status` is not
and needs none (an example has no `@spec`). The language server and `vo query` never see the nodes.

## R5. Which items, and the effects of an example

**Decision**: examples are taken from the doc comments of `fn`, `record` and `variant` items and of the
fields and cases inside them (the comment nodes `parse_members` keeps in the member list). Not from the
comment above a `test` or `prop`. An example of a function gets that function's `uses` clause (the
same node); every other example has none.

**Rationale**: calling the documented function needs exactly its declared effects, so nothing has to be
inferred and `--list` prints what the function's header says. An example that needs more is E05xx at
its line, which is right: it is doing something other than showing its item.

**Settled in T010**: a clause that names an effect parameter cannot be a test's (the parameter is not in
scope there), so the examples of a function with an effect parameter get no clause; they can call it
with pure arguments (`tests/cases/doc_examples/effect_param`). E0501 and E0503 on an example name it
`example "NAME#N"` and have no fix, and W0501 is not reported for one: both fixes would edit the
function's clause or the comment.

## R6. Identifiers

**Decision**: the node's name is `ITEM#N`, with `N` counted from 1 among the item's examples, and
`RECORD.FIELD#N` or `VARIANT.CASE#N` for members; the identifier is therefore `FILE::ITEM#N`
(`geo.vo::dist2#2`). `--list` prints the kind `example` (`"test_kind":"example"`) and, as the entry's
documentation, the example's text.

**Rationale**: `test_id` and `--test` work unchanged; the identifier survives edits above the item and
changes only when examples of the same item are reordered. A user's `test "dist2#1"` in the same file
would be E0202 at the example line through `check_tests_unique`; that is correct and will not happen
in practice.

**Alternatives considered**: the line number (changes with every edit above); the example's text (long,
and needs quoting on a command line).

## R7. Rules that must not see examples as written tests

**Decision**: `rule_test_placement` (W0705) skips `NF_EXAMPLE`; so does anything in `vo fmt` and the
structure rules that counts or prints tests. Under `CMD_TEST` neither `fmt` nor the language server
runs, so the only real case is W0705 (an example calls functions of another file only when it documents
a record made elsewhere).

## R8. Several examples through the existing interface

**Decision**: `doc_comments` keeps its `Str *out[2]`. `out[1]` becomes every example line joined by a
newline (an example cannot contain one). `doc_item_fields` writes `example` (the first line) and
`examples` (the lines as a list); `doc_print_item` prints one `    example: ` line each.

**Rationale**: the four callers of `doc_comments` do not change. The same record reaches `vo doc`,
`type-at` and, through `vo doc --json`, `tools/site.py`, which changes one line to read `examples`.

## R9. Paragraphs

**Decision**: in `doc_comments`, a comment line with no text adds a paragraph break (`\n\n`) once, if
the description so far is not empty and does not already end with one; a trailing break is removed.
Other lines are joined with a space, as today. `description` is that text. `summary` is the text up to
the first break. `doc_print_item` prints the summary when it lists (`full` is 0) and every paragraph,
indented, with an empty line between, when it shows one item; `type-at` without `--json` prints the
paragraphs the same way.

**Rationale**: today an empty comment line gives two spaces in the description, which no golden case
or standard-library comment has (no `std/` file has a `#` line alone inside a doc comment), so FR-016
holds. A test's documentation (`doc_block`, spec 018) keeps its own rule: lines joined by newlines.

**Alternatives considered**: the first sentence as the summary (see the spec's Assumptions).

## R10. The reference budget

**Fact**: `tests/ref_examples.py` counts about 14,999 of 15,000 tokens. Nothing can be added without a
cut.

**Decision**: the sentence in the section on queries that states the convention is rewritten to carry
the three facts (examples are run by `vo test`; there may be several; a `#` line alone separates
paragraphs), about 20 tokens more, and the same number is cut elsewhere in the reference; the cut is
named in the change. The guide page on tests and the changelog carry the worked example.

## R11. Existing programs and golden cases

**Fact**: golden cases under `vo test` whose programs have example lines get more tests in their
counts, and a false example in them now fails.

**Decision**: before the implementation, list the `tests/cases/` programs and `examples/` programs with
example lines (`grep -rl '^ *#     '`); after it, each changed expected output is reviewed as a
change of count only, and any false example found is corrected in the program, not in the expected
output. The changelog names the change in behaviour.

## R12. The standard library's own examples

**Decision**: `tests/doc_conformance.py` reads `examples` instead of `example` and runs each. Nothing
else changes there.

**Rationale**: FR-012 and the spec's assumption: once an item may have several examples, each one shown
must be one that was run.

## R13. Speed

**Decision**: no new mechanism. An example is a test with a one-statement body; `run_one_test` starts
each with an empty heap. SC-005 (200 examples under one second) is measured once in the quickstart on
the native build and not added to the gate.
