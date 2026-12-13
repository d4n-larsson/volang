# Results: Spec 117, the std second batch

**Status:** Implemented, 2026-12-13.

## What shipped

| Module | Items |
|---|---|
| std.time | `http_date`, `parse_http_date`, `mail_date`, `weekday_name`, `month_name`, `ago` |
| std.crypto | `sha256_hex`, `random_token`, `same_text` |
| std.bytes | `to_text_lossy` (builtin 148 `__bytes_lossy`, src/bytes.c), `from_latin1`, `without_bom` |
| std.math | `floor_div`, `floor_mod` |
| std.json | `quote`, `encode` |
| std.security | `sign_webhook`, `check_webhook` |
| std.csv (new) | `parse_csv`, `write_csv` |
| std.text | `fill_template` |

## Checked against

| Check | Inputs | Result |
|---|---|---|
| `http_date`, `parse_http_date` (3 forms), `mail_date` against Python's `email.utils` | 10,000 instants, 1900–2100, random offsets | all equal |
| `to_text_lossy` against Python's `decode("utf-8", "replace")`; `floor_div`/`floor_mod` against `//` and `%`; `quote` read back by Python's `json` | 10,000 rows | all equal |
| `sign_webhook` against Python's `hmac` | 2,000 rows | all equal |
| `write_csv` against Python's `csv.writer` (QUOTE_MINIMAL, CRLF), and `parse_csv(write_csv(rows))` | 5,000 tables, `,` and `;` | all equal, all read back |
| SC-001 rows: vo-mail `date_of`, veamo's day label, kvitter `hash_of` and its verify mail, voke `text_of`, voledger's decode and `split_quoted`, vorelay's `sign` | golden cases | same values |
| `small_helpers` under GC stress interval 1 | | passes |

Golden cases: `library/dates_text`, `dates_names`, `small_helpers`, `token_size`, `webhooks`, `csv_fill`,
`csv_sep`. Script groups: `std_batch.py` `dates` (extended), `helpers` and `csv` (new).

## Changes from the plan, found while implementing

- `ago(then_ms, now_ms)` became `ago(then_ms, at_ms)`: `now_ms` is a builtin and cannot name a parameter (E0203).
- `csv.parse` and `csv.write` became `parse_csv` and `write_csv`: `write` is a builtin (E0202). The pair
  matches std.json's `parse_json` and `write_json`.
- `text.fill` became `fill_template`: `fill` is the parameter name of `pad_left` and `pad_right` (E0203).
- `json.encode` returns `str`, not `result[str]`: `to_json` already writes NaN and the infinities as `null`.
- `mail_date` zero-pads the day (`Sun, 06 Nov 1994 ...`), as `http_date` and Python's `email.utils` do.
- `write_csv` quotes a row whose only field is empty (`""`), as Python's writer does, so it reads back as
  `[""]` and not as an empty line.
- Reference: the std.csv row was paid for by cuts in the std.http, std.workers and std.sqlite rows; the
  budget is at 15,200 of 15,200.

## Suite

`make test`: the first full run found listing additions (`doc/all_json`) and seven recording
fingerprints that change with std (`record_replay`, `redact`, `stable`, `redact_tcp` step cases), all
checked as shifts only and accepted, and one `https_serve` renew timing failure under load that passes
alone. After the acceptances: golden cases 1711/1711, step cases 448/448, scripts otherwise clean, the
examples and `diff_engines` (1000 programs, 0 disagreements) pass.
