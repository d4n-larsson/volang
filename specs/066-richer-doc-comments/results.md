# Results: Richer doc comments without new syntax

Implemented 2026-11-28 on `main`. Not committed.

## Checks run

| Check | Outcome |
|---|---|
| `make test` (golden cases, step cases, 64 scripts incl. fuzzer, catalog, reference examples, site examples, doc conformance) | passed: 1,471 golden cases, 302 step cases, 64 scripts, 0 failures |
| `tests/run.sh --stress 1` on `tests/cases/doc_examples`, `tests/cases/doc`, `tests/cases/query` | 168 passed, 0 failed |
| Build | zero warnings under the strict set |
| Reference budget (`tests/ref_examples.py`) | about 14,999 of 15,000 tokens, unchanged |
| The gate (instrumented build, other architectures) | not run: only on request |

## Speed (SC-005)

A file of 200 documented functions and one test, native x86-64 build: `vo test` takes 0.01 s with 200
example lines (201 passed) and 0.01 s without them. The difference is below the clock's resolution.

## Programs with example lines (T002)

Seven files under `tests/cases/` had example lines; `examples/` had none.

| File | Under `vo test` in a case? | Effect |
|---|---|---|
| `tests/cases/query/hover/geo.vo` | no (only `tests/spec_identity.py`, see below) | none |
| the `shared/money/*.vo` package files of `doc/package_module`, `packages/private_item`, `test_steps/coverage_std_pkg`, `build/multi` | package files: their examples are not run by a program's `vo test` | none |

No existing `vo test` expected output changed.

## Existing expected outputs that changed

All by added fields only (`summary`, `examples`), verified by comparing each old record with the new one
without those fields:

- `tests/cases/doc/`: `bytes_json`, `item_json`, `item_variant_json`, `math_json`, `module_text_json`,
  `program_item_json`, and the step cases `package_module`, `effect_sets/doc`, `packages/const_export`.
- `tests/cases/query/`: `hover_call`, `hover_case`, `hover_decl`, `hover_field`, `hover_generic`,
  `hover_record`, `hover_std`, `hover_variant`.
- `tests/cases/doc/bytes_item` (text): `std.bytes.from_base64` has two example lines and now prints both.

## What the feature found in the repository

- **34 standard-library items already had a second example line** that nothing showed or ran. They are
  now shown and run by `tests/doc_conformance.py`. One was false: `std.json.parse_json`'s second example
  gave the error text without its last words (`found the end` for `found the end of the text`). The
  comment in `std/json.vo` was corrected; the code was right.
- **The postgres package as of commit 8c8db3e** (used by `tests/migrate_056.py`) has example lines
  written with the imports of that time (`from_text(...)` for `bytes.from_text(...)`). The fixes of
  `vo check` do not reach into comments, so after migrating, `vo test` reported them (E0201, each with
  a fix). The migration check compares the tests those programs had, so it now turns example lines into
  plain comment lines before comparing. See "Known limits".

## Departures from the plan and the tasks

- **Where the example tests are made**: in `src/doc.c` (`doc_examples_add`), called at the start of a
  file's check in `src/check.c`, with the switch set in `check_program` (`src/loader.c`). The plan said
  `src/loader.c`; the doc comment walk lives in `doc.c`, and the check is the first place that knows the
  file belongs to the program being tested.
- **T008** is covered by the step case `tests/cases/doc/package_paragraphs` (a package with paragraphs
  and two examples, a program with one example: only the program's runs), not by a case in
  `doc_examples/`.
- **T017**: no example was added to `pad_left`; the standard library already has 34 items with several
  examples, which exercise the path.
- **T001**: the area in `tools/quick.sh` is the existing `docs`, extended; not a new `doc`.
- **Effect diagnostics on examples** (not foreseen): E0501/E0503 name the item `example "NAME#N"` and
  carry no fix, and W0501 is not reported for an example; the fixes would have edited the comment or the
  function's own clause.
- **`tests/catalog.py`** tries `vo test` when `check` and `run` do not produce an entry's code, and reads
  this spec's `contracts/codes.md`. **`tests/spec_identity.py`** leaves out programs with example lines,
  as it leaves out the other things the old build does not know.
- A comment line of `#` followed only by spaces also ends a paragraph.
- The list form with paragraphs is tested for a package module (`vo doc money.format`); `vo doc ENTRY`
  without a name has no list form for a program.

## Known limits

- **Names inside examples are known only to `vo test`.** `vo edit rename`, `vo query refs` and the fixes
  applied through `vo check` do not see them, so after a rename an example keeps the old name until
  `vo test` reports it (E0201; with a fix when a close name exists).
- **A function whose `uses` names an effect parameter**: its examples get no clause at all, so they may
  only call it with pure arguments.
- An example's identifier changes when examples of the same item are reordered.
