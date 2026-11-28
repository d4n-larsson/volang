# Implementation Plan: Richer doc comments without new syntax

**Branch**: `066-richer-doc-comments` (work on `main`, as for specs 001–065) | **Date**: 2026-11-28 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/066-richer-doc-comments/spec.md`

## Summary

Three meanings are given to what a doc comment can already contain. Each is a small change to code
that exists:

- **Examples run** (story 1): under `vo test`, every example line of a program's own doc comments
  becomes a `test` node whose body is `expect_eq(EXPR, VALUE);`, parsed from the comment's own bytes so
  that every position points into the comment (R1, R2). The test runner, its reports, selection,
  coverage and mutation are used as they are. An example that does not check is an ordinary diagnostic
  of `vo test` (R3; the spec was amended).
- **Several examples** (story 2): `doc_comments` keeps every example line; the doc record adds
  `examples` and keeps `example` (R8).
- **Paragraphs** (story 3): an empty comment line becomes a paragraph break in `description`; the doc
  record adds `summary`; lists print the summary (R9).

| Part | File | What |
|---|---|---|
| Example nodes | `src/parse.c`, `src/loader.c` | `parse_example_only` beside `parse_uses_only`; after a program file is parsed under `CMD_TEST`, append one `N_TEST`/`NF_EXAMPLE` per example line of `fn`, `record`, `variant`, field and case doc comments (about 90 lines) |
| Shared walk | `src/doc.c` | the walk in `doc_comments` that finds the top of an item's comment block, made callable for the step above; every example kept; paragraph breaks; `summary`, `examples`; printing (about 50 lines changed) |
| Listing | `src/testrun.c` | `test_kind` `example` and the example's text as its documentation in `list_entry` (about 10 lines) |
| Rules | `src/check_structure.c` | W0705 skips `NF_EXAMPLE` |
| Code | `src/diag.c` or where E06xx messages live, `docs/errors.md` | E0605 `example_form` |
| Hover text | `src/query.c` | `type-at` without `--json` prints paragraphs |
| Site, conformance | `tools/site.py`, `tests/doc_conformance.py` | read `examples`; run each |
| Docs | `docs/reference.md` (one sentence rewritten, about 20 tokens, paid for by a stated cut: R10), `docs/errors.md`, `CHANGELOG.md`, `site/docs/guide/tests.md`, `site/docs/tools/query.md` | |
| Tests | `tests/cases/doc/`, `tests/cases/query/`, new `tests/cases/doc_examples/` | golden cases first (R11) |

## Technical Context

**Language/Version**: C (C11, freestanding, no libc). Two Python developer scripts change by a few
lines each.

**Primary Dependencies**: none new.

**Storage**: none.

**Testing**: golden cases written first and seen to fail: examples that pass, fail, stop with a
runtime error, do not parse (E0605) and do not check, above functions (exported and not), records,
variants, fields and cases, and above a `test` (not run); `--list`, `--test`, text and JSON; `vo check`
on the same programs reporting nothing; items with three examples and with two and three paragraphs in
`vo doc` (one item and a list), `vo doc --json` and `type-at`, text and JSON. `make quick AREA=doc`
between edits, `make test` once per change; the gate only when asked.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64.

**Project Type**: compiler toolchain.

**Performance Goals**: 200 examples add under one second to `vo test` (SC-005); `vo check`, `vo run`
and `vo build` do no new work.

**Constraints**: schema version 1, fields added only; reference ≤ 15,000 tokens (about 14,999 now, so
every token added is cut elsewhere); outputs for comments with one paragraph and at most one example
unchanged apart from the added fields; no new static buffer.

**Scale/Scope**: about 170 lines of C, about 25 golden cases, one new diagnostic code.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | No new syntax and no second spelling: an example line, a second one and an empty comment line already parse. An example has one form, `EXPR is VALUE`. | Pass |
| II. Machine-readable feedback | A wrong example is a test report with location, expected and actual; an example that does not check is a diagnostic with code, span and the fix its code has (R3 chose this over a new kind of failed test). One new code, E0605. JSON under `"v":1` gains `summary`, `examples` and the `test_kind` value `example`; nothing is removed. All example diagnostics come in the pass that reports the program's. | Pass |
| III. Determinism | Examples run under `vo test`'s fixed clock and seed, in file order after the file's tests, each with its own heap, deadline and recovery point. A runtime error in an example is a report, not a crash. | Pass |
| IV. Test-first | Golden cases per story before its code; E0605 has a case; the reference's sentence is covered by `ref_examples.py`; fuzzer and determinism check as always (the fuzzer's inputs under `vo test` now reach `parse_example_only`). | Pass |
| V. Single source of truth, minimal surface | Reference, catalog and this contract change with the code; the reference stays within 15,000 by a stated cut. Built on `lex_range`, the `parse_uses_only` pattern, `expect_eq`, the test runner and `doc_comments`; no new file, no new runner. Left out: checked names in backticks, deprecation, tags, markup, file-level doc comments, running package and standard-library examples from a program's `vo test`. | Pass |
| VI. Backend network services | Review: a reviewer of an agent-written service reads doc comments to learn what a handler or a helper promises; an example that `vo test` ran is a promise that was checked, and a second example shows the edge (the empty body, the missing header). Write: an agent reading `vo doc` or hover gets usage it can copy and trust. | Pass |
| Vendored code, assembly | None touched. | Pass |

Re-checked after Phase 1: unchanged. One thing to state in the change, not a violation: `vo test` on an
existing program with false or malformed example lines starts to fail (spec, Edge Cases; R11).

## Project Structure

### Documentation (this feature)

```text
specs/066-richer-doc-comments/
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
├── parse.c              # parse_example_only
├── loader.c             # append example nodes after a program file is parsed (CMD_TEST)
├── doc.c                # every example, paragraphs, summary/examples, printing; the comment-block walk shared
├── testrun.c            # --list: kind and text of an example
├── check_structure.c    # W0705 skips examples
├── query.c              # type-at text: paragraphs
└── vo.h                 # NF_EXAMPLE, prototypes
docs/
├── reference.md         # one sentence, with a cut of the same size
└── errors.md            # E0605
tools/site.py            # examples
tests/
├── doc_conformance.py   # every example of a std item
└── cases/
    ├── doc_examples/    # new: examples as tests
    ├── doc/             # several examples, paragraphs
    └── query/           # hover records and text
site/docs/guide/tests.md, site/docs/tools/query.md, CHANGELOG.md
```

**Structure Decision**: no new source file. The example nodes are made where files are loaded, the
documentation changes stay in `doc.c`, and the runner changes only its listing.

## Phases

1. **Several examples and paragraphs** (stories 2 and 3; `doc.c`, `query.c`, site, conformance): these
   touch only documentation output and can land first. Golden cases, then R8 and R9.
2. **Examples run** (story 1): the survey of R11, golden cases, then R1 to R7; the open point of R5
   (effect parameters) is settled in its first task.
3. **Docs**: the reference sentence and its cut, the catalog entry, the guide, the changelog.

## Complexity Tracking

No violations.
