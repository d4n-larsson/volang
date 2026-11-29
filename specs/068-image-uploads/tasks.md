---

description: "Task list for vo-lang spec 068: A service receives images and controls them"
---

# Tasks: A service receives images and controls them

**Input**: Design documents from `specs/068-image-uploads/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R11), data-model.md, contracts/std-image.md,
contracts/std-web.md, quickstart.md

**Tests**: REQUIRED (constitution IV). Each phase's golden cases land first and fail before its code.

**Organization**:
- Setup: vendoring, build rules, the test images, the test area.
- Foundational: the work area and the two builtins wired end to end, answering "not built yet".
  Both image stories stand on it. The web stories (US3, US4) need neither Setup's vendoring nor this
  phase: they can start at once.
- US2 (P1) `info` comes before US1 (P1) `fit`: both are P1, `fit` needs everything `info` does
  (sniffing, header, limits, orientation), and `info` is the smallest proof that the vendored decoder
  works on three platforms.
- US3 (P1) upload route. US4 (P2) bytes answer.
- Polish: the example, reference, site, changelog, fuzzing at scale, the full suite.

## Format: `[ID] [P?] [Story] Description`

## Conventions

- **Signatures, messages and statuses**: contracts/std-image.md and contracts/std-web.md are the
  authority; copy message texts from them. Decisions: research.md R1 to R11. Tables of limits, kinds
  and request paths: data-model.md.
- **Limits, verbatim from data-model.md**: side "16,384 pixels"; pixels "25,000,000"; working memory
  "268,435,456 bytes (256 MiB)"; JPEG quality "85". `Route.max_body`: "0: the body is text", "1 to
  16,777,216: an upload route".
- **Error kinds, verbatim**: `unsupported_media` (415), `bad_image` (422), `image_too_large` (422),
  `invalid` (not a default kind: 500).
- **Vendored files stay unmodified** (constitution). Everything they need is defined in the including
  file before the `#include`. Model for build rules, flags and `VENDOR.md`: SQLite (`SQL_FLAGS` in the
  `Makefile`, `third_party/sqlite/VENDOR.md`, `tools/vendor_sqlite.sh`).
- **Model for a builtin**: `__sha256` of spec 035: `B_SHA256` in `src/vo.h`, the name in
  `builtin_names` in `src/check_expr.c`, `case BU_SHA256` and the `_Static_assert` in `src/rt_call.c`.
- **Golden cases**: `NAME.vo`, `NAME.out`, `NAME.code` (and `NAME.cmd` when the command is not
  `vo run`), as `tests/cases/bytes/`; served cases are step cases (a folder with `main.vo`, `steps`,
  `expected`, model: `tests/cases/web_steps/serve/`). Accept with `--accept` and review the diff.
- **No existing golden case of `web`, `web_steps`, `http`, `serve`, `sse`, `websocket`, `security` may
  change** (FR-016, SC-008). List any that does in results.md and stop.
- **C rules**: zero warnings in vo's own files; no heap pointer held across an allocation unrooted
  (the result `bytes` is allocated last, after everything is read from the input); after T017 run
  `tests/run.sh --stress 1` on `tests/cases/image`.
- `make quick AREA=image` or `AREA=web` between edits; `make test` once, in T040; the gate is not
  run. Never two suites at once.

---

## Phase 1: Setup

- [X] T001 Write `tools/vendor_wuffs.sh` (model: `tools/vendor_sqlite.sh`): fetch
  `release/c/wuffs-v0.4.c` and the license files at tag `v0.4.0-alpha.12`, commit
  `7f70dda95c77b10c087c0908790837b5e9c15713`, of `github.com/google/wuffs` into `third_party/wuffs/`,
  and write `third_party/wuffs/VENDOR.md`: source, tag and commit, the SHA-256 of each kept file,
  license (MIT or Apache-2.0), where security fixes are announced, the configuration macros of
  research R1. Run it and commit the files.
- [X] T002 [P] Write `tools/vendor_stb.sh`: fetch `stb_image_write.h` (v1.19) at a pinned commit of
  `github.com/nothings/stb` into `third_party/stb/`, and write `third_party/stb/VENDOR.md` (commit,
  SHA-256, the public-domain dedication quoted from the end of the file, the macros of research R2).
  Run it and commit the file.
- [X] T003 Create `src/image_wuffs.c`: `#define calloc(n, s) ((void *)0)` and `#define free(p) ((void)0)`
  (used only by the `..._alloc` helpers nobody calls), the configuration macros of research R1 in
  that order, then `#include "../third_party/wuffs/wuffs-v0.4.c"`, then non-static wrapper functions
  with prototypes in `src/vo.h` for exactly what `src/image.c` needs: initialize, `decode_image_config`,
  `workbuf_len`, `decode_frame` for JPEG and for PNG, and the pixel-config getters (width, height,
  whether the format has transparency).
- [X] T004 [P] Create `src/image_stbw.c`: a static `abs`, `#define frexp(v, e) (*(e) = 0, (v))`,
  `STB_IMAGE_WRITE_IMPLEMENTATION`, `STB_IMAGE_WRITE_STATIC`, `STBI_WRITE_NO_STDIO`,
  `#define STBIW_ASSERT(x) ((void)0)`, `STBIW_MALLOC`, `STBIW_REALLOC_SIZED`, `STBIW_FREE` pointing at
  `img_alloc`, `img_realloc`, a no-op (prototypes from `src/vo.h`), then the `#include`, then two
  non-static wrappers: encode JPEG at quality 85 and encode PNG, each through a write callback.
- [X] T005 Add both objects to the `Makefile` with the vendored-code flags (as `SQL_FLAGS`:
  `-nostdinc`, the compiler's headers, `-I third_party/shim`, upstream warnings, `-ffp-contract=off`)
  and `src/image.c` with vo's own flags; add `std/image.vo` to `STD_FILES`. Create `src/image.c` with
  `img_alloc` and `img_realloc` returning 0 and `std/image.vo` empty for now, so that `make`,
  `make ARCH=aarch64` and `make ARCH=riscv64` link. Record `ls -l build/vo` before and after in
  `specs/068-image-uploads/results.md` (SC-009: under 250 KB more; if over, try `-Os` for
  `image_wuffs.o`, 128 KB measured, before anything else).
- [X] T006 [P] Write `tools/make_test_images.py` (Pillow; a developer script) and run it once into
  `tests/cases/image/files/`, committing the files. The set of research R11, 64 by 48 pixels unless
  size is the point, each picture with four differently colored quadrants so a turn or mirror shows:
  JPEG baseline, progressive, 4:4:4, grayscale, CMYK; PNG RGB, RGBA with a transparent quadrant,
  gray, gray+alpha, palette, palette with `tRNS`, 16-bit RGBA, interlaced, animated (two frames);
  JPEG with EXIF orientation 1 to 8; a PNG with an `eXIf` chunk of orientation 6;
  `photo_4000x3000_rot90_gps.jpg` (flat colors to stay small; orientation 6; GPS position, a comment
  `PLANTED-COMMENT`, an EXIF `Make` of `PLANTED-CAMERA`, an embedded thumbnail, an ICC profile); a PNG
  with a `tEXt` chunk `PLANTED-TEXT` and bytes appended after `IEND`; `tall_10000x3.png`; headers
  only: a JPEG and a PNG declaring 60000 by 60000, a PNG declaring 6000 by 4000 16-bit RGBA, a JPEG
  declaring 16385 by 10; each good JPEG and PNG cut at half and with one byte changed in the image
  data; a GIF, WebP, HEIC, AVIF, BMP, TIFF, PDF, SVG, a text file and an empty file (a valid first
  few hundred bytes are enough for each).
- [X] T007 [P] Add the area `image` to `tools/quick.sh`: cases `image doc`, scripts
  `doc_conformance.py`, `std_names.py`, `"image_fuzz.py --count 2000"`; files `src/image*.c`,
  `std/image.vo`, `third_party/wuffs/*`, `third_party/stb/*`, `tests/image_*.py` select it.

---

## Phase 2: Foundational (the work area and the builtins)

**Blocks US2 and US1. Does not block US3 or US4.**

- [X] T008 In `src/image.c`: the work area of research R4. One mapping of 268,435,456 bytes made on
  first use (`mmap`, private, anonymous, no reserve; failure is the existing out-of-memory runtime
  error R0006); `img_alloc(n)` hands out 16-byte-aligned pieces in order and returns 0 when the area
  is full; `img_realloc(p, old, new)` grows the last piece in place and otherwise allocates and
  copies; `img_reset()` gives the pages back (`madvise(MADV_DONTNEED)`) and resets the pointer, and
  is called at the start and at the end of each builtin. Under `#ifdef VO_ASAN` the pieces come from
  the hosted `malloc` (kept in a list, freed in `img_reset`, the 256 MiB total still enforced) so the
  sanitizer sees a write past any piece. Mark it `ponytail:` with the text of R4.
- [X] T009 Add the builtins of research R9: `__image_info(b: bytes) -> result[list[int]]` and
  `__image_fit(b: bytes, max_w: int, max_h: int, format: int) -> result[bytes]` in `src/vo.h` (ids
  after the last one, prototypes), `src/check_expr.c` (names, types, no effect) and `src/rt_call.c`
  (dispatch, the `_Static_assert`), both answering `err("invalid: not built yet")` from `src/image.c`.
- [X] T010 Write `std/image.vo` per contracts/std-image.md: the record `Info`, `info`, `fit`
  (mapping `"jpeg"` to 1 and `"png"` to 2, `invalid: format \`X\` is not \`jpeg\` or \`png\``, and
  `invalid: max_w and max_h must be at least 1`, both before the builtin is called) and
  `content_type`; a doc comment with at least one example line on each that `vo test` can run without
  a file (the `invalid` cases, `content_type("png")`, `info(bytes.from_text(""))`).

**Checkpoint**: `vo doc std.image` prints the module; `image.fit(b, 0, 5, "jpeg")` is the `invalid` err.

---

## Phase 3: User Story 2 - Look before accepting (Priority: P1)

**Goal**: `image.info(b)` answers format, width and height as shown, from the header only, or an err.

**Independent Test**: `make quick AREA=image` on the `info_*` cases, natively and with
`ARCH=aarch64` and `ARCH=riscv64`.

### Tests (first; they fail until T014)

- [X] T011 [P] [US2] Golden case `tests/cases/image/info_formats.vo`: a program that reads every good
  JPEG and PNG of `tests/cases/image/files/` in name order and prints `NAME FORMAT WIDTH by HEIGHT`.
  Expected: 64 by 48 for orientations 1 to 4, 48 by 64 for 5 to 8 and for the `eXIf` PNG, 3000 by
  4000 for the photo, 10000 by 3 for the tall PNG.
- [X] T012 [P] [US2] Golden case `tests/cases/image/info_errors.vo`: the same over the other files,
  printing `NAME` and the err. Expected, with the message texts of contracts/std-image.md:
  `unsupported_media` naming GIF, WebP, HEIC or AVIF, BMP, TIFF, PDF, SVG, and "not an image" for the
  text and the empty file; `image_too_large` with the declared size for the two 60000 by 60000
  headers and the 16385 by 10 JPEG, and with the memory need for the 6000 by 4000 16-bit PNG;
  `bad_image` for a file cut inside its header. Files damaged after the header answer as good files
  here.

### Implementation

- [X] T013 [US2] In `src/image.c`: the sniffing table of research R5 (JPEG `FF D8 FF`, PNG signature;
  names for GIF, WebP, HEIC/AVIF by `ftyp`, BMP, TIFF, PDF, SVG or XML text; else not an image), and
  the orientation reader: JPEG segments before the first scan to `APP1` starting `Exif\0\0`, PNG
  chunks before `IDAT` to `eXIf`, then the TIFF header (both byte orders) and tag 0x0112 of the first
  directory; every offset and length checked against the segment and the input; anything unreadable
  or outside 1 to 8 is orientation 1.
- [X] T014 [US2] In `src/image.c`: `__image_info`. Reset the work area, sniff, allocate the decoder
  struct, run `decode_image_config` on the whole input, map the decoder's status with the error table
  of research R7 (its "unsupported ..." messages to `unsupported_media` with the variant named,
  truncated or bad header to `bad_image`), check the three limits in this order: side, pixels, then
  working memory = the decoder's `workbuf_len` maximum + width × height × (3, or 4 with
  transparency); read the orientation and swap width and height for 5 to 8; reset; answer
  `[format, width, height]`. Accept T011 and T012.
- [X] T015 [US2] Run `make quick AREA=image ARCH=aarch64` and `ARCH=riscv64`; both pass on the same
  expected output. Time `info` on the photo and on the 60000 by 60000 header natively (SC-005,
  SC-007: under 1 ms each) and record the numbers in `specs/068-image-uploads/results.md`.

**Checkpoint**: a service can look at an upload and refuse it by size.

---

## Phase 4: User Story 1 - Make a picture safe to store (Priority: P1)

**Goal**: `image.fit(b, max_w, max_h, format)` answers an upright, metadata-free JPEG or PNG that fits
the box, byte-identical on the three platforms, or an err.

**Independent Test**: `make quick AREA=image` on the `fit_*` cases on the three platforms;
`python3 tests/image_check.py`; `python3 tests/image_fuzz.py --count 20000` natively and under
`build-instrumented`.

### Tests (first; they fail until T021)

- [X] T016 [P] [US1] Golden case `tests/cases/image/fit_results.vo`: for every good file, fit to 32 by
  32 as JPEG and as PNG, and print `NAME -> FORMAT WIDTH by HEIGHT BYTES sha256` using `info` on the
  result; plus the photo to 512 by 512 (expected 384 by 512), `tall_10000x3.png` to 100 by 100
  (expected 100 by 1), and a 64 by 48 file to 512 by 512 (expected 64 by 48: never larger).
- [X] T017 [P] [US1] Golden case `tests/cases/image/fit_clean.vo`: fit the photo and the `tEXt` PNG to
  both formats without scaling (a box of 16384 by 16384) and print, for each result, whether its
  bytes contain any of `Exif`, `ICC_PROFILE`, `eXIf`, `tEXt`, `iCCP`, `PLANTED-COMMENT`,
  `PLANTED-CAMERA`, `PLANTED-TEXT`, and whether it is shorter than its input. Expected: none found
  (SC-002).
- [X] T018 [P] [US1] Golden case `tests/cases/image/fit_errors.vo`: fit every bad file to 32 by 32.
  Expected: the errs of T012, and `bad_image: the JPEG is cut off or damaged` /
  `bad_image: the PNG is cut off or damaged` for the files cut at half; for the files with one byte
  changed, either a result or `bad_image`, whichever the accepted run gives, the same on every
  platform; `invalid` for a box of 0 and for format `"webp"`.
- [X] T019 [P] [US1] Golden case `tests/cases/image/fit_alpha.vo`: the RGBA PNG with a transparent
  quadrant fitted to 32 by 24 as PNG and as JPEG; decode the PNG result again is not possible in vo,
  so print the hashes, and leave the pixel check to T022 (transparent stays transparent in PNG, is
  white in JPEG, and the colors beside it are not darkened).
- [X] T020 [P] [US1] Write `tests/image_check.py` (Pillow): run a vo program that writes `fit`'s
  results for every good file at three boxes into a temporary directory; for each result check that
  Pillow opens it, that format and size are as expected, that the mean color of each quadrant is
  within 2 of Pillow's own `reduce`/`resize(..., Image.BOX)` of the upright input (JPEG results:
  within 6), and the transparency rules of T019. `--speed`: the timings of SC-005 on a 12-megapixel
  JPEG made on the spot, native build only.

### Implementation

- [X] T021 [US1] In `src/image.c`: `__image_fit`, in this order (data-model.md, "The work area"):
  everything `__image_info` does; work buffer and pixel buffer from the area (RGB, or RGBA not
  premultiplied when the file has transparency); `decode_frame` with the input given in slices of
  64 KiB and `POLL` between slices (research R6), statuses mapped by the error table, a "short read"
  at the end of the input being `bad_image`; the result size by the integer rule of research R3
  applied to the size as shown; the area average of R3 (horizontal sums into a row buffer, vertical
  accumulation, 64-bit sums, rounding to nearest, alpha-weighted colors, `POLL` every 64 rows), or a
  plain copy when nothing is scaled; the turn or mirror for orientations 2 to 8 on the small result;
  for JPEG output with alpha, flatten onto white; encode through `src/image_stbw.c` into the area
  (an allocation that fails anywhere is `image_too_large` with the memory message); copy the encoded
  bytes into a new `bytes` value last; reset. Mark the filter `ponytail:` with the text of R3.
  Accept T016 to T019 after reading every line of the diff.
- [X] T022 [US1] Run `python3 tests/image_check.py`; fix what it finds (orientation tables and edge
  weights are where mistakes hide) and accept changed hashes again. Then `tests/run.sh --stress 1`
  on `tests/cases/image`.
- [X] T023 [US1] Run `make quick AREA=image ARCH=aarch64` and `ARCH=riscv64`: every hash of T016 to
  T019 must equal the native one (SC-003). If a JPEG hash differs, stop and report: the way out is
  research R2's alternative (an integer JPEG encoder of vo's own), a change of plan, not a patch to
  the vendored file.
- [X] T024 [US1] Write `tests/image_fuzz.py` (model: `tests/bytes_fuzz.py`): seeded mutations of the
  good files (bit flips, cuts, a segment or chunk repeated or dropped, lengths and dimensions
  overwritten, two files spliced) written to a temporary directory in batches of 1,000; one vo
  program per batch that calls `info` and `fit(b, 32, 32, ...)` on each and prints one line per
  file; every line must be a result or start with one of the four kinds, and the program must exit
  0. `--count N` (default 1,000,000), `--seed S`. Run `--count 20000` natively, then
  `make instrumented` and the same with `VO_BIN=build-instrumented/vo`. Add
  `"image_fuzz.py --count 20000"` and `image_check.py` to the script list of `make test`, and
  `image_fuzz.py` (full count) to the bytes line of `gate-step` in the `Makefile`.
- [X] T025 [US1] Run `python3 tests/image_check.py --speed` (SC-005: under 1 s for 12 megapixels to
  1024 by 1024) and record the numbers in `specs/068-image-uploads/results.md`.

**Checkpoint**: `std.image` is complete; with `http.serve_bytes` a service can already accept pictures.

---

## Phase 5: User Story 3 - A route that receives a file (Priority: P1)

**Goal**: `web.on_upload` routes receive bytes up to a stated limit, inside the application's steps
and error handling.

**Independent Test**: `make quick AREA=web`: the new cases pass and no existing case changes.

### Tests (first)

- [X] T026 [P] [US3] Golden case `tests/cases/web/bytes_unchanged.vo`, written and accepted **before**
  any change to `std/web.vo` and unchanged after: an app with a text route, a step that logs method,
  path and body length, and an authentication step; requests through `handle_request` covering 200,
  404, 405, OPTIONS, HEAD and the 401. Step case `tests/cases/web_steps/not_utf8/`: a served app, a
  POST with the body `FF FE` to a JSON route; expected: the bare 400 with no body and no line from
  the logging step (FR-016).
- [X] T027 [P] [US3] Golden case `tests/cases/web/upload.vo` (fails until T030), all through
  `handle_bytes` with requests made by `bytes_request(request(...), body)`: an `on_upload("PUT",
  "/users/{id}/avatar", 1000, op)` whose operation answers the body's length and `vars["id"]`;
  bodies of 0, 999, 1000 bytes of `FF`, and a UTF-8 body (the operation gets the bytes in all four);
  1001 bytes: the 413 problem with detail `the body is 1001 bytes; at most 1000`, operation not run;
  the logging step's line for the `FF` body shows body length 0, for the UTF-8 body its length; with
  the authentication step and no credentials: 401, operation not run; with credentials: the
  operation sees `X-Identity` in the request's headers; `FF` bytes to the text route of the same
  app: the bare 400 and no step line; an operation that returns
  `err("unsupported_media: x")`, `err("bad_image: x")`, `err("image_too_large: x")`: 415, 422, 422
  problems; an app whose `errors` maps `bad_image` to 400: 400.
- [X] T028 [P] [US3] Golden case `tests/cases/web/upload_routes.vo` (fails until T030): `serve_app`
  with `on_upload` whose `max_bytes` is 0, is 16777217, or whose method is `GET` returns an err that
  names the route, before serving; an upload route and a text route with the same method and
  pattern collide as two text routes do.

### Implementation

- [X] T029 [US3] In `std/web.vo`: add `max_body: int` to `Route` (set to 0 in `route` and
  `on_request` and wherever a `Route` is built in `std/` and `examples/`; find them with
  `vo query refs`); add `handle_bytes(app, ctx, r: http.BytesRequest) -> http.BytesResponse`
  following research R8 points 1 to 3 and the table "A request on its way through `std.web`" of
  data-model.md: the body checked once; `chain` and `dispatch` take the bytes and a flag "was text"
  as arguments; in `dispatch` the bare 400, the 413 problem, and for an upload route the body handed
  to `run` by `__raw_text`; `handle_request` becomes `handle_bytes` on the text's bytes with the
  answer's body as text; `serve_app` uses `http.serve_workers_bytes` with `handle_bytes`. T026 must
  still pass unchanged, with every existing case of the areas named in Conventions.
- [X] T030 [US3] In `std/web.vo` per contracts/std-web.md: `on_upload` (its `run` turns the body back
  with `__bytes_of_text` and builds the `http.BytesRequest` from the request as the steps left it),
  `bytes_request`, the `max_body` and method checks in `check_routes` (and the 500 from
  `handle_bytes`), the three default kinds in `answer_of`; doc comments with example lines on each
  new function. Accept T027 and T028.
- [X] T031 [US3] Step case `tests/cases/web_steps/upload/`: a served app with an upload route of
  5,000,000 bytes that answers the length; send 2 MB (expected 200 and the length), 6 MB (expected
  the 413 problem), and 100 MB (expected the runtime's bare 413 and the connection closed), and
  after it the 2 MB request again succeeds; record the server's peak memory during the 100 MB
  request in `specs/068-image-uploads/results.md` (SC-006: growth of at most 16 MiB).

**Checkpoint**: an upload route with `image.fit` in its operation stores a controlled picture.

---

## Phase 6: User Story 4 - A route that answers with a file (Priority: P2)

**Goal**: an operation answers with bytes and a content type.

**Independent Test**: `make quick AREA=web` on the `bytes_reply` cases and the served download.

### Tests (first; they fail until T034)

- [X] T032 [P] [US4] Golden case `tests/cases/web/bytes_reply.vo`: an `on_request("GET", ...)` route
  answering `bytes_reply(200, "image/png", b)` with `b` holding every byte value 0 to 255; through
  `handle_bytes`: status 200, body equal to `b`, headers `Content-Type: image/png` and
  `X-Content-Type-Options: nosniff`, no `Vo-Body`, no `Vo-Route`; a step that adds
  `Cache-Control: max-age=60` and changes nothing else: the header is there and the body is still
  `b`; HEAD: the same headers and an empty body; through `handle_request`: the 500 problem
  `the answer is bytes: call handle_bytes`; a `bytes_reply` of UTF-8 bytes through `handle_request`:
  the text; a request header `Vo-Body: base64` sent by a client changes nothing.
- [X] T033 [P] [US4] Step case `tests/cases/web_steps/download/`: the app of T031 plus a GET route
  that answers the last upload with `bytes_reply`; PUT 300,000 bytes of every value, GET it with
  `http.get_bytes` from a second vo program; expected: equal bytes, `Content-Length: 300000`, the
  two headers.

### Implementation

- [X] T034 [US4] In `std/web.vo` per contracts/std-web.md and research R8 points 4 and 5:
  `bytes_reply` (base64 body, `Content-Type`, `X-Content-Type-Options: nosniff`, `Vo-Body: base64`);
  in `handle_bytes`, after the chain: an answer with `Vo-Body: base64` is decoded and the header
  removed (a body that does not decode: the 500 problem), any other answer is its text's bytes;
  `Vo-Body` is dropped from incoming requests beside `X-Identity`; the text entry's 500. Mark
  `ponytail:` with the text of R8. Accept T032 and T033; T026 still unchanged.

**Checkpoint**: upload, control, store, serve: all inside `std.web`.

---

## Phase 7: Polish & Cross-Cutting Concerns

- [X] T035 [P] Write `examples/avatars/` (model: `examples/notes-api/`): `src/main.vo` with
  `PUT /users/{id}/avatar` (`on_upload`, 5,000,000 bytes; `image.info` refusing more than 4096 a
  side with a 422; `image.fit(b, 512, 512, "jpeg")`; stored as a blob in SQLite with its width and
  height) and `GET /users/{id}/avatar` (`bytes_reply` with `image.content_type`), tests through
  `handle_bytes` using two small files copied from `tests/cases/image/files/`, and a `README.md`
  with the `curl` lines of quickstart.md step 4. At most 40 lines of code for the two operations
  and the routes (SC-001). Add it to `examples/README.md` and make `tests/build_examples.py` pass.
- [X] T036 [P] `docs/reference.md`, per research R10: add the `std.image` row, add `on_upload`,
  `bytes_reply` to the `std.web` row, and cut the same number of words from the `std.sqlite` and
  `std.tcp` rows; `python3 tests/ref_examples.py` passes; state "growth: 0 words" in the changelog
  entry.
- [X] T037 [P] `site/docs/guide/standard-library.md`: a section "std.image: pictures from users"
  (what `fit` guarantees, the limits, the four kinds, memory per pixel, what is not accepted and
  that a wide-gamut photo may look slightly less saturated); `site/docs/guide/apis.md`: a section on
  upload routes and bytes answers with the example of contracts/std-web.md and the client's `fetch`
  line. Examples must pass `tests/site_examples.py`. No specs, roadmap or development content on the
  site.
- [X] T038 [P] `CHANGELOG.md`: `std.image`; `on_upload`, `bytes_reply`, `handle_bytes`,
  `bytes_request`; `Route` has a new field `max_body` (a program that writes `new Route { ... }`
  adds `max_body: 0`); the vendored libraries and their licenses. Add `docs/roadmap.md`'s row for
  spec 068.
- [X] T039 Run quickstart.md steps 1 to 4 by hand and fix what differs from "Expected" (in the code,
  or in quickstart.md where the document was wrong).
- [X] T040 Run `make test` once. Then write `specs/068-image-uploads/results.md`: each success
  criterion SC-001 to SC-009 with its measured number or the case that holds it, the executable's
  size on the three platforms, any existing golden case that changed, and what the fuzzer found;
  set the spec's status to Implemented. The 1,000,000-input fuzz run (SC-004) and the gate are run
  only when asked: say in results.md whether they were.

---

## Dependencies & Execution Order

- **Setup** T001–T007: T003 needs T001; T004 needs T002; T005 needs T003 and T004. T006 and T007 are
  independent of the rest.
- **Foundational** T008–T010, in order; needs T005.
- **US2** (T011–T015) needs Foundational and T006. **US1** (T016–T025) needs US2.
- **US3** (T026–T031) needs nothing from the phases above: it can start first or run beside them.
  T026 must be accepted before T029. **US4** (T032–T034) needs T029.
- **Polish**: T035 needs US1, US3 and US4; T036–T038 need the names final (after T030 and T034);
  T039 and T040 are last.

### Parallel Opportunities

- T001 with T002; T006 and T007 with everything in Setup.
- The image half (T008–T025) with the web half (T026–T034): different files throughout
  (`src/`, `std/image.vo` against `std/web.vo`).
- Within a story, the test tasks marked [P] (T011–T012; T016–T020; T026–T028; T032–T033).
- T035 to T038.

Two test suites are never run at the same time: parallel work shares one `make quick` at a time.

## Implementation Strategy

**MVP**: Setup, Foundational, US2, US1 (T001–T025). `std.image` alone already closes the gap for a
service on `http.serve_bytes`, and it carries all the risk of the feature: the vendored decoder on
three platforms, identical bytes (T023) and hostile input (T024). If T023 or T024 fails, the plan
changes before any of the web work depends on it.

**Then** US3 (upload routes), **then** US4 (bytes answers), each ending in a checkpoint where the
suite is green and existing cases are unchanged. **Last** the example and the documents.
