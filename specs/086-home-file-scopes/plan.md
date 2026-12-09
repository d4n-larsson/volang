# Implementation Plan: File scopes in the user's home and configuration directories

**Branch**: `086-home-file-scopes` | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

## Summary

A file scope may start with an anchor: `"config:veamo/"`, `"home:notes/"`. The prefix lives inside
the scope's text, so no grammar changes and every place a scope is written takes it as is. Programs
get paths under an anchor from `fs.config_path(p)` and `fs.home_path(p)` (absolute paths; no effect),
so the 46 file-operation call sites are unchanged. At run time an anchored scope resolves to its
anchor's base plus the rest and confines exactly as start-directory scopes do. The bases are found in
one place, recorded and replayed; under `vo test` each test gets its own temporary home, removed when
it ends.

Decisions in [research.md](research.md) (R1–R7); surface in
[contracts/anchored-scopes.md](contracts/anchored-scopes.md).

## Technical Context

**Language/Version**: C11 freestanding (toolchain); vo (std.fs)

**Primary Dependencies**: none new

**Storage**: the user's home and configuration directories; a per-test temporary directory

**Testing**: golden cases under `tests/cases/effects/anchored_*`; new `tests/anchored_scopes.py`
(use, escape, unset, replay, tests) with `HOME` always a scratch directory; `make quick AREA=effects`;
`tests/scope_paths.py` unchanged and passing

**Target Platform**: Linux x86-64, ARM64, RISC-V 64

**Project Type**: compiler/toolchain and standard library

**Performance Goals**: none beyond today's per-open checks (the base is computed once)

**Constraints**: no change for programs without anchored scopes (SC-005); never touch the real home in
tests (SC-003); reference at ~15,199 of 15,200 tokens

**Scale/Scope**: ~200 lines of C (normalization, coverage, resolution, anchor bases with recording,
test home and its removal), ~20 lines of vo, 4 golden cases, 1 script, docs

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One written form for an anchored scope, a prefix in the string, valid everywhere a scope is; no new syntax; `~/` gets a mechanical fix to `home:`. One function per anchor to build a path. | Pass |
| II. Machine-readable feedback | E0506 gains two messages (whole home; anchors named in the generic text) and a fix; E0503/R0010 unchanged in form. No new codes. | Pass |
| III. Determinism | The anchors' bases are nondeterministic inputs entering through one named builtin, recorded and replayed like `env`; `vo test` gives each test a fresh home. A test that prints an absolute anchored path prints its PID: documented, as for any absolute path. | Pass (noted) |
| IV. Test-first | Golden cases and the script written first and failing (`"config:x/"` is E0506 today). | Pass |
| V. Minimal surface | Two anchors (not every XDG directory); no grammar change; two std.fs functions. Reference about +20 words, cut elsewhere in the same change. | Pass (with cuts) |
| VI. Backend services | Review: a tool's per-user state is declared as one directory in the effects record instead of "any file"; operate: the runtime refuses everything else; write: no `env` reading and no hand-written XDG logic. Command-line clients and agents' own tools are the users. | Pass |
| Security | Confinement reuses the existing walk; the only new filesystem writes by the runtime are the test home (made 0700, under the runner's own unique name) and its removal (no links followed, depth-limited). | Pass |

Re-checked after design: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/086-home-file-scopes/
├── spec.md, plan.md, research.md, data-model.md, quickstart.md
├── contracts/anchored-scopes.md
└── checklists/requirements.md
```

### Source Code (repository root)

```text
src/effects.c         # es_add_scope: anchor prefix; es_pair_covered: unanchored never covers anchored
src/check_effects.c   # E0506 messages and the `~/` fix; fx_report_literals: anchored scopes resolve to nothing
src/rt_effects.c      # anchor_base() (env read once, recorded/replayed, test home); scope_dir(); open_parent from an absolute anchored scope
src/replay.c          # event kind "anchor"
src/testrun.c         # test home set at each test's start, removed at its end (rm_tree)
src/vo.h, src/check_expr.c, src/rt_call.c   # builtin __anchor(kind, p) -> result[str]
std/fs.vo             # home_path, config_path
tests/cases/effects/anchored_*   tests/anchored_scopes.py   Makefile, tools/quick.sh
docs/reference.md, docs/errors.md (E0506, E0503), site/docs/guide/effects.md, contracts of the recording format, CHANGELOG.md
```

**Structure Decision**: no new source files; `rm_tree` lives in `src/testrun.c` (its only user).

## Complexity Tracking

| Addition | Why needed | Simpler alternative rejected because |
|---|---|---|
| Test home with recursive removal | SC-003: tests must never touch the real home, and each must start empty | Pointing tests at the real home (dangerous); at a fixed directory under the start directory (left behind on a crash, shared between concurrent runs) |
| Recorded anchor bases | SC-004: replay with another `HOME` | Not recording (replay would read the replaying machine's home and disagree with the recorded paths) |
