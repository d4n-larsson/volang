# Feature Specification: multipart form bodies

**Created**: 2026-12-30

**Status**: Implemented ([results](results.md))

**Input**: the comparison of vo's library with other languages (2026-12-30). Spec 029 left multipart bodies out.
`web.on_upload` gives the body as bytes, which works when a page sends a file by itself with `fetch`. An ordinary HTML
form, `curl -F` and many webhooks send `multipart/form-data`, and a program must take that apart by hand.

How it serves Principle VI: form bodies are in its scope by name. Boundaries and header quoting are easy to get wrong,
and the data comes from outside.

## Decisions for review

- **D1. A function on what `on_upload` already gives**: `web.form_parts(r: http.BytesRequest) -> result[list[Part]]`,
  where `Part` is `{ name: str; filename: option.Option[str]; content_type: str; body: bytes }`. No new kind of route:
  the size limit and the 413 are `on_upload`'s own.
- **D2. The whole body is in memory**, at most the 16 MiB that `on_upload` allows. Streaming uploads is another feature.
- **D3. Bounded**: at most 100 parts, and 8 KiB of headers in each. More is an `err`. These are not options until a
  program needs them.
- **D4. Strict.** A missing or wrong boundary, a body cut short, or a part without a name is an `err` that begins with
  `bad_request`, so a route that passes it on answers 400.
- **D5. `filename` is what the client claims, nothing more.** It is given as sent, and its doc comment says never to
  use it as a path. So is `content_type`; what the bytes are is for `std.image` or the program to find out.
- **D6. Reading the fields**: `web.part(parts, name) -> result[Part]` gives the only part with that name, and
  `web.part_text(parts, name) -> result[str]` its text. None, or more than one, is a `bad_request`, as two readers
  that pick differently are a known way past checks. Programs that expect several loop over the list.
- **D7. Sending one**: `http.multipart(parts) -> (content type and body)`, as a small record that fits `post_bytes`. The
  boundary comes from a hash of the parts, so the function is pure, and it is checked not to occur in them.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A form with a file reaches the program (Priority: P1)

1. **Given** a form with a text field and a picture, **when** a browser sends it, **then** the program gets both, with
   the picture's bytes unchanged.
2. **Given** `curl -F title=x -F file=@a.png`, **then** the result is the same.
3. **Given** a body that ends in the middle of a part, **then** the answer is 400 and the operation stores nothing.

### User Story 2 - The program sends a form to another service (Priority: P2)

1. **Given** a list of parts, **when** they are sent with `post_bytes`, **then** an independent server reads the same
   parts.
2. **Given** a part whose bytes contain something like a boundary, **then** it still arrives unchanged.

### Edge Cases

- **A request that is not `multipart/form-data`**: an `err` that names the content type it got.
- **Several files in one field**: several parts with the same name, in order.
- **A form with no file chosen**: a part with an empty filename and no bytes; it is given as `some("")`.
- **Quotes, line breaks and non-ASCII in names**: read as browsers write them today (UTF-8, with `%22`, `%0D` and
  `%0A`). `filename*` is ignored, as the form standard forbids it.
- **A name or filename with a line break when sending**: written as browsers do, so it can't add a header.
- **A text part that isn't UTF-8**: `part_text` is a `bad_request`; the bytes are still in `part`.
- **Text before the first boundary or after the last**: ignored, as the standard says.
- **Nested multipart and `Content-Transfer-Encoding`** other than `7bit`, `8bit` or `binary`: an `err`.

## Requirements *(mandatory)*

- **FR-001**: D1 to D6 in `std.web` and D7 in `std.http`, with golden cases for every scenario and edge case.
- **FR-002**: Bodies captured from Firefox, Chromium and curl are among the cases.
- **FR-003**: Splitting takes time in proportion to the body, for any content.
- **FR-004**: The guide on uploads shows a form, `docs/security.md` names D5 and D6, and the CHANGELOG. Any tokens in the
  reference are paid for by shortening other text.

## Success Criteria *(mandatory)*

- **SC-001**: 1,000 random lists of parts survive a round trip through an independent implementation, in both directions.
- **SC-002**: 10,000 mutated bodies give a result or an `err`, never a stop of the program, with no sanitizer report.
- **SC-003**: A 16 MiB body is split in at most 100 ms on x86-64, also when it is full of near-boundaries.

## Assumptions

- Cross-site protection is `std.security`'s, as for other requests: a form can be sent from another site, so a route
  that takes one with a cookie sign-in needs `same_origin`. The guide says so beside the example.
- `application/x-www-form-urlencoded` bodies are not part of this.
