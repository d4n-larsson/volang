# Feature Specification: writing gzip, compressed answers, zip files

**Created**: 2026-12-30

**Status**: Stories 1 and 2 implemented ([results](results.md)); zip (Story 3) waits for a program, as D6 says

**Input**: the comparison of vo's library with other languages (2026-12-30). Spec 085 added `bytes.from_gzip` and left
writing out, as no program needed it. vo can read gzip but not make it, and has no archives for programs.

How it serves Principle VI: exports, backups, and uploads to other services are often expected as gzip, and JSON answers
become several times smaller.

## Decisions for review

- **D1. Three parts, each useful alone**: gzip data (Story 1), compressed answers (Story 2), zip files (Story 3).
- **D2. `bytes.to_gzip(b) -> bytes`.** No level to choose. Pure: the header has no time and no name, so the same bytes
  give the same result on every platform.
- **D3. Which compressor is the plan's first task.** The vendored stb has a small one, used for PNG. If it is within 15%
  of `gzip -6` in size on spec 085's corpus, it is used; otherwise the plan compares a vendored alternative with one of
  our own.
- **D4. Compressed answers are a step the program adds**, `web.compressed()`, never the default:
  - A proxy in front of the service often does it already.
  - Compressing a secret together with text an attacker chooses leaks the secret through the size (the BREACH attack).
    The documentation says this first, and shows how to use the step only for some paths.
- **D5. What the step compresses**: answers of at least 1,024 bytes, of a text or JSON type, to a client whose
  `Accept-Encoding` allows gzip, without a `Content-Encoding` of their own. It sets `Vary: Accept-Encoding` also when it
  doesn't compress. Event streams are not touched. If the result isn't smaller, the original is sent.
- **D6. Zip waits for a program.** Nothing in hand reads or writes zip, so Story 3 records the shape and is not built
  until something does. It would be a package in vo, over builtins for raw DEFLATE, not a module of std. Tar needs no
  compression of its own, so a package can add it today.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A program makes a .gz file (Priority: P1)

1. **Given** any bytes, **when** they are compressed, **then** `from_gzip` and the `gzip` tool both give them back.
2. **Given** the same bytes on the three platforms, **then** the results are identical.

### User Story 2 - A large JSON answer is sent compressed (Priority: P2)

1. **Given** an app with the step, **when** a client that accepts gzip asks for a 100 KB list, **then** the answer has
   `Content-Encoding: gzip` and decompresses to the same JSON.
2. **Given** a client without `Accept-Encoding`, or with `gzip;q=0`, **then** the answer is as without the step, plus
   `Vary`.
3. **Given** an image, a 200-byte answer, a 204 or an event stream, **then** it is not compressed.

### User Story 3 - A program reads and writes a zip file (Priority: P3, only when a program needs it)

1. **Given** a list of names and contents, **when** a zip is written, **then** `unzip` gives the same files.
2. **Given** a zip whose names lead outside (`../x`, `/etc/x`), or that expands past a given limit, **when** it is read,
   **then** it is an `err`.

### Edge Cases

- **No bytes**: a valid gzip file of nothing.
- **Bytes that don't compress**: the result is at most 0.1% and 64 bytes larger.
- **`HEAD`**: the same headers as `GET` would give, and no body.
- **An `ETag` set by the program**: a strong one is made weak on a compressed answer, as the bytes differ.
- **Several workers and large answers**: compressing holds up the worker; D5's cost is measured (SC-003).

## Requirements *(mandatory)*

- **FR-001**: D2 and D3, with golden cases and a round trip over spec 085's corpus.
- **FR-002**: D4 and D5 in `std.web`, with cases for each scenario and edge case.
- **FR-003**: `docs/security.md` describes BREACH and what D4 does about it.
- **FR-004**: The site's guide and the CHANGELOG. Any tokens in the reference are paid for by shortening other text.

## Success Criteria *(mandatory)*

- **SC-001**: 10,000 random and mutated inputs come back unchanged through the `gzip` tool, with no sanitizer report.
- **SC-002**: The corpus is at most 15% larger than with `gzip -6`.
- **SC-003**: Compressing a 100 KB JSON answer takes at most 3 ms on x86-64.
- **SC-004**: `make test` passes.

## Assumptions

- Brotli and zstd, compressing request bodies, and decompressing answers in the HTTP client are out of scope.
- Compressing piece by piece, for data larger than memory, is out of scope.
