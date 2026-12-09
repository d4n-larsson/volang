# Implementation Plan: JSON keys that are not field names, and fields a client does not read

**Branch**: `084-json-keys` | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

## Summary

Three small changes to derived JSON (`src/json_derive.c`) and one annotation in the checker
(`src/check_annot.c`):
- `@json("key")`: a `json_key(field)` helper replaces the field's name where records are written
  (`to_j`, `jt_value`) and read (`from_record`), except at the top level of reads that are not a
  sender's JSON (rows, settings; std.web's request record is bound by `web_record` and unchanged).
- `from_json_lenient` in std.json: mode bit 32, under which `from_record` skips unmatched keys.
- An absent key for an `Option` field reads as `none`.

Design decisions in [research.md](research.md); surface in [contracts/json-keys.md](contracts/json-keys.md).

## Technical Context

**Language/Version**: C11 freestanding (toolchain); vo (std.json)

**Primary Dependencies**: none new

**Storage**: N/A

**Testing**: golden cases under `tests/cases/` via `tests/run.sh`; `make quick`, `make test`,
`tests/ref_examples.py` for the reference budget

**Target Platform**: Linux x86-64, ARM64, RISC-V 64

**Project Type**: compiler/toolchain and standard library

**Performance Goals**: no change for records without `@json`: the key lookup stays a linear scan of
the fields, as `member_index` is today

**Constraints**: reference at ~15,199 of 15,200 tokens: additions must be paid for by cuts

**Scale/Scope**: ~60 lines of C, ~5 lines of vo, 4 golden cases, docs

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One spelling, `@json("key")`, like the other field annotations; one lenient function, named for what differs from `from_json`. No implicit renaming convention (camelCase-by-default would be a second, hidden form). | Pass |
| II. Machine-readable feedback | Misuse is the existing E0329 with new messages; the unknown-annotation fix learns `json`. Problem paths name the key the sender used. No new codes. | Pass |
| III. Determinism | Pure change of conversion; key order on write stays declaration order. | Pass |
| IV. Test-first | Four golden cases (quickstart) written and failing first: `@json` is E0329 today, `from_json_lenient` does not exist, an absent `Option` is `missing`. | Pass |
| V. Minimal surface | Reference: about +25 words, cut elsewhere in the same change so `ref_examples.py` stays ≤ 15,200; the size change is stated in the commit. Catalog: E0329's entry and the contract updated together. | Pass (with cuts) |
| VI. Backend services | Write: an integration reads another service's answer into a record in one call instead of hand-walking it (veamo: 113 helper calls). Review: the record states which keys are read, and a misspelled key fails as a problem with its path instead of a silent default. | Pass |
| Compatibility | A JSON read that left out an `Option` field was refused and is now `none`. A server that required the key present must use a non-`Option` field. CHANGELOG states it. | To confirm with the user |

Re-checked after design: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/084-json-keys/
├── spec.md
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/json-keys.md
└── checklists/requirements.md
```

### Source Code (repository root)

```text
src/check_annot.c            # @json: arguments, non-empty, unique key per record; name in the annotation list
src/json_derive.c            # json_key(); to_j, jt_value, from_record; mode bit 32; absent Option → none
std/json.vo                  # from_json_lenient, doc comment with an example
tests/cases/json_derive/     # keys, lenient, absent_option
tests/cases/annotations/     # json_bad
docs/reference.md            # record paragraph, std.json row (with cuts)
docs/errors.md               # E0329 entry
specs/029-web-package/contracts/json.md  # annotation table, record row, absent keys
site/docs/guide/standard-library.md      # std.json: reading another service's answer
CHANGELOG.md
```

**Structure Decision**: no new files in `src/` or `std/`.

## Complexity Tracking

None.
