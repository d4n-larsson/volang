# Contract: `bytes.from_gzip` (spec 085)

```text
# The bytes gzip data b holds (one or more members, RFC 1952), at most max of them; err("invalid gzip: REASON") when b is not gzip, is damaged, or holds more than max bytes.
#     from_gzip(GZ_OF_HI, 10) == ok(from_text("hi")) is true     (GZ_OF_HI: from_base64 of a literal)
export fn from_gzip(b: bytes, max_bytes: int) -> result[bytes]
```

| Input | Result |
|---|---|
| gzip whose original is ≤ max bytes | `ok(original)` |
| several members | `ok(originals joined)` |
| original > max | `err("invalid gzip: more than MAX bytes")` |
| max < 0 | `err("invalid gzip: the maximum is negative")` |
| empty, not gzip, damaged header | `err("invalid gzip: the gzip header is damaged")` |
| method not DEFLATE, reserved flags | `err("invalid gzip: the gzip file uses a method vo does not read")` |
| cut short | `err("invalid gzip: the compressed data ends early")` or `"... the gzip file ends early"` |
| CRC-32 / length wrong | `err("invalid gzip: the gzip checksum does not match: the file is damaged")` / `"... length ..."` |
| bad block | `err("invalid gzip: the compressed data is damaged (...)")` |

No effect. Deterministic. Never a runtime error for any input (R-codes only for memory exhaustion of
the result, as any allocation).
