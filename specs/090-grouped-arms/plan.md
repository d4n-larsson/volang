# Implementation Plan: Several cases in one match arm

**Branch**: `090-grouped-arms` | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

## Summary

`case a, b, c { body }` in a `match`, for variant and `result` cases that bind nothing and for `int` and
`str` values. The parser makes one `N_ARM` per pattern; all but the last are flagged `NF_ARM_JOINED`
and run the last one's body, so exhaustiveness, repetition, unknown-case fixes, references and coverage
work unchanged per case. New: E0416 when a pattern in a group binds a name. The formatter, the
tree-sitter grammar, the reference and the catalog follow. Finding 7b (ignoring a result) is declined
(spec Input).

Decisions in [research.md](research.md) (R1–R7); surface in
[contracts/grouped-arms.md](contracts/grouped-arms.md).

## Technical Context

**Language/Version**: C11 freestanding (toolchain); tree-sitter grammar (JavaScript, generated C)

**Primary Dependencies**: tree-sitter CLI under `editors/node_modules` (existing, spec 037)

**Storage**: N/A

**Testing**: golden cases `tests/cases/match_groups/`; `tests/grammars.py`; `tests/fmt_corpus.py`;
`make quick AREA=match`

**Target Platform**: Linux x86-64, ARM64, RISC-V 64

**Project Type**: compiler/toolchain

**Performance Goals**: none (one jump per joined pattern)

**Constraints**: every existing program parses, checks, formats and runs as before; reference at
15,200 of 15,200 (about +15 words, cut elsewhere)

**Scale/Scope**: ~120 lines of C (parser, checker, compiler, formatter), grammar.js and its generated
parser, catalog entry, golden cases

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | Every statement still starts with its keyword; the arm keeps `case`. **A second spelling**: separate arms with identical bodies stay valid (see Complexity Tracking). | Justified |
| II. Machine-readable feedback | E0416 new, stable, with a message saying why and what to write; E0401/E0402 point at the exact pattern; catalog entry and golden case. | Pass |
| III. Determinism | No runtime semantics change beyond choosing the arm. | Pass |
| IV. Test-first | Golden cases first, failing (`case a, b` is E0110 today). | Pass |
| V. Minimal surface | No new keyword or node kind; reference about +15 words with a cut; 7b declined (no `ignore`). | Pass (with cuts) |
| VI. Backend services | Write and review: handlers of error variants and command enums list their cases once without copy-pasted bodies, keeping the "every case handled" check. | Pass |

Re-checked after design: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/090-grouped-arms/
├── spec.md, plan.md, research.md, data-model.md, quickstart.md
├── contracts/grouped-arms.md
└── checklists/requirements.md
```

### Source Code (repository root)

```text
src/vo.h            # NF_ARM_JOINED
src/parse.c         # T_MATCH: patterns separated by `,`
src/check.c         # check_arm / check_value_match: joined arms, E0416, termination per group
src/compile.c       # cmatch: joined arms jump to the group's body
src/fmt.c           # N_MATCH: `case a, b {`, wrapping
src/check_structure.c   # normalized form of a joined arm
editors/tree-sitter-vo/grammar.js (+ generated src/, test corpus)
docs/reference.md, docs/errors.md (E0416; E0401, E0402 clauses)
site/docs/guide/records-and-variants.md (a grouped arm in the match section; the result-cleanup pattern)
tests/cases/match_groups/   CHANGELOG.md
```

**Structure Decision**: no new files in `src/`.

## Complexity Tracking

| Addition | Why needed | Simpler alternative rejected because |
|---|---|---|
| A second way to write arms with the same body (Principle I) | Decided with the user: veamo's key handler and vo-postgres' error mapping repeat one body for 6–8 cases, and `else` is refused for variants by design | Merging such arms in `vo fmt` or warning about them would rewrite existing programs and reorder arms; `else` for variants would lose E0401's guarantee |
