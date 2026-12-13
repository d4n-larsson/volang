# Results: SHA-1, HMAC-SHA1 and base32

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-13

## What shipped

- **std.crypto:** `sha1` and `hmac_sha1`.
  - They are builtins 146 `__sha1` and 147 `__hmac_sha1`, in `src/crypto.c` over the existing
    `src/sha1.c`.
  - HMAC follows RFC 2104: a key over 64 bytes is hashed first.
  - Both hash into stack buffers and allocate the result last, so nothing needs rooting.
  - Their doc comments say what SHA-1 is for.
- **std.bytes:** `to_base32` (upper case, unpadded) and `from_base32` (either case, padding optional,
  strict), in vo.

## Measured

| Criterion | Result |
|---|---|
| SC-001 kvitter's functions | `library/sha1_hmac` computes kvitter's `code_at(..., 1)` example, `287082`, with a 15-line vo TOTP over `hmac_sha1`. `library/base32` round-trips the RFC 6238 secret. |
| SC-002 vectors | FIPS 180-4 (`abc`, the empty input, the 448-bit message), all seven RFC 2202 cases, the RFC 6238 vector (`94287082`), and the RFC 4648 base32 table, padded and unpadded. |
| SC-003 random inputs | `std_batch.py --group crypto`: 10,000 byte strings of 0–300 bytes with keys of 0–200 bytes. `sha1` and `hmac_sha1` equal `hashlib` and `hmac`; `to_base32` equals `base64.b32encode` without `=`; `from_base32` reads it back, upper and lower case. 0 failures. |
| SC-004 nothing else changes | Only the `vo doc` listings of std.crypto and std.bytes grew (`crypto/doc`, `doc/bytes_module`). The WebSocket and package cases pass unchanged. |

**GC stress** at interval 1 passes on both new cases.

## Notes

- **Errs:** `from_base32` builds them with a small `base32_err`, not std.bytes's `invalid()`, which wraps
  a builtin's `result`. The form is the same: `invalid base32: S; REASON`.
- **The script group:** one `crypto` group in `tests/std_batch.py` covers both stories (tasks T002 and
  T009).
- **The reference:** unchanged.
