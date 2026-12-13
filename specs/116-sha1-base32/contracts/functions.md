# Contract: new std items

## std.crypto

```vo
export fn sha1(b: bytes) -> bytes                         # 20 bytes (FIPS 180-4)
export fn hmac_sha1(key: bytes, message: bytes) -> bytes  # 20 bytes (RFC 2104)
```

Builtins, std-only: `__sha1(b)` is 146 (`y>y`) and `__hmac_sha1(key, message)` is 147 (`yy>y`). Both
are pure.

## std.bytes

```vo
export fn to_base32(b: bytes) -> str             # RFC 4648 section 6, upper case, unpadded
export fn from_base32(s: str) -> result[bytes]   # either case, padding optional, strict
```

The errs are `invalid base32: S; not base32 at position N`, `invalid base32: S; wrong padding`,
`invalid base32: S; wrong length` and `invalid base32: S; not canonical`.

## Language reference

No change.
