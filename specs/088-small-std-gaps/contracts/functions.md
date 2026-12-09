# Contract: spec 088 functions

```text
# std.http
export record Url { tls: bool; host: str; port: int; target: str; }
export fn parse_url(url: str) -> result[Url]
export fn percent_encode(s: str) -> str
export fn percent_encode_path(s: str) -> str
export fn percent_decode(s: str) -> result[str]

# std.bytes
export fn to_base64url(b: bytes) -> str
export fn from_base64url(s: str) -> result[bytes]

# std.crypto
export fn uuid4() -> str uses entropy

# std.text
export fn display_width(s: str) -> int
export fn trim_start(s: str) -> str
export fn trim_end(s: str) -> str
export fn rfind(s: str, sub: str) -> int
```

| Call | Result |
|---|---|
| `percent_encode("a b&c/d")` | `"a%20b%26c%2Fd"` |
| `percent_encode("é")` | `"%C3%A9"` |
| `percent_encode_path("19:a_b@unq.gbl.spaces")` | unchanged |
| `percent_encode_path("a/b;c")` | `"a%2Fb%3Bc"` |
| `percent_decode("a%20b+c")` | `ok("a b+c")` |
| `percent_decode("50%")` | `err("invalid percent-encoding: 50%; bad escape at position 2")` |
| `percent_decode("%FF")` | `err("invalid percent-encoding: %FF; not UTF-8")` |
| `parse_url("https://Example.com/a?b#c")` | `ok(Url { tls: true, host: "example.com", port: 443, target: "/a?b" })` |
| `parse_url("http://[::1]:8080/")` | `err("IPv6 addresses are not supported: http://[::1]:8080/")` |
| `to_base64url(from_text("hi?"))` | `"aGk_"` |
| `from_base64url("aGk")` | `ok(from_text("hi"))` |
| `from_base64url("aGk+")` | `err("invalid base64url: aGk+; not base64url at position 3")` |
| `display_width("abc")` / `("日本")` / `("é")` (e + U+0301) / `("👍🏽")` / `("🇸🇪")` | 3 / 4 / 1 / 2 / 2 |
| `trim_start("  a  ")` / `trim_end("  a  ")` | `"a  "` / `"  a"` |
| `rfind("a-b-c", "-")` / `rfind("abc", "x")` / `rfind("ab", "")` | 3 / -1 / 2 |
| `uuid4()` | e.g. `"0f8d...-...-4...-[89ab]...-..."` (36 characters) |
