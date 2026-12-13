# Quickstart: validating spec 116

```sh
make quick AREA=crypto,bytes
tests/run.sh tests/cases/library/sha1_hmac tests/cases/library/base32
python3 tests/std_batch.py --group crypto      # 10,000 inputs against hashlib, hmac, base64
tests/run.sh --stress 1 tests/cases/library/sha1_hmac tests/cases/library/base32
make test
```

**Expected:**
- **FIPS and RFC vectors:** they all match. `to_hex(crypto.sha1(from_text("abc")))` is
  `a9993e364706816aba3e25717850c26c9cd0d89d`.
- **TOTP:** the RFC 6238 vector at 59 s gives `94287082`.
- **base32:** `to_base32(from_text("foobar"))` is `MZXW6YTBOI`, and `from_base32("mzxw6ytboi")` reads it
  back.
- **The script group:** 0 failures.
- **WebSocket and git package cases:** unchanged.
