# Feature Specification: Second batch of shared std functions (dates, small helpers, webhooks, CSV)

**Feature Branch**: `117-std-second-batch`

**Created**: 2026-12-13

**Status**: Implemented

**Input**: the findings of `docs/reports/feedback-std-sweep-2026-12-13.md` still open after specs 114–116, the
small ones that share a shape:
- **8:** dates for HTTP and mail, weekday and month names, relative time;
- **9:** small crypto, bytes, math and json helpers;
- **12:** webhook signatures;
- **14 (part):** CSV, and filling a template.

| Area | Written by hand in | Today in std |
|---|---|---|
| HTTP and mail dates, names, "3h ago" | veamo (`chatpane.vo`, 60 lines), vo-mail (`date_of`); every `Last-Modified` and `Expires` | ISO 8601 only |
| sha256 as hex of text, random tokens, comparing texts | kvitter (6 + 5 places), voke, vorelay | `sha256(bytes)`, `random_bytes`, `same_bytes` |
| Bytes that may not be UTF-8 | kvitter (`previews.vo:272`), voke (55 lines), voledger (Latin-1 and BOM) | `to_text`, an err |
| Floor division and modulo | voke (3 places), vorelay; std.time privately | none |
| A value as JSON text | kvitter's tests (7 + 22 places), veamo | `write_json(to_json(v))`, which is a `result` |
| Webhook signatures | vorelay (`rules.vo:66`, 25 lines) | `hmac_sha256`, `same_bytes` |
| CSV | voledger (`split_quoted`, 37 lines) | none |
| Filling a template | kvitter's mail texts (about 120 lines of `+`) | `format` with positional `{}` and a literal template |

Review (2026-12-13), decisions taken by default and open to change:
- **Four stories in one spec:** dates, small helpers, webhooks and CSV with templates. Each ships on its
  own.
- **No pattern language for dates.** `format_pattern(dt, "ddd d MMM")` would be a second formatting
  language to learn and document. `weekday_name` and `month_name`, with `format` and `DateTime`'s fields,
  build every label veamo shows. HTTP and mail dates are fixed formats, so each gets a function.
- **English only.** The names and `ago` are in English. Translations are a program's own, through
  `text.fill_template` and its own tables.
- **`json.quote` and `json.encode` cannot fail.** `to_json` already writes NaN and the infinities as `null`
  (found while implementing), so `write_json(to_json(v))` never fails, and `encode` returns `str`.
- **Webhooks use one stated scheme.** The signature is `sha256=` followed by the hex HMAC-SHA256 of
  `TIMESTAMP.BODY`, with the timestamp in seconds sent beside it, as vorelay already does. Providers
  differ (GitHub, Stripe and Slack each have their own header and format), so std signs and checks this
  one scheme. A program that verifies another provider composes `hmac_sha256`, `same_bytes` and its
  header parsing.
- **A new module, `std.csv`:** `parse_csv` and `write_csv`, RFC 4180, with the separator as a parameter
  (`,` or `;`). It costs one reference row, which is paid for as before.
- **`text.fill_template(template, values)`** replaces `{name}` with `values[name]`. A name that is missing is an
  err, so a typo in a template is found, not shipped. `{{` and `}}` are literal braces, as in `format`.
- **Out of this spec:**
  - bounded fetch with redirects and an address check (finding 13), which is security-sensitive work in
    the HTTP client's C and gets its own spec;
  - `std.args` (finding 6), which gets its own spec;
  - `@trim`, coded `@size` and hints toward existing functions (11, 16): checker work, a spec of their
    own;
  - shared state across workers (18);
  - terminal styling, graphs, keyset pages and rate limits (the rest of 14);
  - the stale programs (17). vochat migrates fully with `vo check`'s fixes. vositegen does not: its own
    module `text.vo` collides with `std.text` once E0215 rewrites its imports. That is a migration gap,
    recorded in the feedback doc as its own item.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Dates for HTTP, mail and people (Priority: P1)

A service sets `Last-Modified` and `Expires` and reads `If-Modified-Since` and `Retry-After`. It dates a
mail, and shows "Monday 8 Dec, 14:05" or "3h ago" in a message.

**Why this priority**: every service that caches, sends mail or shows times needs it. HTTP dates have
three legacy forms that a parser must read.

**Independent Test**: `tests/cases/library/dates_text`.

**Acceptance Scenarios**:

1. **HTTP dates:** `time.http_date(ms)` is the IMF-fixdate of RFC 9110 in GMT, for example
   `Sun, 06 Nov 1994 08:49:37 GMT`. Milliseconds are dropped.
2. **Reading HTTP dates:** `time.parse_http_date(s)` reads IMF-fixdate, the obsolete RFC 850 form
   (`Sunday, 06-Nov-94 08:49:37 GMT`, a two-digit year 70–99 being 19xx and 00–69 20xx) and asctime
   (`Sun Nov  6 08:49:37 1994`). It gives the instant in ms, and an err for anything else.
3. **Mail dates:** `time.mail_date(ms, z)` is RFC 5322's date in zone `z`: `Sun, 06 Nov 1994 09:49:37 +0100` (the day zero-padded, as `http_date` and Python's `email.utils` write it; RFC 5322 allows both).
4. **Names:** `time.weekday_name(n)` (1 Monday … 7 Sunday) and `time.month_name(n)` (1 January …
   12 December) give the English names. Any other `n` is R0012.
5. **Relative time:** `time.ago(then_ms, at_ms)`:
   - under a minute: `just now`;
   - otherwise the largest whole unit: `5 min ago`, `3 h ago`, `2 days ago`, `1 day ago`;
   - over 30 days: the date, `8 Dec 2026`;
   - a `then_ms` in the future: `in 5 min`, with the same units.

---

### User Story 2 - The small helpers (Priority: P1)

A developer hashes a text to hex, makes a token, compares two secrets as text, reads bytes that may not
be UTF-8, computes calendar arithmetic with floor division, and writes a value or a string as JSON text.
Each is one call.

**Why this priority**: these were written again and again across the programs, 40 places in all.

**Independent Test**: `tests/cases/library/small_helpers`.

**Acceptance Scenarios**:

1. **std.crypto:**
   - `crypto.sha256_hex(s: str)` is the lower-case hex SHA-256 of the UTF-8 text `s`.
   - `crypto.random_token(n)` is the unpadded base64url text of `n` random bytes (1 to 1024, else R0012).
     It needs `entropy`.
   - `crypto.same_text(a, b)` compares in constant time, as `same_bytes` does.
2. **std.bytes:**
   - `bytes.to_text_lossy(b)` decodes UTF-8 and turns every invalid sequence into U+FFFD, as the WHATWG
     decoder does (one per maximal invalid subsequence).
   - `bytes.from_latin1(b)` reads each byte as the code point of its value.
   - `bytes.without_bom(b)` drops a leading UTF-8 byte order mark.
3. **std.math:** `math.floor_div(a, b)` and `math.floor_mod(a, b)` round toward minus infinity, so
   `floor_mod(-1, 7)` is 6. `b` of 0 is R0002, as for `/`.
4. **std.json:**
   - `json.quote(s)` is `s` as a JSON string literal; it cannot fail.
   - `json.encode(v)` is `write_json(to_json(v))` as text; it cannot fail, as `to_json` writes NaN and the
     infinities as `null`.

---

### User Story 3 - Webhook signatures (Priority: P2)

A service that sends webhooks signs each delivery, and a receiver checks the signature and the age of
the request, with no hand-written HMAC comparison.

**Why this priority**: signing and checking are easy to get subtly wrong (comparing in variable time,
forgetting the timestamp, accepting old requests), and vorelay wrote them by hand.

**Independent Test**: `tests/cases/library/webhooks`.

**Acceptance Scenarios**:

1. `security.sign_webhook(secret, timestamp_s, body: bytes)` is `"sha256=" + hex(hmac_sha256(secret,
   TIMESTAMP + "." + body))`, with the body as bytes (a `BytesRequest`'s, or `from_text` of a text body).
2. `security.check_webhook(secret, signature, timestamp_s, body, now_s, tolerance_s) -> result[void]`
   is `ok()` for a matching signature whose timestamp is within `tolerance_s` of `now_s`, in either
   direction. Otherwise the err begins:
   - `stale:` when the timestamp is out of range;
   - `bad_signature:` when the signature does not match, the comparison taking constant time;
   - `malformed:` when the signature lacks the `sha256=` prefix or is not 64 hex digits.
3. **SC-001 row:** vorelay's `sign` and `verify` produce and accept the same values.

---

### User Story 4 - CSV and templates (Priority: P3)

A developer reads a bank statement export (`;`-separated, quoted fields) and writes a report as CSV. A
mail text is filled from a template with named placeholders.

**Independent Test**: `tests/cases/library/csv_fill`.

**Acceptance Scenarios**:

1. **Parsing:** `csv.parse_csv(s, sep) -> result[list[list[str]]]` follows RFC 4180, where `sep` is one
   character:
   - quoted fields may hold `sep`, newlines and `""` for a quote;
   - CRLF and LF both end a record, and a final line break is optional;
   - an unclosed quote, or a quote in the middle of an unquoted field, is an err naming the line;
   - rows may have different lengths: checking them is the caller's.
2. **Writing:** `csv.write_csv(rows, sep) -> str` quotes exactly the fields that need it (holding `sep`, a
   quote, CR or LF), doubles the quotes inside, and ends every record with CRLF.
   `parse_csv(write_csv(rows, sep), sep) == ok(rows)` for every list of rows.
3. **Templates:** `text.fill_template(template, values: map[str, str]) -> result[str]`:
   - each `{name}` is replaced by `values[name]`, and `{{` and `}}` are literal braces;
   - an unknown name, or an unclosed `{`, is an err naming it;
   - a value is not filled again: `{a}` with `a` = `"{b}"` gives `{b}`;
   - **SC-001 row:** one of kvitter's mail texts, written as a template.

### Edge Cases

- **Dates:**
  - `http_date` of a negative ms, before 1970, is the correct calendar date;
  - `parse_http_date` of a valid form with the wrong weekday is accepted (RFC 9110: recipients may
    ignore it);
  - `ago` of equal times is `just now`.
- **Lossy decoding:** `to_text_lossy` of an overlong encoding, a surrogate or a truncated last character
  gives U+FFFD for each maximal subpart, and of valid UTF-8 it gives the text itself.
- **Floor division:** `floor_div` of the minimum int by -1 overflows, so it is R0001, as `/` is.
- **CSV:**
  - parsing `""` gives no rows, and `"\n"` gives one row with one empty field;
  - a lone CR inside an unquoted field is kept;
  - `write` of an empty row is an empty line.
- **Templates:** `fill_template` of a template with no placeholders returns it unchanged.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: std.time gains `http_date`, `parse_http_date`, `mail_date`, `weekday_name`, `month_name`
  and `ago`, as in User Story 1.
- **FR-002**: std.crypto gains `sha256_hex`, `random_token` (under `entropy`) and `same_text`;
  std.bytes gains `to_text_lossy`, `from_latin1` and `without_bom`; std.math gains `floor_div` and
  `floor_mod`; std.json gains `quote` and `encode`. All are as in User Story 2.
- **FR-003**: std.security gains `sign_webhook` and `check_webhook`, as in User Story 3.
- **FR-004**: A new module `std.csv` exports `parse_csv` and `write_csv`, and std.text gains `fill_template`, as in User
  Story 4.
- **FR-005**: std's private copies are replaced by the exported functions where nothing else changes
  (std.time's private `floor_div`). This holds only if no trace line of an existing golden case moves;
  otherwise the private copy stays and the results say so.
- **FR-006**: Every function has a doc comment with examples that `vo test` runs. The language
  reference gains one row for std.csv, within its budget, paid for by cuts as before.

### Key Entities

- None new. The functions take and return text, bytes, ints and lists.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: Each program function the feedback doc lists for findings 8, 9, 12 and 14 (CSV and
  templates) can be replaced by a std call. Each story's golden case shows this with rows reproducing
  the program's examples:
  - veamo's `ago` and day labels;
  - vo-mail's `date_of`;
  - kvitter's `hash_of`, its token sites and one mail text;
  - voke's `text_of`;
  - voledger's `decode` and `split_quoted`;
  - vorelay's `sign` and `verify`.
- **SC-002**: The functions agree with independent sources on 10,000 random inputs each:
  - `http_date` and `parse_http_date` with Python's `email.utils.formatdate(usegmt=True)` and
    `parsedate_to_datetime`;
  - `mail_date` with `email.utils.format_datetime`;
  - `to_text_lossy` with Python's `bytes.decode("utf-8", "replace")`;
  - `floor_div` and `floor_mod` with Python's `//` and `%`;
  - `json.quote` with `json.dumps`;
  - `csv.parse` and `csv.write` with Python's `csv` module (`QUOTE_MINIMAL`, `lineterminator="\r\n"`);
  - `sign_webhook` with `hmac`.
- **SC-003**: Every existing golden case passes unchanged, apart from the `vo doc` listings that grow.
- **SC-004**: The reference stays within its budget.

## Assumptions

- **Two-digit RFC 850 years:** they use a fixed pivot (70–99 is 19xx, 00–69 is 20xx), as Python's
  `email.utils` reads them. RFC 9110's rule (more than 50 years ahead means the past century) would need
  the current date. The form is obsolete, and RFC 9110 says senders must not generate it, so the fixed
  pivot keeps the function pure.
- **Lossy decoding:** U+FFFD per maximal subpart is the WHATWG and Unicode-recommended practice, and it
  is what Python's `"replace"` gives, so the test can compare exactly.
- **Token size:** `random_token(n)` is base64url so that it fits a URL or a header unescaped. 32 bytes
  (43 characters) is the usual session token, and the doc says so.
- **CSV:** the separator is a parameter so that one module reads both the `,` and the `;` exports (the
  European spreadsheet default), and nothing else is configurable.
- **Webhook timestamps** are seconds, as in vorelay and in the providers that sign a timestamp.
