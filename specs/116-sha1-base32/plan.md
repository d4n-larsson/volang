# Implementation Plan: SHA-1, HMAC-SHA1 and base32

**Branch**: `116-sha1-base32` | **Date**: 2026-12-13 | **Spec**: [spec.md](spec.md)

## Summary

The batch adds:
- `crypto.sha1` and `crypto.hmac_sha1`, two builtins over the SHA-1 the toolchain already holds
  (`src/sha1.c`);
- `bytes.to_base32` and `bytes.from_base32`, in vo.

There is no new module, effect or reference text. kvitter's 270 lines of hand-written SHA-1, HMAC and
base32 become std calls.

Decisions are in [research.md](research.md) (R1–R4), and the surface is in
[contracts/functions.md](contracts/functions.md).

## Technical Context

**Language/Version**: C11 for two builtins in `src/crypto.c`; vo for `std/crypto.vo` and `std/bytes.vo`

**Primary Dependencies**: none new; `src/sha1.c` (spec 061)

**Storage**: N/A

**Testing**:
- golden cases `library/sha1_hmac` and `library/base32`;
- an `std_batch.py` group `crypto` against Python's `hashlib`, `hmac` and `base64`;
- `make quick AREA=crypto,bytes`, then `make test`;
- stress at interval 1 on the new cases.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64

**Project Type**: compiler/toolchain and standard library

**Performance Goals**: SHA-1 at the speed of the existing C, which is megabytes per millisecond;
base32 linear and fast enough for secrets.

**Constraints**: the reference stays at ~15,199 of 15,200 tokens (no change); the WebSocket handshake and
git fetching are unchanged.

**Scale/Scope**:
- about 40 lines of C and 4 table entries;
- about 90 lines of vo;
- 2 golden cases and 1 script group.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | The names and shapes mirror `sha256`, `hmac_sha256` and `to_base64url`. One function per need. | Pass |
| II. Machine-readable feedback | No new codes. base32's errs use std.bytes's `invalid X: S; reason` form. | Pass |
| III. Determinism | Pure functions, the same on every platform (integer-only). | Pass |
| IV. Test-first | Both golden cases land first and fail with E0201. | Pass |
| V. Minimal surface | Four functions. No new hash code (R1). No reference words. TOTP is left out until a second program needs it. | Pass |
| VI. Backend services | Write: two-factor sign-in, older webhook signatures (HMAC-SHA1) and OAuth 1.0a, without hand-written crypto. Review: one audited HMAC instead of kvitter's 270 lines in a sign-in path. | Pass |
| C rules | `crypto_sha1` and `crypto_hmac_sha1` hash into stack buffers and allocate the result last, as `crypto_sha256` does; zero warnings. | Pass |

Re-checked after design: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/116-sha1-base32/
├── spec.md, plan.md, research.md, quickstart.md
├── contracts/functions.md
└── checklists/requirements.md
```

### Source Code (repository root)

```text
src/crypto.c            # crypto_sha1, crypto_hmac_sha1 (RFC 2104 over sha1_*)
src/vo.h                # B_SHA1 (146), B_HMAC_SHA1 (147), B_LAST, prototypes
src/check_expr.c        # names, [146] = "y>y", [147] = "yy>y", B_COUNT
src/rt_call.c           # BU_SHA1, BU_HMAC_SHA1, dispatch, static assert
std/crypto.vo           # sha1, hmac_sha1 (end of file)
std/bytes.vo            # to_base32, from_base32 (end of file)
tests/cases/library/{sha1_hmac,base32}.*
tests/std_batch.py      # group crypto
tools/quick.sh          # the crypto and bytes areas run library/ and the group
CHANGELOG.md, site/docs/guide/standard-library.md (the std.crypto and std.bytes sections)
```

**Structure Decision**: no new files in `src/` or `std/`. Everything sits beside its SHA-256 and base64
counterparts.

## Complexity Tracking

No violations.
