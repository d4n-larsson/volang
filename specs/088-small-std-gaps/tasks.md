---

description: "Task list for vo-lang spec 088: Small standard-library gaps"
---

# Tasks: Small standard-library gaps

**Input**: Design documents from `specs/088-small-std-gaps/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R7), data-model.md, contracts/functions.md,
quickstart.md

**Tests**: REQUIRED (constitution IV). Each story's golden lines and script groups land first and fail.

**Organization**:
- No setup or foundational phase: the stories touch different modules and share nothing but the
  golden case file (its sections are appended story by story).
- US1 (P1) URLs; US2 (P2) base64url; US3 (P2) display width; US4 (P3) trim_start, trim_end, rfind,
  uuid4.
- Polish: guide lines, CHANGELOG, veamo helper case, wiring, results. `make test` and the long runs are
  deferred to the end of the feedback batch (the user's call).

## Conventions

- **Surface**: exactly contracts/functions.md (names, signatures, the table's results verbatim).
  Decisions: research.md R1–R7.
- New exported functions go **at the end** of each std file, so no existing trace line moves (std line
  numbers appear in golden traces); moving a private helper out of a file shifts lines below it: run
  the affected areas and accept only line-number changes, reading each diff.
- Golden case `tests/cases/library/std_gaps.vo` (`run {}`), one `print` per contract row, grouped by
  story with a comment line.
- Between edits: `make quick AREA=text`, `AREA=web`, `AREA=http`, `AREA=bytes` as touched.
- **No reference change** (R7). If one turns out necessary, a same-size cut goes with it.

---

## Phase 1: User Story 1 - Building and reading URLs (Priority: P1) 🎯 MVP

**Goal**: `http.percent_encode`, `percent_encode_path`, `percent_decode`, `parse_url`, `Url`.

**Independent Test**: the US1 lines of `library/std_gaps` and `tests/std_gaps.py --group url`.

- [X] T001 [P] [US1] Create `tests/cases/library/std_gaps.vo`, `.cmd`, `.out`, `.code` (0) with the US1
  rows of contracts/functions.md (encode, path encode, decode ok and both errs, parse ok and the IPv6
  err, plus `parse_url("ftp://x")` and `parse_url("http://a:0/")` errs as today's texts).
- [X] T002 [P] [US1] Create `tests/std_gaps.py` (docstring: spec 088, groups `url`, `base64url`,
  `uuid`; `--quick` fewer items; `VO_BIN` honoured). `url`: 10,000 random texts (`--quick` 1,000) from a
  seeded generator mixing ASCII, all of U+0000..U+FFFF except surrogates, and astral characters; one vo
  program reads them (one per line, as JSON strings, decoded with std.json) and prints
  `percent_encode(t)` and `percent_decode(percent_encode(t)) == ok(t)` and the same for
  `percent_encode_path`; the script checks the round trip and compares the encodings with
  `urllib.parse.quote(t, safe="-._~")` and `quote(t, safe="-._~:@")`.
- [X] T003 [US1] Run both; confirm failure (E0201).
- [X] T004 [US1] `std/http.vo`: make `record Url` and `fn parse_url` exported with doc comments (fields
  as data-model.md; examples from the contract), add the IPv6 rule (a host starting `[`:
  `err("IPv6 addresses are not supported: " + url)`) before the colon split; add `percent_encode`,
  `percent_encode_path` (one private helper taking the kept set) and `percent_decode` (R2: errors
  `invalid percent-encoding: S; bad escape at position N` and `...; not UTF-8`) at the end of the file.
  The `@allow("W0702", ...)` on `parse_url` stays if still needed.
- [X] T005 [US1] `std/security.vo`: replace `query_escape` with `http.percent_encode` and delete it.
  `std/web.vo`: replace `percent_decoded(s, plus)` with `http.percent_decode` (for `plus` true, first
  replace `+` with `%20`); delete it. Run `grep -rl "%" tests/cases/web* | xargs grep -l "query\|form"`
  style checks: run `make quick AREA=web` and `AREA=web_security` (if an area) and read every diff; a
  malformed-escape change is expected only where a case sends one (none expected).
- [X] T006 [US1] Run T001–T002; `make quick AREA=http` and `AREA=web`; fix until they pass.

**Checkpoint**: API clients can build and read URLs with std.

---

## Phase 2: User Story 2 - base64url (Priority: P2)

**Independent Test**: the US2 lines of `library/std_gaps` and `tests/std_gaps.py --group base64url`.

- [X] T007 [P] [US2] Append the US2 rows to `tests/cases/library/std_gaps.*` (encode, decode unpadded and
  padded, the `+` err, a non-canonical input such as `aGl` → err `...; not canonical`, empty both ways).
  Add group `base64url` to `tests/std_gaps.py`: 10,000 random byte strings (0–64 bytes) through
  `to_base64url`, compared with Python's `urlsafe_b64encode(...).rstrip(b"=")`, and decoded back.
- [X] T008 [US2] `std/bytes.vo` (end): `to_base64url`, `from_base64url` per research R4, errors through
  the file's `invalid()` helper (`invalid base64url: S; REASON`); `std/security.vo`: delete its pair and
  call `bytes.to_base64url`/`bytes.from_base64url` (its JWT error texts must stay as they are: check the
  security golden cases; map the new err to the old text inside security if a case quotes it).
- [X] T009 [US2] Run; `make quick AREA=bytes` and `AREA=web` (std.security's cases).

---

## Phase 3: User Story 3 - Terminal display width (Priority: P2)

**Independent Test**: `tests/text_width.py` and the US3 lines of `library/std_gaps`.

- [X] T010 [P] [US3] Create `tools/unicode_width.py`: downloads (to `build/unicode-16.0.0/`, cached)
  `EastAsianWidth.txt`, `emoji/emoji-data.txt`, `extracted/DerivedGeneralCategory.txt` from
  `https://www.unicode.org/Public/16.0.0/ucd/`, checks their SHA-256 against constants in the script
  (record them on the first run, then hard-code), and writes `src/text_width_table.c`: four sorted
  `static const uint32_t` range arrays (zero, wide, emoji, pictographic) per research R5, a header
  comment with the version, the hashes, "generated by tools/unicode_width.py: do not edit" and the
  Unicode License v3 notice. `--check` regenerates in memory and compares with the committed file.
- [X] T011 [P] [US3] Create `tests/text_width.py`: parses the same three files itself (no import of the
  tool), derives each code point's width by R5's per-code-point rules, writes every code point
  0..0x10FFFF except surrogates as one line each (`chr(cp)`, JSON-escaped) to a file, runs one vo
  program printing `text.display_width` per line, and compares; then 50 sequences in a list in the
  script with their expected widths (flags, families with ZWJ, skin tones, keycap `1️⃣`, `☺` with VS16,
  `👍` with VS15, Hangul jamo L+V+T, Devanagari with marks, `e` + U+0301, CJK, fullwidth `Ａ`, tabs and
  controls 0). Append US3 rows to `library/std_gaps` (the contract's five).
- [X] T012 [US3] Run them; confirm failure.
- [X] T013 [US3] Run `tools/unicode_width.py` to generate `src/text_width_table.c`; write
  `src/text_width.c` with `long rt_text_width(Str *s)` (UTF-8 decode; binary search in the tables;
  R5's sequence rules with two state flags: after ZWJ, previous counted width and whether it was Emoji);
  register `__text_width(s) -> int`: `B_TEXT_WIDTH (137)`, `B_LAST`/`B_COUNT` 137, signature `"s>i"`,
  `BU_TEXT_WIDTH` and the static assert term; `std/text.vo` (end): `display_width` with doc comment and
  examples from the contract.
- [X] T014 [US3] Run T011's script and the golden lines; `make quick AREA=text`; zero warnings.

---

## Phase 4: User Story 4 - Small text and identifier helpers (Priority: P3)

**Independent Test**: the US4 lines of `library/std_gaps` and `tests/std_gaps.py --group uuid`.

- [X] T015 [P] [US4] Append US4 rows to `library/std_gaps` (trim_start, trim_end, all-whitespace,
  rfind cases from the contract, `rfind("", "")` is 0) and a test file
  `tests/cases/library/uuid_test.vo` (`test {}`): `uuid4()` twice differ, both match the version-4
  shape, and the first equals the value printed by the same test in the previous run (record it in
  the `.out`: deterministic under `vo test`). Group `uuid` in `tests/std_gaps.py`: 1,000 `uuid4()` from
  `vo run` all distinct and of the shape.
- [X] T016 [US4] `std/text.vo` (end): `trim_start`, `trim_end` (the characters `trim` removes: space and
  ASCII 9–13), `rfind` (byte offset of the last match, -1; `sub` empty → `len(s)`), each with doc
  examples. `std/crypto.vo` (end): `uuid4() -> str uses entropy` per R6 with a doc example checking the
  length and the `-4` (`len(uuid4()) is 36`).
- [X] T017 [US4] Run; `make quick AREA=text` and `AREA=crypto`.

---

## Phase 5: Polish & Cross-Cutting Concerns

- [X] T018 [P] `tests/cases/library/veamo_helpers.vo` (SC-001): veamo's doc examples (`url_encode("a
  b/c") is "a%20b%2Fc"`, `path_encode("19:a_b@unq.gbl.spaces")`, `path_encode("a/b;c")`,
  `base64url_decode("aGk")`, `site("https://www.example.com/a?b")` via `parse_url` and dropping `www.`,
  `rich.trimmed`'s cases via trim_start/trim_end, and three width.vo examples) printed from std calls.
- [X] T019 [P] `site/docs/guide/standard-library.md`: one line in each of the std.text, std.bytes and
  std.crypto sections and a short "Building URLs" note under std.http (encode a query value, a path
  segment, parse a URL); `python3 tests/site_examples.py`.
- [X] T020 [P] `CHANGELOG.md` `## Unreleased`: the functions by module; std.web refuses malformed
  percent escapes (400) where it decoded them leniently; `parse_url` names IPv6 hosts as unsupported
  (spec 088).
- [X] T021 Wire `"std_gaps.py --quick"` and `text_width.py` into `Makefile`'s test list and the `text`
  quick area; `tools/unicode_width.py --check` into the `text` area too; map `src/text_width*.c` and
  the two scripts to `text` in `tools/quick.sh`.
- [X] T022 `python3 tests/ref_examples.py` (unchanged at ≤ 15,200); `make quick` for text, bytes, web,
  http, crypto, docs.
- [X] T023 Write `specs/088-small-std-gaps/results.md`; spec.md Implemented (date; not released; long
  tests pending); `docs/reports/feedback-veamo-2026-12-09.md` row 5 "done (spec 088)". Commit.

---

## Dependencies & Execution Order

- Stories are independent; do them in order US1 → US2 → US3 → US4 (they append to one golden file).
- Within each: tests first (T001/T002, T007, T010/T011, T015), then the code.
- T005 and T008 both edit `std/security.vo`: one after the other.
- Polish after the stories; T018–T020 in parallel; T021 → T022 → T023.

## Parallel Example

```text
Together: T001 + T002 (US1 tests); T010 + T011 (the table generator and its independent check)
Together after the stories: T018, T019, T020
```

## Implementation Strategy

- **MVP**: US1 (URLs) — the most common need and the one with security weight.
- US2 and US3 next; US4 last (small).
- One commit after T023: "spec 088: small standard-library gaps".
