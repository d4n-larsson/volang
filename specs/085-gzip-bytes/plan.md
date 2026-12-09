# Implementation Plan: Reading gzip data

**Branch**: `085-gzip-bytes` | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

## Summary

`bytes.from_gzip(b, max_bytes)` exposes the gzip reader `vo package` already uses (`src/inflate.c`,
spec 041) through one new builtin, `__gunzip`. The reader is unchanged but for one flag so the limit's
message can name the caller's maximum. Measured fast enough (10 MB of JSON in 85 ms); no new decoder.

Decisions in [research.md](research.md); surface in [contracts/from-gzip.md](contracts/from-gzip.md).

## Technical Context

**Language/Version**: C11 freestanding (toolchain); vo (std.bytes)

**Primary Dependencies**: none new (the reader is vo's own, `src/inflate.c`)

**Storage**: N/A

**Testing**: golden case `tests/cases/bytes/gzip`; new `tests/gzip_check.py` (corpus, fuzz, bomb,
speed) against Python's `gzip`; `make quick AREA=bytes`, `make test`, `tests/ref_examples.py`

**Target Platform**: Linux x86-64, ARM64, RISC-V 64

**Project Type**: compiler/toolchain and standard library

**Performance Goals**: 10 MB of typical JSON decoded in under 1 s (measured 0.085 s for the reader)

**Constraints**: output bounded by the caller's maximum; reference at ~15,199 of 15,200 tokens

**Scale/Scope**: ~40 lines of C, ~5 lines of vo, one golden case, one test script, docs

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One function, named by the existing `from_X` rule, beside `from_base64`; the maximum is a required argument, so the bound is visible at every call; no unbounded form. | Pass |
| II. Machine-readable feedback | Failures are `err` values with stable reasons (`invalid gzip: ...`); no new diagnostic codes. | Pass |
| III. Determinism | Pure and deterministic; identical bytes on every platform (integer-only decoder). Every input ends in `ok` or `err`: SC-002's fuzz under the instrumented build. | Pass |
| IV. Test-first | The golden case and `gzip_check.py` are written first and fail (`from_gzip` is E0201 today). | Pass |
| V. Minimal surface | No new module (std.bytes); one builtin; reused reader. Reference +2 words, cut elsewhere in the same change; stated in the commit. YAGNI: no writer, no zlib/raw DEFLATE, no std.http decoding (spec Assumptions). | Pass |
| VI. Backend services | Write: an integration reads compressed payloads (pushes, `.gz` downloads, bodies) instead of refetching or shelling out to `gzip`. Operate: the maximum bounds memory against compression bombs from another system. | Pass |

Re-checked after design: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/085-gzip-bytes/
├── spec.md, plan.md, research.md, data-model.md, quickstart.md
├── contracts/from-gzip.md
└── checklists/requirements.md
```

### Source Code (repository root)

```text
src/inflate.c         # Inf.over; gzip_unpack returns -2 past the limit; bytes_from_gzip()
src/packages.c        # treats -2 as -1 (message unchanged)
src/vo.h              # B_GUNZIP 133, B_LAST; bytes_from_gzip prototype
src/check_expr.c      # "__gunzip", signature "yi>Y", B_COUNT
src/rt_call.c         # BU_GUNZIP dispatch, static assert
src/check_effects.c   # (no effect: entry left 0, or explicit 0 with a comment)
std/bytes.vo          # from_gzip, doc comment with examples
tests/cases/bytes/gzip.*
tests/gzip_check.py   # + Makefile test list, tools/quick.sh area "bytes"
docs/reference.md, site/docs/guide/standard-library.md (std.bytes), CHANGELOG.md
```

**Structure Decision**: no new source files in `src/` or `std/`.

## Complexity Tracking

None.
