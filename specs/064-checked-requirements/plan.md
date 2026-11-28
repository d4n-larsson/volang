# Implementation Plan: Checked Requirements

**Branch**: `064-checked-requirements` (work on `main`, as for specs 001–063) | **Date**: 2026-11-28 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/064-checked-requirements/spec.md`

## Summary

A program may have a `vo.spec` beside its `vo.effects`: one requirement per line, `ID sentence`, and
optionally a budget line under it. The toolchain reads it before checking and then knows every ID.
Almost everything else is existing code given one more input:

- **The file** (story 1): read by a line loop like `vo.effects`' (R1). A budget line is read by the
  language's own `uses` parser and built in the entry file's scope, so constants, effect sets and
  the diagnostics for bad scopes are the program's own (R2).
- **Links** (stories 1, 4): `@spec` is accepted on `fn`; `todo("ID", "what")` names a requirement;
  an ID that `vo.spec` does not define is E0125 with the closest ID as a fix (R3–R5). One table of
  links per ID (functions, tests, holes) is built after the check and read by everything below.
- **Budgets** (story 3): for each annotated function, `es_missing(budget, its effects)` with the
  call notes of E0504 (`rec_via`); a breach is E0514 (R6).
- **Status** (story 2): `vo spec status ENTRY [ID]` is `vo test` with a fixed selection (the tests
  that name a shown requirement) and another reporter; four states derived from holes and results,
  rolled up along `/` (R7).
- **Query and impact** (story 4): `vo query specs` prints the table; `vo impact` adds a
  `requirement` role (R8).

| Part | File | What |
|---|---|---|
| File, table, budgets, status | `src/spec.c` (new, about 450 lines) | read `vo.spec` (E0123, E0124); sorted IDs, lookup, closest ID; the link table; the budget comparison (E0514); the status report, text and JSON |
| Checked links | `src/check.c`, `src/check_expr.c` | `@spec` on `fn`; E0125 in `check_annotations` and `check_todo`; two-argument `todo`; the hole list |
| Budget text | `src/lex.c`, `src/parse.c`, `src/loader.c` | lex a byte range; `parse_uses` reachable from `spec.c`; read `vo.spec` before the files are checked, build budgets at the end of the entry file |
| Holes at run time | `src/rt_call.c`, `src/diag.c`, `src/vo.h` | the ID in R0011 and W0601, message and record |
| Command | `src/main.c`, `src/build.c`, `src/testrun.c` | `spec status`; the budget comparison beside `rec_review`; `report_test` hands results to the status table; T0015 |
| Query, impact | `src/query.c` | `q_specs` on the link table; the `requirement` role; `vo.spec` lines of a diff |
| Listings | `src/mcp.c`, `Makefile`, `tools/quick.sh` | a `spec` tool; the new file; `AREA=spec` |
| Example | `examples/notes-api/` | a `vo.spec` with one budgeted requirement, annotations |
| Docs | `docs/reference.md` (a Requirements section, at most 350 tokens, paid for by cuts stated in the change), `docs/errors.md`, `CHANGELOG.md`, `site/docs/guide/` (one page) | R10 |
| Tests | `tests/cases/spec/` (new cases beside spec 012's), `tests/cases/hole/`, `tests/cases/query/`, `tests/spec_speed.py` (new, in the gate), `tests/mcp.py` | R11 |

## Technical Context

**Language/Version**: C (C11, freestanding, no libc). No vo library code.

**Primary Dependencies**: none new.

**Storage**: one hand-written text file per program, `vo.spec`; read only.

**Testing**: golden cases (a directory per case where a `vo.spec` is needed, as the `vo.effects`
cases): each malformed line, unknown IDs with and without a fix, annotations on every item kind,
holes with IDs at check and at run time, each budget breach, status in text and JSON with one
requirement per state and after each step that moves one, query and impact outputs, and every case
again without `vo.spec` against `build-base/vo`. `make quick AREA=spec` between edits, `make test`
once per change; the gate only when asked. `tests/spec_speed.py` for FR-016. The fuzzer gets
`vo.spec` as an input file.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64.

**Project Type**: compiler toolchain.

**Performance Goals**: `vo check` with 1,000 requirements, 1,000 annotated functions and 1,000
annotated tests at most 10% slower than without `vo.spec` (FR-016; the method and limit of
`tests/structure_speed.py`).

**Constraints**: a program without `vo.spec` is byte-identical to the previous release except that
it accepts `@spec` on `fn` and `todo(id, what)`; reference ≤ 15,000 tokens (14,998 now, so the
section's 350 tokens need 350 tokens of cuts); a line of `vo.spec` ≤ 1,024 bytes, the file ≤ 1 MiB;
no new static buffer over 64 KiB.

**Scale/Scope**: about 650 lines of C (`spec.c` 450, the rest 200), about 60 golden cases, one
Python speed check of about 80 lines.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | Requirements are written in `vo.spec` and nowhere else; each line kind is known from its first token and has one spelling; code names requirements with the existing `@spec`; a hole names one with one form, `todo(id, what)`. No planning language: no tasks, order, owners. | Pass |
| II. Machine-readable feedback | Four diagnostic codes and one toolchain code, each with span and message, fixes where one correction is unambiguous (closest ID, spacing). Status, query and impact have JSON under `"v":1`: one record kind and some fields added, none removed. Malformed lines, unknown IDs and the program's own errors come in one pass. | Pass |
| III. Determinism | Status runs tests under `vo test`'s fixed clock and seed; its order is the file's. Oversized and hostile `vo.spec` files are refused with a diagnostic. Nothing new exists at run time but an ID in R0011's text. | Pass |
| IV. Test-first | Golden cases per story before its code; every new code has a case; the reference example is executed; fuzzer and determinism check as always. | Pass |
| V. Single source of truth, minimal surface | Reference, catalog and contracts change with the code; the reference stays within 15,000 by stated cuts. Built on `find_up`, `fx_build_set`, `es_missing`, `rec_via`, the test runner and the impact list; one new source file. Left out: any state kept on disk, generating `vo.spec`, priorities, coverage of requirements by mutation. | Pass |
| VI. Backend network services | Review: the diff of `vo.spec` says what was asked for, and a budget such as `uses net("api.stripe.com")` turns "payments reach only the provider" into a check. Write: an agent's task list is the open and unproven lines, derived from the program. Operate: CI can require `vo spec status` to exit 0. | Pass |
| Vendored code, assembly | None touched. | Pass |

Re-checked after Phase 1: unchanged. Spec 012's FR-007 ("the toolchain MUST NOT read specification
documents") is superseded for programs with a `vo.spec` by this spec's own decision; that is a change
between specs, not a constitution matter.

## Project Structure

### Documentation (this feature)

```text
specs/064-checked-requirements/
├── plan.md
├── research.md          # R1–R12
├── data-model.md
├── quickstart.md
├── contracts/
│   ├── vo-spec.md       # the file, annotations, holes
│   ├── reports.md       # spec status, query specs, impact, MCP
│   └── codes.md         # E0123, E0124, E0125, E0514, T0015; changed triggers
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
src/spec.c (new); src/check.c, src/check_expr.c, src/lex.c, src/parse.c, src/loader.c, src/rt_call.c,
    src/diag.c, src/vo.h, src/main.c, src/build.c, src/testrun.c, src/query.c, src/mcp.c
tests/cases/spec/, tests/cases/hole/, tests/cases/query/; tests/spec_speed.py (new); tests/mcp.py
examples/notes-api/; docs/reference.md, docs/errors.md, CHANGELOG.md, site/docs/guide/
Makefile, tools/quick.sh
```

**Structure Decision**: one new file, `src/spec.c`, holds everything that knows `vo.spec`; the other
files gain calls into it. The effects record's helpers (`find_up`, `rec_entries`, `rec_via`) are used
where they are.

## Order of work

Each step starts with its golden cases, failing.

1. `vo.spec` is read: E0123, E0124; E0125 for `@spec` on tests; the no-`vo.spec` identity run against
   `build-base/vo`. Confirm R2's lexer range here, since it decides how budgets are read.
2. `@spec` on `fn` (E0117's new message); the link table; `vo query specs`.
3. Holes with IDs: `check_todo`, W0601, R0011, E0118, E0125.
4. `vo spec status`: selection, the result sink, states and roll-up, text and JSON, exits, T0015.
5. Budgets: built at the end of the entry file, E0514 in `check`, `build` and status.
6. `vo impact`: the `requirement` role and the diff's `vo.spec` lines.
7. Reference section and its cuts, catalog, MCP tool, guide page, `examples/notes-api`, changelog.
8. `tests/spec_speed.py`; the three architectures; the instrumented build; results. The agent runs of
   SC-003 and the voledger feature of SC-004 only when the user says to run them.

## Complexity Tracking

No violations.

Decisions that narrow or read the spec, for the record:

| Decision | Why |
|---|---|
| `vo impact` lists requirements only for a program with a `vo.spec` (R8) | FR-004 and SC-006 require byte-identical output without one; FR-013 alone could be read as listing bare `@spec` IDs too. |
| A parent that nothing names directly takes its children's state (data-model) | Otherwise US1 with every criterion proven would be unproven, against the spec's own example. |
| Unknown IDs and malformed lines stop every command that checks; budget breaches stop `check`, `build` and `spec status` (R3) | The first are errors of the program's text; the second follows E0504, which `vo run` and `vo test` do not report either. |
