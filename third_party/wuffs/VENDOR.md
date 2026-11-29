# Wuffs v0.4.0-alpha.12 (vendored)

Pinned by `tools/vendor_wuffs.sh v0.4.0-alpha.12 7f70dda95c77b10c087c0908790837b5e9c15713` (spec 068 research R1).

- Source: <https://github.com/google/wuffs>, `release/c/wuffs-v0.4.c`
- Tag `v0.4.0-alpha.12`, commit `7f70dda95c77b10c087c0908790837b5e9c15713`; the file's own version string is `0.4.0-alpha.12+4048.20261020`.
  The 0.4 line has no stable release yet (0.3, the stable line, has no JPEG decoder), so the pin
  is a tag and its commit (constitution, Implementation Constraints).
- License: Apache-2.0 or MIT, at the user's choice (`LICENSE`, `LICENSE-APACHE`, `LICENSE-MIT`).
- Security fixes: <https://github.com/google/wuffs/releases> and the repository's commit log; a
  release that fixes a vulnerability in the JPEG, PNG, zlib or deflate decoders is applied in the
  spec cycle in which it appears.

## Kept files (unmodified)

- `wuffs-v0.4.c` sha256 458066457347bd6d9bc3c906aa8292bea4488577727569ddd9436fdd89d5f04d
- `LICENSE` sha256 f8ac2c75e7f629a87565c80d61ff9fe5aa15cdea0bda997d52a4dc13fdbd19cb
- `LICENSE-APACHE` sha256 0d542e0c8804e39aa7f37eb00da5a762149dc682d7829451287e11b938e94594
- `LICENSE-MIT` sha256 bb811a4b485eac3caeb8bdc58bbafb355fbcb6116010a7ea9179e5c70b0bc878

## Compile options

The macros at the top of `src/image_wuffs.c`: static functions, no CPU-specific code, the
modules ADLER32, BASE, CRC32, DEFLATE, JPEG, PNG and ZLIB, and the destination pixel formats RGB
and RGBA (not premultiplied) only. Built with `IMG_FLAGS` in the Makefile.
