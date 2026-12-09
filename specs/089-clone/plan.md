# Implementation Plan: An independent copy of a value

**Branch**: `089-clone` | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

## Summary

A builtin `clone(v: T) -> T` walks the value by its static type, as `values_equal` does, and builds new
records, lists, maps, collections and variants with cloned contents; immutable values (scalars, text,
bytes, functions) are returned as they are. No syntax change. Decided with the user instead of the
finding's `new T { ..s, f: v }` after a critical review (spec Input).

Decisions in [research.md](research.md) (R1–R5); surface in [contracts/clone.md](contracts/clone.md).

## Technical Context

**Language/Version**: C11 freestanding (toolchain)

**Primary Dependencies**: none

**Storage**: N/A

**Testing**: golden cases `tests/cases/clone/`; `tests/clone_check.py` (generated values, random changes);
GC stress at interval 1 over the new cases

**Target Platform**: Linux x86-64, ARM64, RISC-V 64

**Project Type**: compiler/toolchain

**Performance Goals**: linear in the value's size

**Constraints**: reference at 15,200 of 15,200 tokens (about +30 words, cut elsewhere); no existing
program may use `clone` as a name (R5)

**Scale/Scope**: ~100 lines of C, 1 golden directory, 1 script, docs

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | No second syntax for building records; one builtin whose name says what it does; copying then `set` is two ordinary statements. The review that led here is in the spec. | Pass |
| II. Machine-readable feedback | Errors through existing codes (E0201-style arity errors, R0005). | Pass |
| III. Determinism | Pure; no effect. | Pass |
| IV. Test-first | Golden cases and the script first, failing (`clone` is E0201 today). | Pass |
| V. Minimal surface | One builtin instead of a grammar change; reference about +30 words with a cut; YAGNI: no shallow variant, no field spread. | Pass (with cuts) |
| VI. Backend services | Write: a handler builds a variant of a stored record without changing it; review: `clone` marks where a copy is intended, where today aliasing is silent. | Pass |
| Compatibility | `clone` becomes a builtin name: a local or function named `clone` would be E0203. None exists in the repository or the vo programs beside it (R5). | Pass |

Re-checked after design: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/089-clone/
├── spec.md, plan.md, research.md, data-model.md, quickstart.md
├── contracts/clone.md
└── checklists/requirements.md
```

### Source Code (repository root)

```text
src/interp.c          # rt_clone beside values_equal
src/check_expr.c      # "clone" in builtin_names, its typing case
src/rt_call.c, src/vo.h   # dispatch, id
docs/reference.md     # builtin table row, record paragraph (with a cut)
site/pygments_vo/pygments_vo.py   # highlighter builtin list
site/docs/guide/records-and-variants.md   # "Changing a copy"
tests/cases/clone/    tests/clone_check.py
CHANGELOG.md
```

**Structure Decision**: no new files in `src/`.

## Complexity Tracking

None.
