# Results

2026-12-30. Both stories are built: `web.form_parts`, `web.part` and `web.part_text` read a form, `http.multipart` makes one.

## Success criteria

| | Result |
|---|---|
| SC-001 | 1,000 random lists of parts each way against Node's FormData (undici 8.14.1), no difference |
| SC-002 | 10,000 mutated bodies: parts, or an `err` that begins with `bad_request` or `unsupported_media`; no report from the ASan and UBSan build. GC stress at interval 1 passes |
| SC-003 | 16 MiB on x86-64, best of 5 in each of several runs: one file 4–6 ms, near-boundaries 14–22 ms, lines of CR 33–47 ms, CRLF 35–78 ms. With every core busy CRLF took up to 375 ms, so `make test` allows 1 s |
| `make test` | 1,803 golden cases pass, and 101 of 102 scripts. The last, `form_parts.py`, failed on its 100 ms limit beside the other scripts; it passes with the limit above, and alone with 100 ms. The suite was not run again after that change to the script |

Mutated bodies and round trips are in `tests/form_parts.py`; round trips are left out where there is no `node`.

FR-002: the bodies in `tests/cases/web/form_parts_test.vo` were captured from Chromium 1260 and Firefox 1490 of Playwright, which
filled in and submitted a page's form, and from curl 8.5.0. A vo server was also tried with curl and with vo's own `post_bytes`.

## Choices the spec left open

- **`Part` is in `std.http`**, not `std.web` (D1), since `http.multipart` takes it and `std.web` imports `std.http`.
- **Another content type is `unsupported_media`**, answered 415, as for the other routes' inputs. D4's `bad_request` is for the
  form itself.
- **A line that only begins like the boundary is an `err`**, and so are spaces after a boundary, which the mail standard allows and no
  sender tried here writes.
- **A backslash before a quote is not an escape**, as browsers write names. curl before 7.81 wrote `\"` for a quote in a name, from
  memory; such a form is answered 400.
- **When sending**, a content type that is not printable ASCII becomes `application/octet-stream`, and `""` writes no header.
- **A name that holds `%22`, `%0D` or `%0A` as text** is read as the character it stands for. Browsers do not escape the `%`, so
  the two cannot be told apart.

## Also changed

- A builtin, `__find_from`, searches from an offset. `text.find_from` uses it, and is now as fast as `find`.
- `vo doc` on a `std` module with errors stops with those errors; it crashed. Only a change to `std` itself could show it.
  `tests/doc_conformance.py` fails when `vo doc` does, where it left the module out without a word.
