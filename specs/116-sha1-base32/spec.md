# Feature Specification: SHA-1, HMAC-SHA1 and base32

**Feature Branch**: `116-sha1-base32`

**Created**: 2026-12-13

**Status**: Implemented (2026-12-13; not released)

**Input**: finding 10 of `docs/reports/feedback-std-sweep-2026-12-13.md`. Two-factor codes from authenticator
apps (TOTP, RFC 6238) need HMAC-SHA1, and the apps take their shared secret in base32. std.crypto has
only SHA-256, and std.bytes has no base32. So kvitter's `src/totp.vo` writes 270 lines of SHA-1, HMAC-SHA1
and base32 by hand, on `list[int]`, in its sign-in path. Of everything the sweep found, that is the
riskiest code.

Review (2026-12-13), decisions taken by default and open to change:
- **`crypto.sha1(b)` and `crypto.hmac_sha1(key, message)`**, beside `sha256` and `hmac_sha256`, with
  the same shapes (bytes in, bytes out).
- **Their docs say what SHA-1 is for:** HMAC and formats that require it, such as TOTP, older webhook
  signatures, OAuth 1.0a, git and the WebSocket handshake. It is not for anything new that must resist
  collisions; use `sha256` there.
- **No new hash code.** The toolchain already holds a SHA-1 (`src/sha1.c`, spec 061, for git object
  names and the WebSocket handshake). These functions expose it, and HMAC is built on it as
  `hmac_sha256` is built on SHA-256.
- **`bytes.to_base32(b)` and `bytes.from_base32(s)`**, beside base64 and base64url:
  - RFC 4648 section 6, the standard alphabet `A-Z2-7`.
  - `to_base32` writes upper case **without padding**, as authenticator secrets and `otpauth://`
    URIs carry it (std's base64url is unpadded too).
  - `from_base32` reads upper or lower case, padded or not. It refuses any other character and text
    that is not canonical (non-zero unused bits), as `from_base64url` does.
  - It does not skip spaces. A secret a person typed with spaces is cleaned by the caller
    (`text.replace(s, " ", "")`); the doc comment says so.
- **Out of this spec:**
  - TOTP itself (`totp_code`, `totp_check`, `otpauth_uri`). Once these three exist, kvitter's TOTP is
    about 20 lines of vo. It is the next spec if a second program needs it.
  - base32hex, Crockford base32 and z-base-32.
  - SHA-1 for anything but these uses.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Two-factor codes without hand-written hashing (Priority: P1)

A service offers sign-in with an authenticator app. It computes the 6-digit code for a 30-second step
from the shared secret with std functions, not a SHA-1 written in vo.

**Why this priority**: hand-written crypto in a sign-in path is the risk the sweep found. The two
functions are thin over code the toolchain already has.

**Independent Test**: `tests/cases/library/sha1_hmac`.

**Acceptance Scenarios**:

1. `crypto.sha1(b)` is the 20-byte SHA-1 of `b` (FIPS 180-4). For example,
   `to_hex(sha1(from_text("abc")))` is `"a9993e364706816aba3e25717850c26c9cd0d89d"`, and the empty input
   gives `"da39a3ee5e6b4b0d3255bfef95601890afd80709"`.
2. `crypto.hmac_sha1(key, message)` is the 20-byte HMAC-SHA1 (RFC 2104) and equals the seven test
   cases of RFC 2202. A key longer than 64 bytes is hashed first.
3. The TOTP test vector of RFC 6238 (secret `"12345678901234567890"`, time 59 s, 8 digits:
   `94287082`) comes out of a few lines of vo over `hmac_sha1`. kvitter's own example (step 1, 6 digits:
   `287082`) comes out the same way.

---

### User Story 2 - Base32 secrets (Priority: P1)

A service makes a random secret, shows it to the user in base32 (in an `otpauth://` link or as text),
and reads it back.

**Why this priority**: every authenticator app takes its secret in base32.

**Independent Test**: `tests/cases/library/base32`.

**Acceptance Scenarios**:

1. `bytes.to_base32` gives the RFC 4648 test vectors without padding:

   | Input | Output |
   |---|---|
   | `""` | `""` |
   | `"f"` | `"MY"` |
   | `"fo"` | `"MZXQ"` |
   | `"foo"` | `"MZXW6"` |
   | `"foob"` | `"MZXW6YQ"` |
   | `"fooba"` | `"MZXW6YTB"` |
   | `"foobar"` | `"MZXW6YTBOI"` |

2. `bytes.from_base32` reads each of those back, and also accepts:
   - their padded forms (`"MZXW6YQ="`);
   - lower case (`"mzxw6ytboi"`).
3. `from_base32` gives an err in the form the other std.bytes decodings use:
   - a character outside the alphabet: `invalid base32: S; not base32 at position N`, for `1`, `0`,
     `8`, `9`, a space or `-`;
   - padding that is not at the end, or a wrong amount of it;
   - a length no encoding has (1, 3 or 6 characters in the last group);
   - text whose last character has unused bits set: `not canonical`.

### Edge Cases

- **Empty input:** `sha1` of empty bytes is the empty-input digest; `hmac_sha1` with an empty key or an
  empty message follows RFC 2104; `to_base32` of empty bytes is `""`, and `from_base32("")` is empty
  bytes.
- **A long input** (megabytes) hashes in one call, as `sha256` does.
- **Mixed case:** `from_base32` of mixed case (`"MzXw6"`) is accepted, because case carries no meaning
  in base32.
- **Secrets with spaces:** a secret shown in groups of four with spaces is refused until the spaces are
  removed. The doc comment shows how.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: std.crypto exports `sha1(b: bytes) -> bytes` and `hmac_sha1(key: bytes, message: bytes)
  -> bytes`, computed by the toolchain's existing SHA-1. Their doc comments say what SHA-1 may be used
  for.
- **FR-002**: std.bytes exports `to_base32(b: bytes) -> str` (upper case, unpadded) and
  `from_base32(s: str) -> result[bytes]`, with the rules and errs of User Story 2.
- **FR-003**: No new effect. The functions are pure, as `sha256` and `to_base64url` are.
- **FR-004**: Each function has a doc comment with examples that `vo test` runs. The language
  reference changes only if a module row must name them, within its budget.

### Key Entities

- None. The functions take and give `bytes` and `str`.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: kvitter's `sha1`, `hmac_sha1`, `base32` and `unbase32` (`src/totp.vo`) can each be
  replaced by a std call. A golden case shows this by reproducing kvitter's `code_at` example with std
  functions.
- **SC-002**: The FIPS 180-4 and RFC 2202 vectors pass, as do the RFC 4648 base32 vectors and the RFC 6238
  TOTP vector.
- **SC-003**: For 10,000 random byte strings, `sha1` and `hmac_sha1` (with random keys of 0 to 200 bytes)
  equal Python's `hashlib` and `hmac`, and `to_base32` equals `base64.b32encode` without `=`. Each
  string also round-trips through `from_base32`.
- **SC-004**: Every existing golden case and std behaviour is unchanged. That includes the WebSocket
  handshake and git package fetching, which use the same SHA-1.

## Assumptions

- **Unpadded output:** base32 for people and URIs is unpadded in practice (authenticator apps,
  `otpauth://`), and std's base64url sets that precedent. A caller that needs padding appends `=` up
  to a multiple of 8.
- **Strict decoding:** the decoder refuses non-canonical input, as `from_base64url` does, so a secret
  has exactly one text form.
- **No reference change:** `vo doc std.crypto` and `vo doc std.bytes` list the new functions. The
  std.crypto row names `sha256` and `hmac_sha256` as examples and need not grow.
- **SHA-1's weakness:** collisions can be found, but HMAC-SHA1 and TOTP rely on neither collision nor
  preimage resistance in the way that is broken. That is why RFC 6238 still specifies it and apps still
  use it.
