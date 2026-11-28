# Research: Queries and edits see the names in examples

Read for this: `q_load`, `q_note`, `q_ref`, `q_expr_at` and the impact list in `src/query.c`; `cmd_edit`,
`ed_rename`, `ed_add_field`, `ed_recheck`, `ed_check_refs` in `src/edit.c`; `diag_add` in `src/diag.c`;
`doc_examples_add` in `src/doc.c` and its switch in `check_program` (`src/loader.c`); the request table
of `src/lsp.c`. Tried on a copy of `tests/cases/doc/rich.vo`: `refs` 2 of 5 references, `rename` 2 of 5
places, `add-field` none of the 6 literals in examples, `type-at` in an example T0004.

## R1. One mechanism: the checker reads the examples while the reference log is on

**Fact**: every command of this spec gets its answer from one place. `q_load` checks the program with
`q_collect` on; the checker logs every resolved name (`q_log`, with the item it is in) and every
checked expression (`q_exprs`). `refs` and `callers` print log entries, `rename` edits their spans,
`add-field` edits the logged literals of the record, `type-at` finds the innermost logged expression,
`impact` walks the log's items, and the language server runs these same commands through `vo_main`.

**Decision**: when a program is checked with the reference log on and not for `vo test`,
`doc_examples_add` (spec 066) appends the example tests as it does for `vo test`, in a *quiet* mode
(`ex_on == 2`). The checker then logs the names and expressions inside example lines like any others,
with the example's test node as their item. No command gets code of its own.

**Rationale**: an example's nodes are positioned in the comment (spec 066 R2), so a logged reference
already has the right span to print and to edit. The only new work is keeping the examples from being
*heard* (R2) and removing those that do not check (R3).

**Alternatives considered**: a separate walk over comments in each command (five copies of name
resolution); always appending examples, also under `vo check` (breaks spec 066 FR-005 and FR-003 here).

## R2. Quiet: diagnostics inside an example line are dropped where they are made

**Decision**: in quiet mode each example line's span (file, start, end) is registered before it is
lexed. `diag_add` drops a diagnostic whose position lies in a registered span: it returns the record
unlisted, as it does under `diag_mute`, so callers can still hang fixes and notes on it, and neither
`diag_errors` nor `diag_warnings` moves. A dropped *error* marks the span unread; a dropped warning
does not.

**Rationale**: an example's diagnostics come from four places at different times: the lexer, the
example parser (E0605), the checker when the test is checked, and the effect report at the end of the
file (E0501). All of them go through `diag_add` with a position inside the line (the effect report
uses the test's own start). One test at the door covers them all, and `vo check`, where nothing is
registered, runs the same instructions as before plus one comparison with zero.

**Verified**: no diagnostic caused by an example was found outside its line. `tests/example_quiet.py`
holds it: on every program with example lines under `tests/cases/doc_examples`, `tests/cases/doc` and
`tests/cases/query/examples`, each diagnostic that `vo test --json` reports and `vo check --json` does
not must be in an example line, and `vo check` must report nothing in one (FR-002, FR-003). Queries
print no diagnostics, so the comparison is made where the examples' diagnostics are visible.

## R3. Unread examples are removed after the check

**Decision**: at the end of `check_program` in quiet mode, for every span marked unread: the log
entries and logged expressions inside the span are removed, and the example's test node is removed
from its file's items. The unread spans are kept in a list for R6. For a read example, the call of
`expect_eq` that stands for the whole line, and its name, are removed from the log too: nobody wrote
them, and with them `type-at` on the word `is` answered `expect_eq`.

**Rationale**: a line that failed half-way has logged the names it resolved before failing. Leaving
them would make `rename` change part of a line it could not check. Removing by span needs no
knowledge of how far the check got. After this, an unread example does not exist for any command, which
is FR-002.

## R4. When examples are read

**Decision**: `ex_on` is 1 (loud, spec 066) when the program is checked for `vo test`; 2 (quiet) when it
is checked with `q_collect` on otherwise; 0 otherwise. That makes it quiet for `vo query` (all four
queries), `vo impact`, `vo edit` (both of its checks), `vo doc ENTRY NAME` and the language server's
query and edit requests; loud for `vo test`, also with `--diff`; off for `vo check`, `vo run`,
`vo build`, `vo fmt` and the language server's diagnostics, which run `check`.

**Rationale**: `q_collect` is exactly "this run answers questions about names". `vo doc ENTRY NAME`
goes through `q_load` and gets the examples too, which changes nothing it prints. The files are the
program's own, by spec 066's test (FR-004).

## R5. A use in an example is told apart by `in`

**Decision**: nothing is added to the `ref` record. `q_ref` prints the item a reference is in with
`fx_item_name`, which since spec 066 gives `example "dist2#1"` for an example's test node; text reads
`call in example "dist2#1"`, JSON `"in":"example \"dist2#1\""`. `vo impact` names an affected example
the same way, with the role `test`. The spec's FR-006 was changed from "an added field" to this.

**Rationale**: a use in a test is already told apart by `in` (`test "name"`), not by a field; a second
way for examples would be a second spelling of one fact.

## R6. The note for an unread line is a warning: W0604

**Decision**: a new catalog code, **W0604 `example_not_read`** (the next free W06xx): "This example was
not read: it does not check, so the edit could not reach it. `vo test` reports why." `vo edit` adds one
for each unread span of its second check (the edited text) in a file of the program, after the checks
and before it prints, and emits its warnings before the change lines; the summary's `warnings` counts
them. Queries do not report it (spec, Assumptions). Exit status unchanged.

**Rationale**: Principle II asks for a code, a span and a message on everything the toolchain reports;
a warning record is the form that already has them and that every client already parses. The second
check's spans are positions in the text as it will be written, which is where the caller will look.

**Verified**: `cmd_edit` printed no warnings before; W0604 is written by itself, in the coordinates of
the change lines (the text before the edit). The language server's rename ignores the record. `tests/catalog.py` cannot produce the code from a
short program (it needs `vo edit`), so W0604 joins `NO_SHORT_EXAMPLE` with its golden case named.

## R7. Edits verify themselves as before

**Fact**: after computing its changes `vo edit` checks the edited text again and refuses when new errors
appear or, for a rename, when the target's references are not exactly the renamed places
(`ed_check_refs`).

**Decision**: nothing changes there. Both checks read examples quietly, so the references in examples
are among the renamed places in the first check and among the target's references in the second. An
edit that made an example unread would make the two differ and is refused, with today's message.

## R8. `type-at`, `impact` and the language server need no code

**Decision**: none. Golden cases only.

- `type-at`: `q_expr_at` finds the innermost logged expression at an offset; with R1 the expressions
  of an example are logged. Verified: nothing before it rejects an offset inside a comment.
- `impact`: the examples are items of kind test in the log; a diff line inside an example line must
  map to the example's node, which stands at the end of its file's items, out of position order.
  Verified: the mapping does not assume order. An edited example line was reported as `added`
  (every line of a one-line item is new); it is `changed` now, by the rule constants have.
- The language server: hover, definition, references and rename run `query type-at`, `query refs` and
  `edit rename --dry-run` through `vo_main`; `tests/lsp.py` gets requests at positions in example lines.

## R9. The reference

**Fact**: about 14,999 of 15,000 tokens (11,538 words; one more word still fits). The section on
queries says "strings, comments and other same-named things never match", which is no longer true of
example lines.

**Decision**: the sentence is reworded within its own length to say that the text of comments never
matches and example lines do. No other reference change; the site's pages for `query`, `edit` and
`impact` and the changelog describe the rest.

## R10. Cost when nothing asks

**Decision**: no measurement task beyond SC-004's. Under `vo check` `ex_on` is 0: no example is lexed,
and `diag_add` tests one global. Under a query, 200 examples add 200 one-statement tests to the check
(spec 066 measured the same under `vo test`: below 10 ms).
