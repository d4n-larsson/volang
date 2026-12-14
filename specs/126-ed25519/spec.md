# Feature Specification: Ed25519 signatures in std.crypto

**Feature Branch**: `126-ed25519`

**Created**: 2026-12-14

**Status**: Implemented (2026-12-14; not released)

**Input**: svorm (the voswarm experiment) is adding live shares: one owner publishes a folder and any number
of readers follow it. The owner signs each new version of the folder's index, and the tracker and the readers
check the signature before they store or apply it. std.crypto has hashes, HMAC, passwords and random bytes,
and no public-key signature. An HMAC doesn't work here, because each reader would hold the key and could forge
an update.

## Decisions

- **D1. Ed25519 (RFC 8032), in four functions.**
  - `ed25519_keypair() -> KeyPair uses entropy`, where `KeyPair` is `{ public: bytes; secret: bytes }`.
  - `ed25519_sign(secret, message) -> bytes`
  - `ed25519_verify(public, message, signature) -> bool`
  - `ed25519_public(secret) -> bytes`

  These are the names svorm proposed, plus `ed25519_public`, for a program that stores only the secret (as
  OpenSSH, minisign and Go's `ed25519.PrivateKey.Public` do). Ed25519 is the usual choice: small keys and
  signatures (32 and 64 bytes), deterministic signing, and no parameters to get wrong. ECDSA was rejected
  because its signing needs a random nonce per signature, which is a failure mode with no benefit here.
- **D2. The secret is the 32-byte seed** (RFC 8032's "private key"), not the 64-byte expanded form. It is what
  other implementations import and export, and the expanded key is derived from it on each call and wiped.
  Only `ed25519_keypair` draws entropy, through `random_bytes(32)`, so `vo test` and recordings treat it as
  they treat every secret. Signing and verifying are pure.
- **D3. Malformed input.** `ed25519_verify` answers `false`, never an error, for a key that is not 32 bytes or
  not a curve point, a signature that is not 64 bytes or has a non-canonical S, and any change to the message.
  A verifier is given untrusted bytes, and a `bool` can't be ignored the way an unchecked result can.
  `ed25519_sign` and `ed25519_public` take a secret of 32 bytes (`requires`, R0012 otherwise). Only a program's
  own stored secret reaches them, so a wrong length is a bug.
- **D4. The code is Monocypher 4.0.2, vendored.** The vendored Mbed TLS / TF-PSA-Crypto implements X25519 and
  SHA-512, but not EdDSA. Monocypher is:
  - small: two files for the core and two for Ed25519 with its SHA-512;
  - CC0 or BSD-2-Clause;
  - constant-time;
  - audited (Cure53, 2017);
  - free of any dependency beyond `<stddef.h>` and `<stdint.h>`.

  Writing the curve arithmetic ourselves was rejected for signing code. Per the constitution
  (Implementation Constraints), the files are kept unmodified under `third_party/monocypher`, and
  `tools/vendor_monocypher.sh` fetches them, checks the archive's published SHA-512 and records each file's
  SHA-256 in `VENDOR.md`. `make lint` verifies them. They are built freestanding with their upstream
  warnings, as SQLite is. The rest of the library (X25519, ChaCha20, Argon2) is linked but not called, and
  adds 49 KB to the executable.

## User Scenarios & Testing

1. The RFC 8032 section 7.1 vectors (TEST 1, 2 and 3) give the published public keys and signatures, and each
   signature verifies. With one byte added to the message, it doesn't.
2. A new key pair signs a message, and the signature verifies under its public key, but not for another message.
3. `ed25519_verify` with a 5-byte key or a 3-byte signature is `false`.
4. `ed25519_sign` with a 9-byte secret is R0012.
5. The results agree with RFC 8032's own reference algorithm (section 6) on random secrets and messages:
   - the public key and the signature;
   - verify on the signature, a changed message, a changed signature byte, and random 32-byte keys.

## Requirements

- **FR-001**: the functions of D1 to D3 in `std/crypto.vo`, over three builtins (`__ed25519_public`,
  `__ed25519_sign` and `__ed25519_verify`, ids 152 to 154) in `src/crypto.c`.
- **FR-002**: D4's vendored files, the vendor script, the Makefile rules and the lint check.
- **FR-003**: CHANGELOG, the README's license note, and the std.crypto section of the site's standard library
  guide.

## Success Criteria

- **SC-001**: scenarios 1 and 4 are golden cases (`tests/cases/crypto/ed25519`, `ed25519_short`), scenarios 2 and
  3 are doc examples, and scenario 5 is part of `tests/crypto_vectors.py` (60 random cases), all in `make test`.
- **SC-002**: identical results on x86-64, AArch64 and RISC-V 64.
- **SC-003**: svorm's tracker and readers check signed indexes with `ed25519_verify`.

## Results (2026-12-14)

- RFC 8032 TEST 1, 2 and 3 give the published keys and signatures. The expected output was written from the
  RFC, not accepted from a run.
- `tests/crypto_vectors.py` checks 60 random secrets against the RFC's section 6 algorithm, written into the
  test, and finds 0 differences:
  - each public key and signature is identical;
  - verify agrees on the signature, a changed message, a changed signature bit and a random key.

  It gives the same result natively, under ASan/UBSan (`INSTRUMENTED=1`), and on AArch64 and RISC-V 64 under
  qemu. Python's `cryptography` package, run by hand, gives the same public key for the doc example's secret.
- The cases pass GC stress at interval 1, and `make lint` is clean on three architectures, including the
  vendored files' checksums.
- The executable grows by 49 KB (Monocypher's object code, of which Ed25519 uses a part).
