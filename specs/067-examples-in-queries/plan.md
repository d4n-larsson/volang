# Implementation Plan: Queries and edits see the names in examples

**Branch**: `067-examples-in-queries` (work on `main`, as for specs 001–066) | **Date**: 2026-11-28 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/067-examples-in-queries/spec.md`

## Summary

Every command of the spec answers from the checker's reference log. So the plan is one switch: when a
program is checked with the log on, spec 066's example tests are appended as they are for `vo test`,
*quietly*. The checker logs the names and expressions inside example lines, positioned in the comment,
and `refs`, `callers`, `rename`, `add-field`, `type-at`, `impact` and the language server see them
with no code of their own (R1, R8).

Three things make it quiet and safe:

- diagnostics positioned in an example line are dropped in `diag_add` (R2);
- an example that produced an error is removed from the log and from the items after the check (R3);
- `vo edit` reports each removed line as a warning, W0604 (R6).

| Part | File | What |
|---|---|---|
| Mode | `src/loader.c` | `ex_on`: 1 for `vo test`, 2 when `q_collect` is on otherwise; settle at the end of `check_program` (about 6 lines) |
| Spans, settle | `src/doc.c` | register each example line's span in quiet mode; `doc_examples_settle`: remove unread examples from the log, the logged expressions and the items; the unread list (about 50 lines) |
| Quiet | `src/diag.c` | `diag_add` drops a diagnostic inside a registered span and marks it on an error (about 8 lines) |
| Note | `src/edit.c` | W0604 per unread line of the second check; warnings emitted before the change lines (about 15 lines) |
| Catalog | `docs/errors.md`, `tests/catalog.py` | W0604; in `NO_SHORT_EXAMPLE` |
| Docs | `docs/reference.md` (one sentence reworded, no growth: R9), `site/docs/tools/query.md`, `site/docs/tools/edit.md`, `site/docs/tools/impact.md`, `CHANGELOG.md` | |
| Tests | `tests/cases/query/`, `tests/cases/edit/`, `tests/lsp.py`, new `tests/example_quiet.py` (R2's corpus check, about 40 lines) | golden cases first |

## Technical Context

**Language/Version**: C (C11, freestanding, no libc); one new Python developer script and a few lines
in `tests/lsp.py` and `tests/catalog.py`.

**Primary Dependencies**: none new. Builds on spec 066 (`doc_examples_add`, `parse_example_only`).

**Storage**: none.

**Testing**: golden cases written first and seen to fail: `refs` and `callers` (text, JSON) with uses in
examples of functions, records, fields, variants, cases and constants; `rename` and `add-field` with
and without `--dry-run`, each followed by `vo test` on the result (step cases); an unread example in
each (skipped, W0604 for edits, nothing for queries); `type-at` inside read and unread lines; `impact`
beside `vo test --diff --list`; a refused rename. `tests/lsp.py`: hover, definition, references, rename
at a position in an example. `tests/example_quiet.py`: `vo check --json` equals the diagnostics of a
query run on every program with examples. `make quick AREA=query` between edits, `make test` once; the
gate only when asked.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64.

**Project Type**: compiler toolchain.

**Performance Goals**: `type-at` on a 2,000-line program with 200 examples under 100 ms (SC-005);
`vo check` unchanged (SC-004).

**Constraints**: byte-identical output for programs without example lines; schema version 1; reference
does not grow (about 14,999 of 15,000 tokens); `vo check`, `vo run`, `vo build`, `vo fmt` never read
examples.

**Scale/Scope**: about 80 lines of C, about 25 golden and step cases, one warning code.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | No command, option or syntax. An agent's rename now leaves the tests as it found them; nothing new to learn. | Pass |
| II. Machine-readable feedback | References in examples are `ref` records with the existing fields; what they are in is said by `in`, as for tests. The one new report, an example an edit could not read, is a warning with a code (W0604), span and message. Schema version 1: no field removed, renamed or added. Diagnostics of examples are dropped only where the command is not the one that reports them; `vo test` reports them all (spec 066). | Pass |
| III. Determinism | The log's order is the checker's; examples are checked after their file's other items, in file order. No run-time change. | Pass |
| IV. Test-first | Golden and step cases per story before its code; W0604 has a case; the reference's sentence is covered by `ref_examples.py`; the corpus check of R2 holds FR-002 and FR-003. | Pass |
| V. Single source of truth, minimal surface | One mechanism for seven consumers; about 80 lines; no new source file. Reference reworded within its length; catalog and contract change with the code. Left out: fixes of `vo check` inside examples, names in description text, examples in packages. | Pass |
| VI. Backend network services | Write: an agent refactoring a service with `vo edit` no longer breaks the documentation of the handlers it renames. Review: `refs` shows a reviewer every place a name is used that `vo test` runs. | Pass |
| Vendored code, assembly | None touched. | Pass |

Re-checked after Phase 1: unchanged. Spec 066 FR-005 is kept by construction: outside `vo test` and
the log-collecting commands, examples are not read at all.

## Project Structure

### Documentation (this feature)

```text
specs/067-examples-in-queries/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/
│   └── cli.md
├── checklists/
│   └── requirements.md
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
src/
├── loader.c             # the reading mode; settle after the check
├── doc.c                # example spans, settle, the unread list
├── diag.c               # quiet: drop diagnostics inside an example span
├── edit.c               # W0604, warnings before the change lines
└── vo.h                 # prototypes
docs/
├── reference.md         # one sentence reworded
└── errors.md            # W0604
tests/
├── example_quiet.py     # new: check and query runs report the same diagnostics
├── lsp.py               # requests at positions in example lines
├── catalog.py           # W0604 has no short example
└── cases/
    ├── query/           # refs, callers, type-at, impact with examples
    └── edit/            # rename, add-field with examples (step cases with vo test after)
site/docs/tools/{query,edit,impact}.md, CHANGELOG.md
```

**Structure Decision**: no new source file; the mechanism is spec 066's, switched on for one more kind
of run.

## Phases

1. **Quiet reading** (foundation): the mode, the spans, the drop in `diag_add`, the settle. R2's
   verification and `tests/example_quiet.py` come first: if a diagnostic of an example can land outside
   its line, the design of R2 changes before anything is built on it.
2. **Stories 1 to 3** (rename, refs, add-field): golden cases; the only code is W0604 in `edit.c`.
3. **Stories 4 and 5** (lookups, impact): golden cases and `tests/lsp.py`; code only if R8's two
   verifications fail.
4. **Docs**: reference sentence, catalog, site pages, changelog.

## Complexity Tracking

No violations.
