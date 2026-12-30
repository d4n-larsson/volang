# Results

2026-12-30. `std.crypto.seal` and `unseal` are built as D1 to D7 say, on Monocypher's `crypto_aead_lock` and `crypto_aead_unlock`.

| | Result |
|---|---|
| SC-001 | No difference: 11 of Project Wycheproof's vectors (7 valid, 4 invalid) in `tests/cases/crypto/seal_test.vo`; 1,000 random values each way against an implementation in `tests/crypto_vectors.py`, on x86-64, and on aarch64 and riscv64 under qemu |
| SC-002 | 100,000 values changed at random, a quarter of them also cut short: all refused, natively and in the ASan and UBSan build, with no report |
| SC-003 | **Missed by three lines**: 23 added or changed lines in a copy of kvitter, against 20. 18 are in the program, 2 in the tests' set-up, 3 in the deployment files (a new variable for the key). Its 161 tests pass, and a check added to the copy shows the column no longer holds the secret |

- **The vectors.** A context is text, and most published vectors have additional data that is not. The draft's own (section
  2.2.1 and appendix A.3.1) therefore check the Python implementation, which the random values are then compared with.
- **FR-003.** The C code makes no copy of the key or the plain data: Monocypher reads the program's values and writes into the result.
  It wipes what it derives from the key. Nothing is decrypted before the tag is checked.
- **Where the arguments can be written out**: a value of type `bytes` shows its first 32 bytes, so a whole key, in a
  runtime error's trace, in `--trace` output and in a failed `expect_eq`. That is so for `std.crypto`'s other secrets
  too, and is in `docs/security.md`. A recording has the nonces but neither argument.
- **kvitter itself is unchanged.** To take this up it also needs a one-time command that seals the secrets already stored,
  which SQL migrations cannot do.
