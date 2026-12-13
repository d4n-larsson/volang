# Research: SHA-1, HMAC-SHA1 and base32

## R1. SHA-1 and HMAC-SHA1 are two builtins over `src/sha1.c`

**Decision.** Builtins 146 `__sha1(b) -> bytes` (signature `y>y`) and 147 `__hmac_sha1(key, message) ->
bytes` (`yy>y`), the same shapes as 103 and 104 (`__sha256`, `__hmac_sha256`).
- They are implemented in `src/crypto.c`, beside `crypto_sha256` and `crypto_hmac`, through
  `sha1_start`, `sha1_add` and `sha1_end` (`src/sha1.c`, spec 061).
- HMAC follows RFC 2104 with a 64-byte block:
  - a key longer than 64 bytes is replaced by its SHA-1;
  - the key is zero-padded to 64 bytes;
  - the result is the inner hash over `key ^ 0x36…` and the message, then the outer hash over
    `key ^ 0x5c…` and the inner digest.
- `std/crypto.vo` gains `sha1` and `hmac_sha1`, whose doc comments say what SHA-1 is for (spec FR-001).

**Why.**
- The hash is already in the binary, used by git package fetching and the WebSocket handshake, so the
  new code is about 30 lines of C.
- Two typed builtins with existing signature letters need no loose typing and no new letters.
- The WebSocket and git uses keep calling `sha1_*` directly, so nothing they do changes (SC-004).

**Considered.**
- SHA-1 in vo, as kvitter wrote it: about 100 times slower, and it is the code the spec retires.
- One builtin with an op: it saves one table entry, but needs loose typing.

## R2. base32 is vo in std.bytes

**Decision.** `to_base32` and `from_base32` are written in vo at the end of `std/bytes.vo`.
- **Encoding:** 5 bytes at a time become 8 characters, and a final partial group becomes 2, 4, 5 or 7
  characters (for 1, 2, 3 or 4 bytes), unpadded. `bits.shift_*` and `bits.bit_*` are not needed:
  integer division and remainder by powers of two do it on bytes 0–255.
- **Decoding:**
  - remove a trailing run of `=`;
  - map each character, upper or lower case, to 0–31, else give the position err;
  - refuse a last-group length of 1, 3 or 6;
  - refuse non-zero unused bits in the last character (`not canonical`);
  - the padding length must be what the group needs (0, or a total length that is a multiple of 8).

**Why.**
- Secrets are 10 to 32 bytes, so speed does not matter, and vo keeps the rules readable.
- base64url is in vo for the same reason (spec 088).

**Considered.** A builtin beside `__bytes_b64`: faster, but C for a few hundred bytes per sign-in.

**Errs:** in std.bytes's form, `invalid base32: S; REASON`, through the file's existing `invalid()`
helper, if it has one (spec 088 used it for base64url). The reasons are `not base32 at position N`,
`wrong padding`, `wrong length` and `not canonical`.

## R3. Tests

- **Golden cases:**
  - `tests/cases/library/sha1_hmac` (`run {}`):
    - FIPS 180-4 `"abc"`, the empty input, and the 56-byte message;
    - the seven RFC 2202 cases, case 6 and 7 with an 80-byte key;
    - the RFC 6238 vector at 59 s (8 digits) and kvitter's `code_at` example (step 1), each computed
      by a short vo TOTP inside the case.
  - `tests/cases/library/base32` (`run {}`): the RFC 4648 table, padded and lower-case input, and
    every err.
- **The script:** a group `sha1` in a new `tests/crypto_batch.py`, or added to `tests/std_batch.py`
  (simpler: a group there). It covers 10,000 random inputs against `hashlib.sha1`, `hmac.new(...,
  sha1)` and `base64.b32encode(...).rstrip(b"=")`, plus round trips (SC-003).
- **Unchanged behaviour:** the existing WebSocket and git cases, which `make test` runs, show it
  (SC-004).
- **GC:** `__sha1` and `__hmac_sha1` allocate only the result `Str`, after hashing into a stack buffer,
  so nothing needs rooting (as `crypto_sha256`). A stress run at interval 1 on the two new cases
  checks it.

## R4. The reference

No change. The std.crypto row names `sha256` and `hmac_sha256` as examples of what the module holds,
and std.bytes's row names "hex and base64". `vo doc` lists the new functions, as spec 088 did for
base64url.
