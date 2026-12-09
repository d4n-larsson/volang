# Feature Specification: Small standard-library gaps (URLs, base64url, UUIDs, display width, text)

**Feature Branch**: `088-small-std-gaps`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released; long tests pending)

**Input**: finding 5 of `docs/feedback-veamo-2026-12-09.md`. veamo wrote by hand seven things the
standard library has privately or lacks:

| Missing | Written in veamo | In std today |
|---|---|---|
| Percent-encoding | `util.url_encode`, `util.path_encode` | private `std/security.vo` `query_escape`, `std/web.vo` `percent_decoded` |
| base64url | `util.base64url_decode` | private `std/security.vo` `base64url`, `from_base64url` |
| UUID v4 | `util.uuid4`, `uuid_from` | none |
| Terminal display width | all of `src/width.vo` (273 lines: a wide table, zero-width marks, ZWJ, VS16) | `text.char_count` counts code points, not columns |
| Trimming one end | `rich.trimmed(l, start)` | `trim` does both ends |
| `rfind` | slicing then `find` | none |
| URL parsing | `hn.site` (a hand-written split) | private `std/http.vo` `parse_url` |

Each one is small; together they are about 400 lines of veamo, each with its own bugs to find (veamo's
`path_encode` keeps `:` and `@` because Teams ids contain them; a naive one breaks every request).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Building and reading URLs (Priority: P1)

A developer calling an HTTP API puts user text into a query value or a path segment, and reads the
parts of a URL they were given, with std functions instead of hand-written ones.

**Why this priority**: every API client needs it, and a wrong encoding is a security and correctness
bug (an injected `&` or `/`).

**Independent Test**: encoding then decoding returns the original for any text; encoded output
contains only the allowed characters; parsing gives the scheme, host, port and the rest for valid
URLs and an error value for invalid ones.

**Acceptance Scenarios**:

1. **Given** any text, **When** percent-encoded as a query value, **Then** everything but letters,
   digits and `-._~` is `%XX` (UTF-8 bytes, upper-case hex), so `a b&c/d` is `a%20b%26c%2Fd`.
2. **Given** text for one path segment, **When** encoded for a path, **Then** `:` and `@` are also kept
   (as RFC 3986 allows in a segment) and `/` is encoded: `19:a_b@unq.gbl.spaces` is unchanged,
   `a/b;c` is `a%2Fb%3Bc`.
3. **Given** percent-encoded text, **When** decoded, **Then** the original text; a bad escape (`%G1`,
   a `%` at the end) or bytes that are not UTF-8 are an error value; `+` stays `+`.
4. **Given** an `http://` or `https://` URL, **When** parsed, **Then** the result holds whether it is
   TLS, the host (lower case), the port (80/443 by default) and the target (path and query, `/` when
   empty, without the fragment), exactly as std.http reads URLs for its own requests.
5. **Given** a URL that is not `http(s)://`, has a bad port, an empty host, a user part (`@`), spaces
   or non-ASCII characters, **When** parsed, **Then** an error value naming the problem.

---

### User Story 2 - base64url (Priority: P2)

A developer reads or writes the URL-safe base64 of JWTs, PKCE verifiers and many API ids.

**Why this priority**: common in auth flows; std already has it privately for its own tokens.

**Independent Test**: round trip for random bytes; the encoding uses `-` and `_` and no padding;
decoding accepts unpadded text and refuses `+`, `/`, `=` and non-canonical text.

**Acceptance Scenarios**:

1. **Given** bytes, **When** encoded, **Then** base64 with `-` for `+`, `_` for `/` and no `=`.
2. **Given** base64url text, padded or not, **When** decoded, **Then** the bytes; any character outside
   the alphabet, or text whose last character has unused bits set, is an error value in the form the
   other std.bytes decodings use (`invalid base64url: ...`).

---

### User Story 3 - Terminal display width (Priority: P2)

A developer laying out text in a terminal (tables, a TUI, aligned columns) gets how many columns a text
takes, so East Asian wide characters, emoji and combining marks line up.

**Why this priority**: every terminal program with non-ASCII text needs it; it is hard to get right
and veamo spent 273 lines on it.

**Independent Test**: widths agree with the Unicode East Asian Width and emoji presentation data for a
corpus covering ASCII, combining marks, CJK, Hangul, fullwidth forms, emoji, emoji with skin tones, ZWJ
sequences, flags and VS15/VS16.

**Acceptance Scenarios**:

1. **Given** ASCII printable text, **Then** its width is its length.
2. **Given** a wide or fullwidth character (East Asian Width W or F) or an emoji with default emoji
   presentation, **Then** 2 columns.
3. **Given** a combining mark, a zero-width joiner or space, a variation selector or a skin-tone
   modifier, **Then** 0 columns on its own; an emoji ZWJ sequence or an emoji with a skin tone counts
   as one 2-column emoji; a regional-indicator pair (a flag) is 2.
4. **Given** a text-presentation character followed by VS16 (U+FE0F), **Then** 2; an emoji followed by
   VS15 (U+FE0E), **Then** 1.
5. **Given** a control character, **Then** 0 (terminals do not advance for it).

---

### User Story 4 - Small text and identifier helpers (Priority: P3)

A developer trims only one end of a text, finds the last occurrence of a substring, and makes a random
UUID.

**Why this priority**: each is a few lines, but every program writes them again, and UUIDs are a
common API requirement (idempotency keys, client request ids).

**Independent Test**: `trim_start`/`trim_end` remove what `trim` removes, at one end only; `rfind`
returns the byte offset of the last match or -1, consistent with `find`; `uuid4()` gives
`xxxxxxxx-xxxx-4xxx-[89ab]xxx-xxxxxxxxxxxx`, deterministic under `vo test` and `--seed`.

**Acceptance Scenarios**:

1. **Given** text with whitespace at both ends, **When** `trim_start`/`trim_end`, **Then** only the
   start/end whitespace (the same characters `trim` removes) is gone.
2. **Given** a text and a substring, **When** `rfind`, **Then** the byte offset of the last match, -1
   when none; the empty substring matches at the end (as `find` matches it at 0).
3. **Given** `uuid4()`, **Then** a lower-case version-4 UUID from 16 bytes of the system's random
   source, needing the `entropy` effect like `random_bytes`; under `vo test` the same sequence every run.

### Edge Cases

- Percent-encoding the empty text is empty; decoding `%25` is `%`; lower-case hex escapes decode.
- Parsing keeps the query in the target; IPv6 literal hosts (`[::1]`) are not supported (as today in
  std.http): an error value says so rather than a wrong host.
- Display width of invalid input cannot happen (every `str` is UTF-8); unassigned code points count 1.
- `trim_start` of all-whitespace text is empty; `rfind("", "")` is 0.
- base64url of empty bytes is empty text, and decodes back.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: std exports percent-encoding for query values and for path segments, and percent-decoding,
  as specified in User Story 1.
- **FR-002**: std exports the URL parser std.http uses for its own requests, with its result record.
- **FR-003**: std.bytes exports base64url encoding and decoding (unpadded, canonical).
- **FR-004**: std.text gains a terminal display width after Unicode 16's East Asian Width and emoji
  data, with the rules of User Story 3.
- **FR-005**: std.text gains `trim_start`, `trim_end` and `rfind`.
- **FR-006**: std.crypto gains a version-4 UUID under the `entropy` effect.
- **FR-007**: std's own private copies (`query_escape`, `percent_decoded`, `base64url`,
  `from_base64url`, `parse_url`) are replaced by the exported functions, so one implementation remains.
- **FR-008**: each function has a doc comment with examples `vo test` runs; the reference changes only
  where a module row must name a new kind of thing, within its budget.

### Key Entities

- **URL parts**: TLS or not, host, port, target.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: veamo's `util.url_encode`, `path_encode`, `base64url_decode`, `uuid4`, `uuid_from`,
  `rich.trimmed`, `hn.site` and all of `width.vo` can be replaced by std calls (shown by a test program
  per function reproducing veamo's doc examples).
- **SC-002**: 10,000 random texts (including all of U+0000..U+FFFF and astral characters) round-trip
  through percent-encoding and base64url.
- **SC-003**: display width agrees with a reference computed from the Unicode 16 data files for every
  code point, and with a hand-checked corpus of 50 emoji sequences.
- **SC-004**: every existing golden case and std behaviour (signed tokens, query parsing, forms, HTTP
  clients) is unchanged after FR-007.
- **SC-005**: the reference stays within its token budget.

## Assumptions

- **No new module.** URL functions go in std.http (which already reads URLs), base64url in std.bytes,
  the UUID in std.crypto, text functions in std.text. A `std.url` module would cost a reference row and
  split what std.http already owns.
- **Two encoders, not a parameter**: one for query values, one for path segments, so a call says which
  part of the URL it builds.
- **Decoding keeps `+`**: `+` as space is a form-data rule (std.web handles forms); a general decoder
  that turned `+` into a space would corrupt paths.
- **Display width follows the common terminal behaviour** (wcwidth-style, with emoji sequences as one
  wide cell); terminals that differ for some VS16 cases are not tracked.
- **Unicode 16** for the width data; updates follow Unicode releases as a data change.
