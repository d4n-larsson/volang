# Contract: new std items

```vo
# std.time
export fn http_date(ms: int) -> str
export fn parse_http_date(s: str) -> result[int]
export fn mail_date(ms: int, z: Zone) -> str
export fn weekday_name(n: int) -> str        # R0012 unless 1..7
export fn month_name(n: int) -> str          # R0012 unless 1..12
export fn ago(then_ms: int, at_ms: int) -> str

# std.crypto
export fn sha256_hex(s: str) -> str
export fn random_token(n: int) -> str uses entropy      # R0012 unless 1..1024
export fn same_text(a: str, b: str) -> bool

# std.bytes
export fn to_text_lossy(b: bytes) -> str
export fn from_latin1(b: bytes) -> str
export fn without_bom(b: bytes) -> bytes

# std.math
export fn floor_div(a: int, b: int) -> int
export fn floor_mod(a: int, b: int) -> int

# std.json
export fn quote(s: str) -> str
export fn encode[T: json](v: T) -> str

# std.security
export fn sign_webhook(secret: str, timestamp_s: int, body: bytes) -> str
export fn check_webhook(secret: str, signature: str, timestamp_s: int, body: bytes, now_s: int, tolerance_s: int) -> result[void]

# std.csv (new module)
export fn parse_csv(s: str, sep: str) -> result[list[list[str]]]   # R0012 unless sep is one character
export fn write_csv(rows: list[list[str]], sep: str) -> str        # R0012 unless sep is one character

# std.text
export fn fill_template(template: str, values: map[str, str]) -> result[str]
```

The builtin `__bytes_lossy(b) -> str` is id 148 (`y>s`), pure and std-only.

**Reference:** one row, std.csv, paid for by cuts in the std.http and std.workers rows.
