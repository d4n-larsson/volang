# Research: A service receives images and controls them

Measurements below were made on 2026-11-29 on the x86-64 development machine with gcc, and under
`qemu-aarch64` and `qemu-riscv64` where three platforms are named. Test images: 4000 by 3000 (12 million
pixels), made with Pillow.

## R1. The decoder: Wuffs, not stb_image

**Decision**: vendor Wuffs v0.4.0-alpha.12 (commit `7f70dda95c77b10c087c0908790837b5e9c15713`,
2026-10-20), the single file `release/c/wuffs-v0.4.c`, under `third_party/wuffs/`. It is compiled into
one object by `src/image_wuffs.c`, which sets the configuration and includes it:

```
WUFFS_IMPLEMENTATION, WUFFS_CONFIG__STATIC_FUNCTIONS, WUFFS_CONFIG__AVOID_CPU_ARCH,
WUFFS_CONFIG__MODULES with ADLER32, BASE, CRC32, DEFLATE, JPEG, PNG, ZLIB,
WUFFS_CONFIG__DST_PIXEL_FORMAT__ENABLE_ALLOWLIST with ALLOW_RGB and ALLOW_RGBA_NONPREMUL
```

**Rationale**:

- The request named `stb_image`. Its own header (v2.34) opens with a security note: "If security is a
  priority, consider using Wuffs instead". An upload from a stranger is the case that note is about.
- Wuffs is written in a language whose compiler proves every array index and every arithmetic
  operation in range; the C file is generated from it. It allocates nothing: the caller gives it the
  decoder struct (16 KB for JPEG, 45 KB for PNG), a work buffer whose size the decoder states after
  reading the header, and the pixel buffer. It uses no floating point in these modules.
- It fits the constitution without a patch. Measured: the file compiles with vo's own flags
  (`-ffreestanding -nostdinc`, the compiler's headers and `third_party/shim`) with no change to the
  shim. Undefined symbols: `memcpy`, `memmove`, `memset` (vo has them) and `calloc`, `free`, used only
  by the `..._alloc` helpers nobody calls; `image_wuffs.c` defines both away as macros before the
  include, so the vendored file stays unmodified.
- `WUFFS_CONFIG__AVOID_CPU_ARCH` removes every SIMD path, so one C path runs on the three platforms.
- License: MIT or Apache-2.0 at the user's choice; both are allowed. Pinned to a tag and its commit:
  the 0.4 line has only alpha tags (0.3, the last stable line, has no JPEG decoder), which the
  constitution covers ("or, when the upstream publishes no releases, to a commit").
- Formats (FR-004), from the file's error list and a run on test images: baseline and progressive
  JPEG, 4:2:0 and 4:4:4, grayscale, Adobe CMYK; every PNG color type and depth, interlaced, animated
  (first frame). Refused by the decoder: arithmetic coding, lossless, hierarchical and 12-bit JPEG,
  which browsers do not show either. These are `unsupported_media`.
- Measured decode time, 12 million pixels, scalar code: baseline JPEG 187 ms, progressive 422 ms,
  4:4:4 265 ms, CMYK 187 ms, PNG RGBA 190 ms. The header of each was answered after reading 33 to 177
  bytes.
- Measured size: 170 KB of code at `-O2` (128 KB at `-Os`) in a 12.2 MB executable.

**Alternatives considered**:

- `stb_image`: smaller (0.3 MB of source) and public domain, but by its own
  account not the choice for hostile input, with a history of memory-safety reports; it needs
  `malloc`, `realloc` and `free`, which vo does not have. Rejected for the trust boundary.
- libjpeg-turbo with libspng or libpng: hardened by long use, but two or three libraries, a build
  system to replace, assembly to switch off, `setjmp` error handling and a C library to provide.
- vo's own decoders on `src/inflate.c`: a PNG decoder is small, a progressive JPEG decoder is not
  (about 1,500 lines), and it would be new, unreviewed parsing code exactly where it matters most.
- An external program (`process.run_with_bytes`): not available in a `scratch` image (the spec's
  starting point).

## R2. The encoder: stb_image_write

**Decision**: vendor `stb_image_write.h` v1.19 (public domain) under `third_party/stb/`, pinned to a
commit of `nothings/stb` (the project publishes no releases), compiled by `src/image_stbw.c` with
`STB_IMAGE_WRITE_STATIC`, `STBI_WRITE_NO_STDIO`, `STBIW_ASSERT` off, and `STBIW_MALLOC`,
`STBIW_REALLOC_SIZED`, `STBIW_FREE` pointing at the work area of R4. JPEG at quality 85 (the library
then writes 4:2:0 chroma), PNG at the library's default compression level.

**Rationale**:

- An encoder is not a trust boundary: its input is a pixel buffer vo made, of a size vo chose.
- Measured: it compiles against the shim with two names missing. `frexp` is used only by the HDR
  writer, which is dead code here; `abs` is used by the PNG filter choice. `image_stbw.c` defines
  both before the include (`abs` as a static function, `frexp` as a macro), no patch. 17 KB of code.
- Its JPEG encoder uses `float` arithmetic (the DCT and quantization), which Principle III makes a
  question. Measured: 16 JPEGs (1, 2, 3 and 4 components, qualities 50 to 95, 1031 by 777 pixels of
  gradient and noise) and 2 PNGs hash to the same value on x86-64 at `-O0`, `-O2` and
  `-O3 -march=native`, on ARM64 and on RISC-V, all with `-ffp-contract=off` (already in `CFLAGS`). The
  code uses only `+ - * /` on `float` and conversion to `int` of values in range, which IEEE 754
  fixes; no library function. The golden cases print a hash of every result, so the three platforms'
  test runs hold this from now on (SC-003).
- It includes a zlib compressor, which vo does not have (`src/inflate.c` only decompresses).

**Alternatives considered**: vo's own encoders (a JPEG encoder with an integer DCT is about 350 lines,
a PNG encoder needs a deflate compressor of about 200): more code to own for no gain while the
measured output is identical. `STBIW_ZLIB_COMPRESS` with a compressor of vo's own: none exists.

## R3. Scaling: vo's own area average, in integers

**Decision**: `src/image.c` scales with an area average: a result pixel is the mean of the input
pixels it covers, with exact integer weights for the pixels cut by its edges, 64-bit sums and
rounding to nearest. Horizontal pass into a row buffer, then vertical accumulation, so no
intermediate image. With an alpha channel the colors are weighted by alpha (and a fully transparent
result pixel is 0, 0, 0, 0), so transparent edges do not darken. About 80 lines.

Result size, in integers: with input `sw` by `sh` (as shown, after orientation) and box `bw` by `bh`,
no scaling when `sw <= bw and sh <= bh`; otherwise, when `sw * bh <= sh * bw` the height binds:
`dh = bh`, `dw = max(1, (sw * bh + sh / 2) / sh)`; else `dw = bw`,
`dh = max(1, (sh * bw + sw / 2) / sw)`. 4000 by 3000 into 512 by 512 gives 512 by 384.

**Rationale**: the feature only ever makes pictures smaller, and for that an area average is the
standard filter (it is what "box" or "area" resampling means in every image tool) and has no
ringing. It is exact in integers, so bit-identical results need no argument. The request's
`stb_image_resize2` is about 10,000 lines of floating-point and SIMD code for filters this feature
does not use.

**Alternatives considered**: `stb_image_resize2` (above); Lanczos or Mitchell in fixed point
(sharper for reductions under 2 times, about 200 lines more, not needed for avatars and photos in a
feed). Averaging in linear light instead of sRGB values: more correct for fine dark-and-light
detail, needs two tables and 16-bit sums; left out and marked.

`ponytail:` area average on sRGB values; a linear-light pass or a sharper filter if a service shows
that it needs one. Changing it changes every result's bytes, so it is a change to announce.

## R4. Memory: one work area, three limits

**Decision**: all memory for one `info` or `fit` comes from one work area of 256 MiB of address space,
mapped on first use (`mmap`, private, anonymous, no reserve) and kept; pieces are handed out in
order (a bump pointer; `free` does nothing; `realloc` of the last piece grows it in place, otherwise
copies), and after each call the pages are given back (`madvise(MADV_DONTNEED)`) and the pointer is
reset. A request that does not fit makes the call end with `image_too_large`.

Limits, all checked from the header before a pixel is decoded (FR-005):

| Limit | Value | Why |
|---|---|---|
| Side | 16,384 pixels | no browser-shown photo is longer; keeps every product in 64 bits with room |
| Pixels | 25,000,000 | a 24-megapixel photo (6000 by 4000) is the largest a camera or phone gives as JPEG by default |
| Working memory | 256 MiB | the decoder's stated work buffer + the pixel buffer + the result's buffers |

Measured work buffer per input pixel: JPEG 4:2:0 1.5 bytes, 4:4:4 3.0, progressive 4:2:0 4.5, CMYK
4.0; PNG RGBA 8-bit 4.0. Pixel buffer: 3 bytes a pixel (RGB) for an input without transparency, 4
(RGBA) with. So a 12-megapixel phone JPEG needs 54 MB (90 MB progressive), a 24-megapixel one 108 to
180 MB, a 25-megapixel RGBA PNG 200 MB. The memory limit is reached by 16-bit RGBA PNGs and
progressive 4:4:4 JPEGs near the pixel limit; they are refused with the numbers in the message.

**Rationale**:

- vo has no `malloc`; each vendored library has its own fixed memory (SQLite a 64 MiB heap, Mbed TLS
  a buffer). A work area that is emptied after each call cannot leak, whatever path the call ends on,
  including a time limit that leaves through `POLL`.
- Fixed limits make a refusal a property of the file, not of the machine's state (Principle III).
- The first version of the spec said 40 million pixels; with the measured numbers that is up to
  320 MB for one request, times the number of workers. 25 million keeps every default camera photo
  and bounds a worker at 256 MiB. The spec's Assumptions were updated.
- Like SQLite's heap, the work area is outside `--max-memory`; `mmap` failing is the existing
  out-of-memory runtime error (R0006).
- In the instrumented build the work area's pieces come from the hosted `malloc` instead (one
  `#ifdef VO_ASAN`), so that the address sanitizer sees a write past any buffer; inside one mapping
  it would see nothing.

`ponytail:` one image at a time per process and 256 MiB outside `--max-memory`; count it, or decode
in strips, if services run many workers on small machines.

**Alternatives considered**: `mmap` and `munmap` per call sized from the header (the same bound, more
system calls, and a mapping to remember across a non-local exit); the collected heap (a 200 MB
transient object would trigger collections and count against `--max-memory` for data the program
never sees).

## R5. What `info` reads, and orientation

**Decision**: `info` runs the decoder's `decode_image_config` (it stops after the JPEG frame header or
the PNG header chunks) and vo's own orientation reader, about 60 lines in `src/image.c`: for JPEG,
walk the segments before the first scan to an `APP1` segment starting `Exif\0\0`; for PNG, walk the
chunks before `IDAT` to an `eXIf` chunk; in either, read the TIFF header and tag 0x0112 of the first
directory. Every offset is checked against the segment; anything unreadable means orientation 1. For
orientations 5 to 8 `info` swaps width and height. `fit` scales first and then turns or mirrors the
small result.

Before the decoder, a table of magic bytes names what the bytes are, for the `unsupported_media`
message: GIF, WebP, HEIC/AVIF (`ftyp`), BMP, TIFF, PDF, SVG or XML text, else "not an image".

**Rationale**: Wuffs reports EXIF for PNG but not for JPEG, and the full metadata is not wanted,
only one 16-bit value. Turning the small result costs nothing; turning the 12-megapixel input would
double the pixel memory.

## R6. Time limits

**Decision**: the decoder is given its input in slices of 64 KiB (Wuffs suspends with "short read" and
continues when the write index moves on; no copy), with `POLL` between slices; the scaler polls every
64 rows. The encoder runs on the result, which is at most the box.

**Rationale**: `--timeout` must apply inside a 400 ms decode (Principle III), as it does inside
`pbkdf2_sha256`. A result as large as the pixel limit (a huge box) takes an encoder second without a
poll: accepted, and noted in the code.

## R7. Error kinds

**Decision**:

| Kind | When | `std.web` default status |
|---|---|---|
| `unsupported_media` | not a JPEG or PNG, or a variant the decoder does not read; an output format other than `jpeg`/`png` is `invalid` | 415 |
| `bad_image` | starts as a JPEG or PNG and is cut off or damaged | 422 |
| `image_too_large` | over the side, pixel or memory limit | 422 |
| `invalid` | a box side below 1, an unknown output format | none: 500, a mistake in the service |

The detail is one sentence with the facts: `unsupported_media: the bytes are a GIF image; send JPEG
or PNG`, `image_too_large: 9000 by 9000 pixels; at most 25000000 pixels, 16384 a side`.
`std.web`'s default kinds get the first three (three lines in `answer_of`); `invalid` is already the
standard library's word for a wrong argument.

The decoder's messages map by their first character and text: Wuffs marks "unsupported ..." errors
and "truncated input" / "bad ..." errors differently; the table is in `src/image.c` and has a golden
case per row.

## R8. Bytes through `std.web`

**Facts**: the runtime frames a whole request (head and body, at most 16 MiB) before vo code sees it.
`serve_app` uses `http.serve_workers`, which answers 400 for a body that is not UTF-8, before any
step. `Route.run` and `Step.run` take `http.Request` and give `http.Response`, both with `str`
bodies; both records are public, and steps are written by users.

**Decision**:

1. `serve_app` moves to `http.serve_workers_bytes` and a new entry,
   `handle_bytes(app, ctx, r: http.BytesRequest) -> http.BytesResponse`. `handle_request` stays, for
   text: it is `handle_bytes` on the request's text, and its answer's body as text.
2. **In**: `handle_bytes` checks the body once. UTF-8: the chain runs as today with the text. Not
   UTF-8: if the route that matches the method and path is not an upload route, the answer is today's
   bare 400 and no step runs (FR-016, byte for byte); if it is, the chain runs with body `""` and the
   bytes travel beside it, as an argument of `chain` and `dispatch`.
3. `Route` gets one field, `max_body: int` (0 for every route made by today's functions). In
   `dispatch`, for the matched route: `max_body == 0` and bytes that were not text: bare 400 (a step
   changed the path); `max_body > 0` and more bytes than that: `problem(413, ...)`; else the route
   runs. An upload route's `run` is given the bytes in the request's body by `__raw_text` (the same
   object, as `std.http` does for raw messages), and the wrapper `on_upload` made turns it back with
   `__bytes_of_text` before the operation sees anything: no `str` that is not UTF-8 reaches user code.
4. **Out**: `bytes_reply(status, content_type, body)` gives an `http.Response` whose body is the
   base64 text of the bytes, with the internal header `Vo-Body: base64` (as `Vo-Route` and `Vo-Error`
   are internal headers today), `Content-Type` and `X-Content-Type-Options: nosniff`. Steps see a
   valid `str` and may change status and headers. `handle_bytes` decodes it and removes the header
   before the answer leaves; an answer without the header is its text as bytes.
5. `handle_request` on an answer whose bytes are not UTF-8 answers the 500 problem "the answer is
   bytes: call handle_bytes", so a test that used the text entry is told.
6. `on_upload(method, pattern, max_bytes, op)` with
   `op: fn(C, http.BytesRequest, map[str, str]) -> result[http.Response] uses E`: the operation gets
   the request as the steps left it (so `X-Identity` from an authentication step is there) with the
   bytes as its body. `max_bytes` must be 1 to 16,777,216 (the message cap), checked by
   `check_routes` at `serve_app` and as an `err` answered 500 by `handle_bytes` otherwise.
7. Tests: `bytes_request(r: http.Request, body: bytes) -> http.BytesRequest` puts a bytes body on a
   request made with `request` and `with_header`.

**Rationale**:

- The route limit cannot be applied before the body is read without teaching the runtime the route
  table. The 16 MiB cap already bounds what a request can make the server hold, for every route
  today; the route limit is then a check of a length. The spec's FR-010 and SC-006 were corrected to
  say this.
- One new field on `Route` and no change to `Step`, `App`, `http.Request` or `http.Response`: every
  step ever written keeps working, and the rule for what a step sees is one sentence.
- Base64 on the way out costs a third more memory for the time of one answer and two passes over the
  bytes in native code. It keeps the invariant that a `str` is UTF-8 in every
  value user code can see, which `__raw_text` in a `Response` that steps read would break.

`ponytail:` a bytes answer is base64 between the operation and `handle_bytes`; a bytes body in
`Response` itself if services serve large files through steps.

**Alternatives considered**: `http.Request` and `http.Response` with `bytes` bodies (breaks every
program); a second chain of steps typed on bytes (every step written twice); leaving `std.web` out
and documenting `serve_workers_bytes` (the spec's story 3 is exactly that this is not acceptable).

`vo check`'s route checks (`src/check_web.c`: patterns, colliding routes) cover `on_get` to
`on_delete` and not `on_request`; `on_upload` is like `on_request` here: checked when served
(`check_routes`). No checker change.

## R9. Natives and module surface

**Decision**: two builtins, as spec 035 added `__sha256`: `__image_info(b) -> result[list[int]]`
(format 1 or 2, width, height) and `__image_fit(b, max_w, max_h, format: int) -> result[bytes]`, in
`src/vo.h` (ids), `src/check_expr.c` (names and types), `src/rt_call.c` (dispatch); no effect, no
record or replay entry (pure functions of their arguments). `std/image.vo` wraps them:
`Info { format: str, width: int, height: int }`, `info`, `fit`, `content_type(format) -> result[str]`.

## R10. The reference budget

**Fact**: `docs/reference.md` is 11,539 words, 15,000.7 tokens by the test's count: full.

**Decision**: the standard-library table gets one row,
`| std.image | \`info\`, \`fit(b, max_w, max_h, "jpeg")\`: a checked, smaller, metadata-free JPEG or PNG |`,
and the `std.web` row gains `on_upload`, `bytes_reply`; about 20 words. The same number of words is
cut from the two longest rows of the same table (`std.sqlite`, `std.tcp`), whose detail `vo doc`
gives. Growth: 0, stated in the change.

## R11. Tests

- **Images**: `tools/make_test_images.py` (Pillow, a developer script) writes the set once into
  `tests/cases/image/files/`; the files are committed (each a few KB, 64 by 48 pixels unless size is
  the point): baseline, progressive, 4:4:4, gray and CMYK JPEG; PNG of every color type, 16-bit,
  interlaced, animated; the 8 orientations as JPEG and one as PNG `eXIf`; a JPEG with GPS, comment
  and thumbnail holding planted strings; a 4000 by 3000 JPEG (the one large file, a flat picture
  to keep it small); headers declaring 60000 by 60000 and 6000 by 6000 16-bit; cut-off and bit-flipped
  files; GIF, WebP, HEIC, BMP, TIFF, PDF, SVG, text and empty.
- **Golden cases** `tests/cases/image/`: for each, a program printing `info`, and the format, size
  and `sha256` of `fit`'s result, or the `err`. Shared expected output on the three platforms is
  SC-003. A case searches results for the planted strings and the `Exif`, `ICC_PROFILE`, `eXIf`,
  `tEXt` markers (SC-002).
- **`tests/image_check.py`** (Pillow): every result in the set opens in an independent decoder with
  the expected size, and its mean color is within 2 of Pillow's own area reduction of the input
  (scaling and orientation are right, not only stable).
- **`tests/image_fuzz.py`**: seeded mutations of the set (bit flips, cuts, spliced segments, changed
  lengths and dimensions); one vo program reads a directory of inputs and prints a line per file;
  every line must be a result or one of the four kinds. `--count 20000` in `make test`, 1,000,000 in
  the gate (SC-004), and the same under `build-instrumented`.
- **`std.web`**: `tests/cases/web/` for `on_upload`, `bytes_reply`, `handle_bytes`, the 413, the 400
  for other routes, steps around both; `tests/cases/web_steps/` for a served upload and download and
  the 100 MB body (SC-006).
- **Speed** (SC-005, SC-007): timings in `tests/image_check.py --speed`, native build only.
- **Size** (SC-009): `ls -l build/vo` before and after, recorded in `results.md`.
