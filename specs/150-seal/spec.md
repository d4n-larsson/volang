# Feature Specification: encrypting data

**Created**: 2026-12-30

**Status**: Implemented ([results](results.md))

**Input**: the comparison of vo's library with other languages (2026-12-30). `std.crypto` has hashes, HMAC, passwords
and signatures, but nothing that keeps data secret. Spec 035 left encryption out on purpose; this reverses that. A
program in hand has the gap: kvitter keeps its two-factor secrets as text, and `src/twofactor.vo` marks that as a
shortcut, to be closed by encrypting them if the database is ever shared.

How it serves Principle VI: services keep other people's secrets, such as OAuth refresh tokens, TOTP secrets and API
keys for integrations. Without encryption they lie in the database as text, or an agent writes a cipher by hand.

## Decisions for review

- **D1. Two functions, no choices.**
  - `crypto.seal(key, plain, context) -> bytes uses entropy`
  - `crypto.unseal(key, sealed, context) -> result[bytes]`

  No modes, nonces or tags in the program's hands, since those are what programs get wrong. `unseal` rather than `open`,
  which is a file or database elsewhere in std.
- **D2. XChaCha20-Poly1305, from Monocypher.** It is already vendored and linked (spec 126), so it adds little to the
  executable. Its 24-byte nonce can be drawn at random for every message with no practical risk of a repeat. AES-GCM was
  rejected: its 12-byte nonce limits how many messages a key may encrypt at random, and a repeat is fatal.
- **D3. `context` is authenticated, not encrypted**, and is required: `"users/42/totp"`, for example. A sealed value
  moved to another row then fails to open. An empty context is allowed but must be written.
- **D4. The key is 32 random bytes** (`requires`, R0012 otherwise), from `random_bytes(32)`. A password is not a key;
  the documentation says so. Deriving a key from a password is out of scope.
- **D5. The sealed form is documented and begins with a version byte**: version, nonce, tag, encrypted text. It is 41
  bytes longer than the plain data. A later algorithm gets another version, and old data still opens.
- **D6. One error: `err("cannot unseal")`**, whether the key, the context or the data is wrong, or the data is too short.
  Telling them apart helps only an attacker.
- **D7. Changing keys** is a program's loop: try the new key, then the old. The documentation shows it. Key identifiers
  and key services are out of scope.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A secret in the database is useless without the key (Priority: P1)

1. **Given** a key and a context, **when** data is sealed and unsealed, **then** it is the same, for empty data and for
   16 MiB.
2. **Given** the same data sealed twice, **then** the two results differ.
3. **Given** a sealed value, **when** any one bit is changed, it is cut short, or the key or context differs, **then**
   the result is `err("cannot unseal")`.

### User Story 2 - Other programs can read it (Priority: P2)

1. **Given** the documented form, **when** another implementation of XChaCha20-Poly1305 opens it, **then** it gets the
   data, and the reverse.

### Edge Cases

- **An unknown version byte**: `err("cannot unseal")`.
- **A key of another length**: R0012, for both functions; only a program's own key gets there.
- **Tests**: `seal` uses `entropy`, so a test handles it as it does `random_bytes`.
- **Recordings and traces**: keys and plain data are treated as `std.crypto`'s other secrets are; the plan lists every
  place where the two builtins' arguments could be written out.
- **What sealing doesn't hide**: the length of the data, and that a value was replaced by an older one sealed for the
  same context. Both are documented.

## Requirements *(mandatory)*

- **FR-001**: D1 to D6 in `std/crypto.vo`, with golden cases for the scenarios and edge cases.
- **FR-002**: Published XChaCha20-Poly1305 test vectors, their expected values written from the source and not from a
  run, and random comparisons with an independent implementation in `tests/crypto_vectors.py`.
- **FR-003**: The key and unencrypted copies made by the C code are wiped before it returns.
- **FR-004**: `third_party/monocypher/VENDOR.md` names the new use; `docs/security.md`, the site's guide, the CHANGELOG.
  Any tokens in the reference are paid for by shortening other text.

## Success Criteria *(mandatory)*

- **SC-001**: No difference from the vectors, nor from the independent implementation in 1,000 random cases, on all
  three platforms.
- **SC-002**: 100,000 changed sealed values, mutated at random, are all refused, with no sanitizer report.
- **SC-003**: In a copy of kvitter, the TOTP secrets are sealed with at most 20 changed lines outside the migration.

## Assumptions

- Encrypting streams or files larger than memory, public-key encryption and AES for other systems' formats are out of
  scope.
- Where the program gets its key (`env`, a file) is its own matter.
