---

description: "Task list for vo-lang spec 116: SHA-1, HMAC-SHA1 and base32"
---

# Tasks: SHA-1, HMAC-SHA1 and base32

**Input**: design documents in `specs/116-sha1-base32/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R4), contracts/functions.md, quickstart.md

**Tests**: required (constitution IV). Each story's golden case and script group land first and
fail.

**Organization**:
- There is no setup or foundational phase: the two stories touch different files and share only
  `tests/std_batch.py`.
- US1 (P1): `sha1` and `hmac_sha1`. US2 (P1): base32.
- Each story is one change: tests, code, docs, then `make test` once.

## Conventions

- **Surface:** exactly `contracts/functions.md`; decisions are in research.md.
- **Where new items go:** new exported items go at the end of `std/crypto.vo` and `std/bytes.vo`, so
  no trace line moves.
- **Doc comments:** house style, with `#     EXPR is VALUE` examples, which `vo test` runs.
- **Golden cases:** `tests/cases/library/<name>.{vo,cmd,out,code}`, `run {}`. Write the expected
  output from the RFCs' published values, not from a run.
- **Testing:** `make quick AREA=crypto,bytes` between edits; `make test` once per story; never two
  suites at once.
- **Commits:** only when the user asks.

---

## Phase 1: User Story 1 - Two-factor codes without hand-written hashing (Priority: P1) 🎯 MVP

**Goal**: `crypto.sha1` and `crypto.hmac_sha1`.

**Independent Test**: `tests/cases/library/sha1_hmac`, and `tests/std_batch.py --group crypto` (its
SHA-1 and HMAC part).

- [X] T001 [P] [US1] Create `tests/cases/library/sha1_hmac.{vo,cmd,out,code}`.
  - **SHA-1:** `to_hex(crypto.sha1(...))` for:
    - `"abc"`: `a9993e364706816aba3e25717850c26c9cd0d89d`;
    - `""`: `da39a3ee5e6b4b0d3255bfef95601890afd80709`;
    - `"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"`:
      `84983e441c3bd26ebaae4aa1f95129e5e54670f1`.
  - **HMAC-SHA1:** `to_hex(crypto.hmac_sha1(key, data))` for the seven test cases of RFC 2202
    section 3, copied with their keys and data, including the 80-byte keys of cases 6 and 7.
  - **TOTP:** a private `totp(secret: bytes, counter: int, digits: int) -> str` in the case, about 15
    lines of vo: the counter as 8 big-endian bytes, `hmac_sha1`, dynamic truncation, `% 10^digits`,
    zero-padded. It prints:
    - the RFC 6238 vector, secret `"12345678901234567890"`, T = 59 / 30 = 1, 8 digits: `94287082`;
    - kvitter's example from `../kvitter/src/totp.vo`, `code_at(..., 1)`, 6 digits: `287082` (SC-001).
- [X] T002 [P] [US1] Add group `crypto` to `tests/std_batch.py` (its SHA-1 part): for 10,000 random byte
  strings of 0 to 300 bytes, and random keys of 0 to 200 bytes, `to_hex(sha1(b))` must equal
  `hashlib.sha1(b).hexdigest()`, and `to_hex(hmac_sha1(k, b))` must equal `hmac.new(k, b,
  hashlib.sha1).hexdigest()`. Inputs pass as hex lines.
- [X] T003 [US1] Run T001 and T002 and confirm they fail (E0201).
- [X] T004 [US1] Add `crypto_sha1(Str *b)` and `crypto_hmac_sha1(Str *key, Str *msg)` to `src/crypto.c`.
  - Hash with `sha1_start`, `sha1_add` and `sha1_end` into stack buffers, then return
    `str_new(d, 20)` last, so nothing needs rooting.
  - HMAC follows RFC 2104 with a 64-byte block:
    - a key over 64 bytes becomes its SHA-1;
    - zero-pad the key;
    - `inner = sha1(k ^ 0x36 || msg)`;
    - `outer = sha1(k ^ 0x5c || inner)`.
- [X] T005 [US1] Wire in the builtins.
  - `src/vo.h`: `B_SHA1 (146)` and `B_HMAC_SHA1 (147)`, with spec-116 comments, `B_LAST (147)`, and
    the prototypes.
  - `src/check_expr.c`: add `"__sha1", "__hmac_sha1", /* spec 116 */` at the end of
    `builtin_names`, `B_COUNT 147`, and `[146] = "y>y", [147] = "yy>y"`.
  - `src/rt_call.c`: append `BU_SHA1` and `BU_HMAC_SHA1` to the enum, extend the `_Static_assert`
    (`BU_HMAC_SHA1 == B_LAST`), and add dispatch cases beside `BU_SHA256`.
  - Add no `builtin_effects` entry: they are pure.
- [X] T006 [US1] Append to the end of `std/crypto.vo`:
  - `sha1(b)`, whose doc says: 20 bytes; for HMAC and formats that require SHA-1 (TOTP, older webhook
    signatures, OAuth 1.0a, git, the WebSocket handshake); `sha256` for anything new that must resist
    collisions. Example: `to_hex(sha1(from_text("abc"))) is "a999…"`.
  - `hmac_sha1(key, message)`, with the same caution and an RFC 2202 example.
- [X] T007 [US1] Add `library` and `std_batch.py --group crypto --quick` to the `crypto` area of
  `tools/quick.sh`. Run `make quick AREA=crypto`, then `tests/run.sh --stress 1
  tests/cases/library/sha1_hmac`, then `make test` once. The WebSocket and package cases must be
  unchanged (SC-004).

**Checkpoint**: two-factor codes need no hand-written hashing.

---

## Phase 2: User Story 2 - Base32 secrets (Priority: P1)

**Goal**: `bytes.to_base32` and `bytes.from_base32`.

**Independent Test**: `tests/cases/library/base32` and the base32 part of `std_batch.py --group
crypto`.

- [X] T008 [P] [US2] Create `tests/cases/library/base32.{vo,cmd,out,code}`.
  - **The RFC 4648 table:** `to_base32` of `""`, `f`, `fo`, `foo`, `foob`, `fooba` and `foobar` gives
    `""`, `MY`, `MZXQ`, `MZXW6`, `MZXW6YQ`, `MZXW6YTB` and `MZXW6YTBOI`, and each is read back.
  - **Accepted forms:**
    - padded input (`MY======`, `MZXW6YQ=`, `MZXW6YTBOI======`);
    - lower case (`mzxw6ytboi`);
    - mixed case (`MzXw6`).
  - **Errs:**
    - `MZXW6YQ1` and `MZ XW` give `not base32 at position 7` and `at position 2`;
    - `M=ZXW6` and `MZXW6YQ==` give `wrong padding`;
    - `M` and `MZX` give `wrong length`;
    - `MZ`, where `Z`'s low bits are set, gives `not canonical`. Work the canonical form of one byte
      out from the RFC: `f` is `MY`; `MZ` decodes to the same byte with unused bits set.
  - **Round trip:** a 20-byte secret from `crypto.random_bytes` under `vo test`'s fixed entropy,
    through `to_base32` and `from_base32`. Or skip entropy and use a fixed 20-byte value, to keep the
    case free of effects.
- [X] T009 [P] [US2] Extend group `crypto` in `tests/std_batch.py`: for the same 10,000 random byte
  strings, `to_base32` must equal `base64.b32encode(b).rstrip(b"=")`, and `from_base32` of it, and of
  its lower-case form, must give the bytes back.
- [X] T010 [US2] Run T008 and T009 and confirm they fail (E0201).
- [X] T011 [US2] Append `to_base32` and `from_base32` to the end of `std/bytes.vo` (research R2).
  - Use `to_ints`/`from_ints`, groups of 5 bytes to 8 characters, and the alphabet
    `"ABCDEFGHIJKLMNOPQRSTUVWXYZ234567"` as a const.
  - Errs go through the existing `fn invalid(r, kind, s)` with `kind` `"base32"`, so they read
    `invalid base32: S; REASON`.
  - The doc comment of `from_base32` says that a secret shown with spaces is cleaned first,
    `text.replace(s, " ", "")`.
- [X] T012 [US2] Add `library` and `std_batch.py --group crypto --quick` to the `bytes` area of
  `tools/quick.sh`. Run `make quick AREA=bytes`, then `make test` once.

**Checkpoint**: base32 secrets in std.

---

## Phase 3: Polish & Cross-Cutting Concerns

- [X] T013 [P] Add a `CHANGELOG.md` `## Unreleased` line for `crypto.sha1`, `hmac_sha1` and
  `bytes.to_base32`/`from_base32` (spec 116).
- [X] T014 [P] Update `site/docs/guide/standard-library.md`: one sentence each in the std.crypto
  section (SHA-1 and HMAC-SHA1, and what for) and the std.bytes section (base32 for authenticator
  secrets). Run `python3 tests/site_examples.py`.
- [X] T015 Update the feedback doc `docs/reports/feedback-std-sweep-2026-12-13.md`: row 10 becomes "done
  (spec 116; TOTP not yet)".
- [X] T016 Write `specs/116-sha1-base32/results.md` and set spec.md to Implemented.

---

## Dependencies & Execution Order

- US1 and US2 are independent, but both extend `tests/std_batch.py`'s `crypto` group: write US1's part
  first.
- Within a story: tests (they must fail), then code, then wiring, then quick, stress and test.
- Polish comes after both stories.

## Parallel Examples

```text
US1: T001 + T002 together
US2: T008 + T009 together
Polish: T013 + T014 together
```

## Implementation Strategy

- **MVP:** US1. It retires kvitter's hand-written SHA-1 and HMAC.
- **Then US2:** small, and it completes what TOTP needs.
- **Not in this spec:** TOTP itself (`totp_code`, `totp_check`, `otpauth_uri`) is the next spec if a
  second program wants it. The golden case's 15-line `totp` shows the size.
