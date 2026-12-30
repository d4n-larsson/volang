# Monocypher 4.0.2 (vendored)

Pinned by `tools/vendor_monocypher.sh 4.0.2 bf275d4c53ff94af6cdc723a4e002e9f080f4d1436c86c76bb37870b34807f1d7b32331d8ff8a1aeb369e946f3769021e03e63efac25b82efc5abf54dc084714` (spec 126).

- Source: <https://monocypher.org/download/monocypher-4.0.2.tar.gz> (the same archive as the GitHub release LoupVaillant/Monocypher 4.0.2)
- Archive SHA-512 (as published next to it on monocypher.org): `bf275d4c53ff94af6cdc723a4e002e9f080f4d1436c86c76bb37870b34807f1d7b32331d8ff8a1aeb369e946f3769021e03e63efac25b82efc5abf54dc084714`
- License: CC0-1.0 (public domain dedication), or BSD-2-Clause at the user's choice; vo uses CC0.
  See `LICENCE.md`.
- Used for: Ed25519 (RFC 8032) signing in std.crypto, through `crypto_ed25519_key_pair`,
  `crypto_ed25519_sign` and `crypto_ed25519_check`; and XChaCha20-Poly1305 for `seal` and `unseal`
  (spec 150), through `crypto_aead_lock` and `crypto_aead_unlock` (src/crypto.c). The rest of the
  library is compiled but not called.
- Security: <https://monocypher.org/> and the GitHub releases; a release that fixes a vulnerability
  is applied in the spec cycle in which it appears (constitution, Implementation Constraints).

## Kept files (unmodified)

`monocypher-ed25519.c` and `.h` come from `src/optional/`; the others from `src/` and the top.

- `monocypher.c` sha256 afe2b098c8569577a84488e0b98d276d1fba6506adea68bb9241a52111734c59
- `monocypher.h` sha256 f78bb31255cfb7beba66afd2137f5194c8a025cf40488b6cc1e295234d43f374
- `monocypher-ed25519.c` sha256 7c9b16056cbd27521919e8a6f56a228808b9e718afc42e3d33f28c08e5abdee2
- `monocypher-ed25519.h` sha256 bd546edcd468d64e28caa3dbf4b1d6bfad7435c0ce994723fd81aae26405121b
- `LICENCE.md` sha256 5f8360e4c06ddcc584bdb4b210c6af824c4bb301e6a9a521869b6d90795ca4b3
