# Implementation Plan: Statements before an example's expression

**Branch**: `091-example-statements` | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

## Summary

`parse_example_only` (`src/parse.c`) parses statements up to the line's last top-level `;` before the
`EXPR is VALUE` it parses today, and puts them in the example test's block ahead of the `expect_eq`.
This is the split std's examples already follow, so the 102 std examples with statements become a
form programs accept too. E0605's message names the full form. A new script checks std's examples with
the program parser. Decided with the user after a critical review (spec Input).

Decisions in [research.md](research.md) (R1–R4); surface in [contracts/example-form.md](contracts/example-form.md).

## Technical Context

**Language/Version**: C11 freestanding (toolchain)

**Primary Dependencies**: none

**Storage**: N/A

**Testing**: golden cases under `tests/cases/doc_examples/`; new `tests/example_forms.py`; `make quick
AREA=docs`

**Target Platform**: Linux x86-64, ARM64, RISC-V 64

**Project Type**: compiler/toolchain

**Performance Goals**: none

**Constraints**: existing examples unchanged; reference at 15,199 of 15,200 (about +8 words, cut
elsewhere)

**Scale/Scope**: ~40 lines of C, one script, golden cases, docs

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | Removes a second, inconsistent rule: std and programs now accept the same example form, the one `vo doc` shows. | Pass |
| II. Machine-readable feedback | E0605 kept, its message naming the full form; diagnostics in statements point into the example line. | Pass |
| III. Determinism | Examples run as tests already do. | Pass |
| IV. Test-first | Golden cases first, failing (E0110 today). | Pass |
| V. Minimal surface | No new syntax beyond what std uses; no new code or flag; reference +8 words with a cut. | Pass (with cuts) |
| VI. Backend services | Review and write: examples that need a value built first (a request, a record, a worker) stay in the doc comment, checked by `vo test`, instead of moving to a separate test. | Pass |

Re-checked after design: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/091-example-statements/
├── spec.md, plan.md, research.md, data-model.md, quickstart.md
├── contracts/example-form.md
└── checklists/requirements.md
```

### Source Code (repository root)

```text
src/parse.c                 # parse_example_only: statements before the last top-level `;`
docs/reference.md, docs/errors.md (E0605)
tests/cases/doc_examples/   tests/example_forms.py   Makefile, tools/quick.sh
site/docs/guide/tests.md (or where doc examples are described), CHANGELOG.md
```

**Structure Decision**: no new source files.

## Complexity Tracking

None.
