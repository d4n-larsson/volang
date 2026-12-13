---

description: "Task list for vo-lang spec 117: Second batch of shared std functions"
---

# Tasks: Second batch of shared std functions

**Input**: design documents in `specs/117-std-second-batch/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R7), contracts/functions.md, quickstart.md

**Tests**: required (constitution IV). Each story's golden case and script group land first and
fail.

**Organization**:
- There is no setup or foundational phase: the stories touch different modules.
- One phase per story: US1 dates and US2 helpers (P1), US3 webhooks (P2), US4 CSV and `fill_template` (P3).
- Each story is one change: tests, code, docs, then `make quick` (and `make test` at the end of the
  batch).

## Conventions

- **Surface:** exactly `contracts/functions.md`.
- **Where new items go:** new exported items go at the end of each std file, so no existing trace line
  moves.
- **Doc comments:** house style, with `#     EXPR is VALUE` examples.
- **Golden cases:** `tests/cases/library/<name>.{vo,cmd,out,code}`, `run {}`. Write the expected
  output from the standards (RFC 9110, 5322, 4180, WHATWG) or by hand, not from a run.
- **R0012 cases:** each is its own small case.
- **Commits:** only when the user asks.

---

## Phase 1: User Story 1 - Dates for HTTP, mail and people (Priority: P1) 🎯 MVP

**Goal**: `http_date`, `parse_http_date`, `mail_date`, `weekday_name`, `month_name` and `ago` in std.time.

**Independent Test**: `tests/cases/library/dates_text`, and `std_batch.py --group dates`.

- [X] T001 [P] [US1] Create `tests/cases/library/dates_text.{vo,cmd,out,code}`.
  - **`http_date`:**
    - `784111777000` gives `Sun, 06 Nov 1994 08:49:37 GMT`;
    - a negative instant, `-1000`, gives `Wed, 31 Dec 1969 23:59:59 GMT`;
    - milliseconds are dropped.
  - **`parse_http_date`:**
    - the three forms of that instant: `Sun, 06 Nov 1994 08:49:37 GMT`, `Sunday, 06-Nov-94 08:49:37 GMT`
      and `Sun Nov  6 08:49:37 1994`;
    - a wrong weekday is accepted;
    - errs for `""`, `06 Nov 1994` and `Sun, 32 Nov 1994 08:49:37 GMT`.
  - **`mail_date`:** in `offset_zone(hours(1))`, it gives `Sun, 06 Nov 1994 09:49:37 +0100` (the day zero-padded, as `http_date` and Python's `email.utils` write it; RFC 5322 allows both).
  - **Names:** `weekday_name` 1 and 7, and `month_name` 1 and 12.
  - **`ago`:**
    - equal times: `just now`;
    - 30 s: `just now`;
    - 5 min, 3 h, 1 day and 2 days ago;
    - 40 days ago: a date;
    - a time in the future: `in 5 min`.
  - **SC-001 rows:**
    - vo-mail's `date_of` is `mail_date` with `offset_zone(0)`: the same text, `+0000`.
    - veamo's `chatpane.ago`, and its day label from `weekday_name`, `day` and `month_name` with
      `format`.
- [X] T002 [P] [US1] Create `tests/cases/library/dates_names.*` (`weekday_name(0)`), which gives R0012.
- [X] T003 [P] [US1] Extend group `dates` in `tests/std_batch.py` for 10,000 random instants from 1900 to
  2100:
  - `http_date` must equal `email.utils.formatdate(t, usegmt=True)` at whole seconds;
  - `parse_http_date` of that, and of its RFC 850 and asctime forms (built in Python), must give `t`;
  - `mail_date(t, offset_zone(N))`, with N a random whole number of minutes in −12 to +14 hours, must
    equal `email.utils.format_datetime(datetime.fromtimestamp(t, timezone(timedelta(minutes=N))))`.
    That gives `+HHMM`, with the day zero-padded on both sides.
- [X] T004 [US1] Run T001–T003 and confirm they fail (E0201).
- [X] T005 [US1] Append to the end of `std/time.vo`: the six functions per research R2, with fixed
  three-letter tables as private `fn` `match`es, and `requires` predicates for the names.
- [X] T006 [US1] Run `make quick AREA=time` until T001–T003 pass.

---

## Phase 2: User Story 2 - The small helpers (Priority: P1)

**Goal**: the std.crypto, std.bytes, std.math and std.json items, and builtin 148.

**Independent Test**: `tests/cases/library/small_helpers`, and `std_batch.py --group helpers`.

- [X] T007 [P] [US2] Create `tests/cases/library/small_helpers.{vo,cmd,out,code}`.
  - **`sha256_hex`:** of `"abc"`: `ba7816bf…15ad` (FIPS 180-4).
  - **`random_token(32)`:** has length 43 and only base64url characters (print both checks, not the
    value). The case needs `entropy`.
  - **`same_text`:** equal and unequal texts.
  - **`to_text_lossy`:**
    - valid UTF-8 comes back unchanged;
    - `FF` becomes U+FFFD;
    - the truncated `E2 82` becomes one U+FFFD;
    - the overlong `C0 AF` becomes two;
    - the surrogate `ED A0 80` becomes three.

    Print `str(ord(c))` of each character, so the replacement characters are visible.
  - **`from_latin1`:** of `E5 E4 F6` gives `åäö`.
  - **`without_bom`:** of `EF BB BF 61` gives `a`, and of `61` gives `a`.
  - **Floor division:** `floor_div(-7, 2)` is -4 and `floor_mod(-1, 7)` is 6; also `(7, -2)` and
    `(-7, -2)`.
  - **`json.quote`:** of `a"b\n` and of `å`.
  - **`json.encode`:** of a record, of a list, and of a NaN (`null`).
  - **SC-001 rows:**
    - kvitter's `hash_of` (`sha256_hex`) and its token sites (`random_token(32)` shape);
    - voke's `text_of` (`to_text_lossy`);
    - voledger's `decode`: BOM, then lossy, else Latin-1. Show `without_bom` and `from_latin1`.
- [X] T008 [P] [US2] Create `tests/cases/library/token_size.*` (`random_token(0)`), which gives R0012.
- [X] T009 [P] [US2] Add group `helpers` to `tests/std_batch.py`:
  - 10,000 random byte strings, biased toward invalid UTF-8, through `to_text_lossy`, which must equal
    `b.decode("utf-8", "replace")` (compared as JSON);
  - 10,000 int pairs, b ≠ 0, through `floor_div` and `floor_mod`, which must equal `//` and `%`;
  - 10,000 random texts through `quote`, which must equal `json.dumps(t, ensure_ascii=False)` (or read
    back equal with `json.loads`, if vo escapes control characters in another but valid way);
  - 2,000 secrets and bodies through `sign_webhook` (US3), which must equal Python's `hmac`. Add that
    part with US3.
- [X] T010 [US2] Run T007–T009 and confirm they fail.
- [X] T011 [US2] Add `bytes_lossy(Str *b)` to `src/bytes.c`.
  - It is the WHATWG UTF-8 decoder: a lead byte sets the needed count and the bounds of the next byte
    (`E0`: A0–BF, `ED`: 80–9F, `F0`: 90–BF, `F4`: 80–8F); a mismatch emits U+FFFD and reprocesses the
    byte; the end of input in the middle of a sequence emits one U+FFFD.
  - It writes into an `SB` and allocates the result with `sb_finish`, rooting nothing across
    allocation, as the existing text conversion does.
  - Wire builtin 148 `__bytes_lossy`: `src/vo.h` (`B_BYTES_LOSSY (148)`, `B_LAST`), `src/check_expr.c`
    (the name, `[148] = "y>s"`, `B_COUNT`) and `src/rt_call.c` (enum, assert, dispatch).
- [X] T012 [US2] Append the functions to `std/crypto.vo`, `std/bytes.vo`, `std/math.vo` and
  `std/json.vo` per research R3, `random_token` with `requires token_size(n)`.
- [X] T013 [US2] Run `make quick AREA=crypto,bytes,math,json`, then `tests/run.sh --stress 1
  tests/cases/library/small_helpers`.

---

## Phase 3: User Story 3 - Webhook signatures (Priority: P2)

**Goal**: `security.sign_webhook` and `check_webhook`.

**Independent Test**: `tests/cases/library/webhooks`.

- [X] T014 [P] [US3] Create `tests/cases/library/webhooks.{vo,cmd,out,code}`.
  - **Signing:** with secret `whsec`, timestamp `1700000000` and body `{"a":1}` as bytes, compute the
    expected value with Python's `hmac` while writing the case, and put it in `.out`.
  - **Checking:**
    - `ok`;
    - `stale:` both too old and too new, with tolerance 300;
    - `bad_signature:` for one changed hex digit;
    - `malformed:` for no prefix, a short value and non-hex characters;
    - an upper-case hex signature is accepted.
  - **SC-001 row:** vorelay's `sign(secret, "1700000000", body)` equals `sign_webhook(secret,
    1700000000, body)`. Reproduce vorelay's function in the case.
- [X] T015 [US3] Extend group `helpers` with the 2,000 signing comparisons against `hmac` (T009).
- [X] T016 [US3] Run T014 and T015 and confirm they fail.
- [X] T017 [US3] Append `sign_webhook`, `check_webhook` and a private `is_signature` to the end of
  `std/security.vo` (research R4).
- [X] T018 [US3] Run `make quick AREA=web_security`.

---

## Phase 4: User Story 4 - CSV and templates (Priority: P3)

**Goal**: `std.csv` and `text.fill_template`.

**Independent Test**: `tests/cases/library/csv_fill`, and `std_batch.py --group csv`.

- [X] T019 [P] [US4] Create `tests/cases/library/csv_fill.{vo,cmd,out,code}`.
  - **`csv.parse`:**
    - a `;` file with quoted fields holding `;`, a newline and `""`;
    - CRLF and LF;
    - no final newline;
    - `""` gives no rows;
    - `"\n"` gives one empty field;
    - rows of different lengths;
    - errs for an unclosed quote (line number) and a quote in an unquoted field.
  - **`csv.write`:** rows that need quoting and rows that do not; CRLF endings; and the round trip.
  - **`text.fill_template`:**
    - named placeholders;
    - `{{` and `}}`;
    - an unknown name err;
    - an unclosed `{` err;
    - a value containing `{b}` is not refilled.
  - **SC-001 rows:**
    - voledger's `split_quoted` on its own example line, using `csv.parse` with `;`;
    - one of kvitter's mail texts (from `../kvitter/src/recovery.vo`) as a template with
      `text.fill_template`, giving the same text as kvitter's concatenation for one set of values.
- [X] T020 [P] [US4] Create `tests/cases/library/csv_sep.*` (`csv.parse_csv("a", ";;")`), which gives R0012.
- [X] T021 [P] [US4] Add group `csv` to `tests/std_batch.py`:
  - 5,000 random tables (cells from a pool with `,`, `;`, `"`, CR, LF, spaces and non-ASCII);
  - `csv.write_csv(rows, sep)` must equal Python's `csv.writer(..., delimiter=sep, lineterminator="\r\n",
    quoting=QUOTE_MINIMAL)`;
  - `csv.parse` of it must give the rows back.
  - Python's reader is not used for the reverse direction, because it treats a lone CR differently.
    The writer comparison, plus the round trip, is the check.
- [X] T022 [US4] Run T019–T021 and confirm they fail.
- [X] T023 [US4] Create `std/csv.vo` (research R5).
  - Add it to `Makefile` `STD_FILES` and to `src/doc.c` `doc_modules`.
  - Add the reference row, with cuts in the std.http and std.workers rows. `ref_examples.py` must stay
    at 15,200 or below.
- [X] T024 [US4] Append `fill_template` to the end of `std/text.vo`.
- [X] T025 [US4] Run `make quick AREA=text,docs` and the csv case. Add `library` and the new groups
  to the relevant quick areas (`json`, `math`, `web_security` gain `library`).

---

## Phase 5: Polish & Cross-Cutting Concerns

- [X] T026 [P] Add a CHANGELOG `## Unreleased` line per story.
- [X] T027 [P] Update `site/docs/guide/standard-library.md`: a sentence each in std.time, std.crypto,
  std.bytes, std.json and std.security; a std.csv section with a runnable example; `fill_template` in std.text.
  Run `python3 tests/site_examples.py`.
- [X] T028 Accept the `vo doc` listing changes (`doc/module_*`, `crypto/doc`, `doc/bytes_module`, ...),
  reading each diff. Regenerate the `vo doc std.text` block in `site/docs/tools/doc.md`, as in spec 114.
- [X] T029 Run `make test` once. Update the feedback doc rows 8, 9, 12 and 14 (part), and write
  `results.md`, with spec status Implemented.

---

## Dependencies & Execution Order

- **Stories:** independent, but US3's script part extends US2's `helpers` group, so do US2 first. US4's
  reference row needs room.
- **Shared files:** `std_batch.py` and `tools/quick.sh` are edited by several stories, one at a time;
  `src/vo.h`, `src/check_expr.c` and `src/rt_call.c` are used only by US2.
- **Order:** US1 → US2 → US3 → US4, then Polish.

## Parallel Examples

```text
US1: T001 + T002 + T003
US2: T007 + T008 + T009
US4: T019 + T020 + T021
Polish: T026 + T027
```

## Implementation Strategy

- **MVP:** US1 (dates), the most common need.
- **Then US2:** the most repeated code.
- **Then US3:** security-sensitive.
- **Then US4:** a new module.
- **Testing:** one `make test` at the end of the batch, since the stories are small and independent.
  The quick areas run between stories.
