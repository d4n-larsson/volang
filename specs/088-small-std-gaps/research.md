# Research: Small standard-library gaps

As of `a9ccbf55`.

## R1. Where each function goes, and whether it is vo or C

| Function | Module | Written in | Why |
|---|---|---|---|
| `percent_encode(s)`, `percent_encode_path(s)`, `percent_decode(s)` | std.http | vo | std's private `query_escape` and `percent_decoded` are vo already |
| `parse_url(url) -> result[Url]`, `record Url` | std.http | vo | the existing private parser, exported as is |
| `to_base64url(b)`, `from_base64url(s)` | std.bytes | vo | the private pair in std.security, moved |
| `uuid4()` | std.crypto | vo | 16 bytes of `random_bytes` (entropy), version and variant bits, hex |
| `trim_start(s)`, `trim_end(s)`, `rfind(s, sub)` | std.text | vo | a few lines each; `trim`'s whitespace (ASCII 9–13 and space) |
| `display_width(s)` | std.text | C builtin `__text_width(s) -> int` over a generated table | per code point lookup in ~500 ranges; a vo table would be rebuilt per call (finding 8: no list constants) |

No new module (spec Assumption), no new effect. std.web, std.security and std.http's own callers
switch to the exported functions (FR-007).

## R2. Percent-encoding rules

- `percent_encode`: every UTF-8 byte except `A–Z a–z 0–9 - . _ ~` becomes `%XX` (upper-case hex).
- `percent_encode_path`: the same, also keeping `:` and `@` (RFC 3986 `pchar` minus sub-delims; `/`
  encoded, so the text stays one segment).
- `percent_decode`: `%XX` (either case) to its byte, the rest unchanged including `+`; a `%` not
  followed by two hex digits is `err("invalid percent-encoding: S; bad escape at position N")`; the
  bytes must be UTF-8, else `err("invalid percent-encoding: S; not UTF-8")`.
- std.web today decodes leniently (a `%` without two hex digits stays as it is). With the strict
  decoder such a request is a 400 problem instead of a value with a literal `%`: RFC 3986 calls it
  malformed. Recorded in the CHANGELOG; no golden case depends on it (checked in the tasks). For query
  strings and forms std.web turns `+` into `%20` before decoding, so `%2B` stays `+`.

## R3. `parse_url`

Exported unchanged (`Url { tls, host, port, target }`, its messages as today: golden outputs quote
them), plus one rule: a host starting `[` (an IPv6 literal) is `err("IPv6 addresses are not supported:
URL")` instead of today's misleading "bad port". Field doc comments added.

## R4. base64url

`to_base64url(b)`: base64 with `-`, `_`, no `=` (std.security's `base64url`). `from_base64url(s)`:
accepts unpadded or padded text, refuses `+`, `/`, other characters and non-canonical text (std.security's
rule: re-encoding must give the input back, ignoring padding); errors `invalid base64url: S; REASON` in
std.bytes' form (`invalid()` helper). std.security's JWT code calls these.

## R5. Display width

- **Data**: Unicode 16.0.0 `EastAsianWidth.txt`, `emoji/emoji-data.txt` and
  `extracted/DerivedGeneralCategory.txt`, fetched by a developer script `tools/unicode_width.py` from
  `https://www.unicode.org/Public/16.0.0/ucd/`, pinned by SHA-256 in the script, which writes
  `src/text_width_table.c` (generated, committed, with the version and hashes in its header). The data
  files are not vendored (developer scripts may fetch; constitution: scripts are not shipped). The
  Unicode License v3 is permissive; the generated table carries the notice.
- **Rules per code point** (in order): C0/C1 controls and DEL → 0; Mn, Me, Cf, Hangul medial vowels and
  final consonants (U+1160–U+11FF), variation selectors (U+FE00–FE0F, U+E0100–E01EF), emoji modifiers
  (U+1F3FB–1F3FF), tags (U+E0020–E007F) → 0; EAW W or F, or Emoji_Presentation → 2; else 1.
- **Sequences**: after U+200D (ZWJ), an Extended_Pictographic code point adds 0 (the sequence is one
  cell); VS16 after a code point that is Emoji but counted 1 adds 1; VS15 after one counted 2 removes 1.
  Regional indicators count 1 each, so a flag (a pair) is 2.
- **Check (SC-003)**: `tests/text_width.py` re-derives the per-code-point width from the same three
  files with Python (independent of the C table: its own parsing), asks `vo` for every code point
  (one program reading a file of them) and compares; plus a corpus of 50 hand-checked sequences
  (flags, ZWJ families, skin tones, keycaps, VS15/VS16, Hangul jamo, Devanagari with marks).

## R6. `uuid4`

`uuid4() -> str uses entropy`: `random_bytes(16)`, then version nibble 4 and variant bits `10`, as
`xxxxxxxx-xxxx-4xxx-Vxxx-xxxxxxxxxxxx` lower case. Under `vo test` `random_bytes` is already
reproducible (spec 035), so `uuid4()` is too.

## R7. Reference budget

At 15,200 of 15,200. Rows already end in `...` (std.text) or name the area (std.bytes "base64",
std.http "clients ..."); the new functions are found with `vo doc`. **Decision**: no reference change
(FR-008). If a row must change for clarity, a same-size cut goes with it.
