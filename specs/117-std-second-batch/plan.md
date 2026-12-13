# Implementation Plan: Second batch of shared std functions

**Branch**: `117-std-second-batch` | **Date**: 2026-12-13 | **Spec**: [spec.md](spec.md)

## Summary

The batch adds:
- HTTP and mail dates, names and `ago` to std.time;
- small helpers in std.crypto, std.bytes, std.math and std.json;
- webhook signing and checking in std.security;
- a new `std.csv` module;
- `text.fill_template`.

Everything is vo except one builtin for lossy UTF-8 decoding. One reference row, paid for by cuts.

Decisions are in [research.md](research.md) (R1–R7), and the surface is in
[contracts/functions.md](contracts/functions.md).

## Technical Context

**Language/Version**: vo (std); C11 for one builtin in `src/bytes.c`

**Primary Dependencies**: none

**Storage**: N/A

**Testing**:
- golden cases per story, plus small R0012 cases;
- `std_batch.py` groups `dates`, `helpers` and `csv`, against Python's `email.utils`, `json`, `csv` and
  `hmac`;
- `make quick` per area, then `make test`;
- stress at interval 1 on the lossy decoding case.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64

**Project Type**: compiler/toolchain and standard library

**Performance Goals**: `to_text_lossy` runs at C speed, megabytes per millisecond. The rest are linear
and short.

**Constraints**:
- the reference is at ~15,199 of 15,200 tokens, so the std.csv row needs cuts (R6);
- new exported items go at the end of each file, so no existing trace line moves.

**Scale/Scope**:
- about 450 lines of vo and 60 lines of C;
- one new module;
- 4 golden cases, 3 R0012 cases and 3 script groups.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One function per need, named for what it gives (`http_date`, `sha256_hex`, `to_text_lossy`). No pattern language for dates (R2). Misuse is R0012 from `requires`. | Pass |
| II. Machine-readable feedback | No new codes. The errs have fixed prefixes (`stale:`, `bad_signature:`, `malformed:`, `invalid CSV:`, `invalid HTTP date:`, `fill:`). | Pass |
| III. Determinism | All pure except `random_token` (`entropy`, fixed under `vo test` and `--seed`). Integer and text only. | Pass |
| IV. Test-first | The golden cases land first and fail with E0201. | Pass |
| V. Minimal surface | Each function retires code written in two or more programs, or a security-sensitive one (webhooks). One new module, whose row is paid for by cuts. Finding 13, std.args and the checker work are out. | Pass |
| VI. Backend services | Write: `Last-Modified`, `Retry-After` and mail dates, tokens, webhook delivery and receipt, CSV exports and imports, mail templates. Review: one constant-time webhook check instead of one per program. Operate: lossy decoding of what other services send. | Pass |
| C rules | `__bytes_lossy` decodes into a builder and allocates once at the end, as `__text_of_bytes` does; zero warnings. | Pass |

Re-checked after design: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/117-std-second-batch/
├── spec.md, plan.md, research.md, quickstart.md
├── contracts/functions.md
└── checklists/requirements.md
```

### Source Code (repository root)

```text
std/time.vo        # http_date, parse_http_date, mail_date, weekday_name, month_name, ago
std/crypto.vo      # sha256_hex, random_token, same_text
std/bytes.vo       # to_text_lossy, from_latin1, without_bom
std/math.vo        # floor_div, floor_mod
std/json.vo        # quote, encode
std/security.vo    # sign_webhook, check_webhook
std/csv.vo         # new: parse, write
std/text.vo        # fill
src/bytes.c        # bytes_lossy (WHATWG UTF-8 decoding with U+FFFD)
src/vo.h, src/check_expr.c, src/rt_call.c   # builtin 148
src/doc.c, Makefile                          # std.csv
tests/cases/library/{dates_text,small_helpers,webhooks,csv_fill}.* (+ R0012 cases)
tests/std_batch.py, tools/quick.sh
docs/reference.md (std.csv row, cuts), CHANGELOG.md, site/docs/guide/standard-library.md
```

**Structure Decision**: one new std file (`csv.vo`). Everything else is appended to the module it
belongs in.

## Complexity Tracking

No violations.
