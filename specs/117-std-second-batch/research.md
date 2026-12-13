# Research: Second batch of shared std functions

## R1. What is C and what is vo

**Decision.** One new builtin, 148 `__bytes_lossy(b) -> str` (signature `y>s`), in `src/bytes.c`. Everything
else is vo.
- `to_text_lossy` runs over whole fetched pages, where a vo byte loop would cost milliseconds per
  megabyte. Its decoding follows the WHATWG UTF-8 decoder (maximal subparts), which C can state as one
  state machine.
- The rest are short or rare. Each is a few lines over existing functions: `sha256_hex`,
  `random_token`, `same_text`, `from_latin1`, `without_bom`, `floor_div`, `floor_mod`, `quote`, `encode`,
  the date functions, the webhook pair, `csv` and `fill_template`.

**Considered.** Lossy decoding in vo: correct but slow on pages. The other functions in C: no gain.

## R2. Dates

- **`http_date(ms)`:** `from_ms(ms)`, then fixed tables of three-letter weekday and month names, and
  `format("{}, {:02} {} {} {:02}:{:02}:{:02} GMT", ...)`. Years before 1000 are zero-padded to four
  digits, as IMF-fixdate requires.
- **`parse_http_date(s)`** tries the three forms in order, splitting on spaces, `,`, `-` and `:`:
  - IMF-fixdate: `Sun, 06 Nov 1994 08:49:37 GMT`;
  - RFC 850: `Sunday, 06-Nov-94 08:49:37 GMT`, with years 70–99 as 19xx and 00–69 as 20xx;
  - asctime: `Sun Nov  6 08:49:37 1994`, with a space-padded day.

  The weekday is checked against the names but not against the date (RFC 9110 lets recipients ignore
  it). It gives `time.to_ms` of the fields, or `err("invalid HTTP date: S")`.
- **`mail_date(ms, z)`:** `in_zone(z, ms)` for the fields, and `offset_at(z, ms)` for `+HHMM`.
- **`weekday_name` and `month_name`:** `requires` 1–7 and 1–12, then a `match`.
- **`ago(then_ms, at_ms)`:** with `d = at - then` and `a = |d|`:
  - under 60 s: `just now`;
  - under 1 h: `N min`;
  - under 1 day: `N h`;
  - up to 30 days: `N day(s)`;
  - otherwise the date `D Mon YYYY` (UTC).

  It is followed by ` ago`, or preceded by `in `, by the sign of `d`.

## R3. Small helpers

- **`crypto.sha256_hex(s)`:** `bytes.to_hex(sha256(bytes.from_text(s)))`.
- **`crypto.random_token(n)`:** `requires` 1–1024, then `bytes.to_base64url(random_bytes(n))`, under
  `uses entropy`.
- **`crypto.same_text(a, b)`:** `same_bytes(from_text(a), from_text(b))`.
- **`bytes.to_text_lossy(b)`:** `__bytes_lossy(b)`.
- **`bytes.from_latin1(b)`:** `join(map(to_ints(b), chr))`. Bytes 0x80–0xFF are U+0080–U+00FF.
- **`bytes.without_bom(b)`:** `slice` past `EF BB BF` when it is present.
- **`math.floor_div` and `math.floor_mod`:** `q = a / b`, minus 1 when the remainder is non-zero and the
  signs differ; the mod is `a - floor_div(a, b) * b`. `/` by 0 is R0002 on its own, and the minimum int
  divided by -1 is R0001, as for `/`.
- **`json.quote(s)`:** `value_or(write_json(Json.text(s)), "")`. Text always encodes, so the default is
  never used.
- **`json.encode[T: json](v)`:** `value_or(write_json(to_json(v)), "null")`. `to_json` makes NaN and the
  infinities `null`, so the default is never used.
- **std.time's private `floor_div`** stays where it is: it sits in the middle of the file, and removing
  it would move every later std.time trace line (FR-005).

## R4. Webhooks

- **Signing:** `sign_webhook(secret: str, timestamp_s: int, body: bytes) -> str` is
  `"sha256=" + to_hex(hmac_sha256(from_text(secret), from_text(str(t) + ".") + body))`. The body is bytes,
  as a `BytesRequest` gives it and as vorelay signs it.
- **Checking:** `check_webhook(secret, signature, timestamp_s, body, now_s, tolerance_s)`, in this order:
  1. a malformed signature (no prefix, or not 64 lower- or upper-case hex digits) is `malformed:`;
  2. `|now - t| > tolerance` is `stale:`;
  3. otherwise `same_text(lower(signature), sign_webhook(...))`, and a mismatch is `bad_signature:`.
- **Why that order:** cheap format errors come first, then staleness, so that a replayed old request is
  refused even with a valid signature. The comparison is constant-time.

## R5. CSV and fill

- **`std/csv.vo`:**
  - `parse(s, sep)` is a character-by-character state machine (field, quoted, quote-in-quoted) over
    `chars(s)`, with `requires one_character(sep)`. The errs are `invalid CSV: line N: an unclosed
    quote` and `invalid CSV: line N: a quote in an unquoted field`.
  - `write(rows, sep)` quotes a field that contains `sep`, `"`, CR or LF, and joins rows with CRLF.
  - The module has no imports.
- **`text.fill_template(template, values)`:** a scan for `{`.
  - `{{` and `}}` are literal braces.
  - `{name}` looks the name up and fails with `err("fill: no value for {name}")` when it is missing.
  - A `{` with no `}` fails with `err("fill: an unclosed { at byte N")`.
  - The values are appended as they are, never scanned again.

## R6. Reference

- **The new row:** `| std.csv | \`parse(s, sep)\`, \`write(rows, sep)\`: RFC 4180 |` costs about 9 words,
  which is 12 tokens.
- **Paying for it:** at least that much is cut from item lists that `vo doc` shows, in the std.http and
  std.workers rows.
- **The gate:** `ref_examples.py` at most 15,200.

## R7. Tests

- **Golden cases** in `tests/cases/library/`:
  - `dates_text`, `small_helpers`, `webhooks` and `csv_fill`, each with the SC-001 rows of its story;
  - R0012 cases for `weekday_name(0)`, `random_token(0)` and `csv.parse_csv(s, ";;")`.
- **`tests/std_batch.py` groups:**
  - `dates`, extended with `http_date` and `parse_http_date` (all three forms) against
    `email.utils.formatdate(usegmt=True)` and `parsedate_to_datetime`, and `mail_date` against
    `email.utils.format_datetime`;
  - `helpers`: lossy decoding against `decode("utf-8", "replace")`, floor division against `//` and
    `%`, `quote` against `json.dumps(ensure_ascii=False)`, the webhook signature against `hmac`;
  - `csv`: against Python's `csv` (`QUOTE_MINIMAL`, `lineterminator="\r\n"`) both ways.
- **GC stress** at interval 1 on the new cases, because `__bytes_lossy` allocates.

## R8. Names (found while implementing)

**Decision.**
- `csv.write` cannot be a name, because `write` is a builtin (E0202). The pair is `parse_csv` and
  `write_csv`, as std.json's is `parse_json` and `write_json`.
- `text.fill` would clash with the `fill` parameter of `text.pad_left` and `pad_right` (E0203), so it is
  `fill_template`, which leaves the existing signatures untouched.
