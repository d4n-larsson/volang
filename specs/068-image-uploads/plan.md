# Implementation Plan: A service receives images and controls them

**Branch**: `068-image-uploads` (work on `main`, as for specs 001–067) | **Date**: 2026-11-29 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/068-image-uploads/spec.md`

## Summary

Two independent halves that meet only in the example program.

**`std.image`**: two pure natives. `info` reads the header; `fit` decodes, scales down with an area
average, turns the result upright and encodes it. The decoder is Wuffs (R1: `stb_image`'s own header
sends security-minded users there; it allocates nothing, uses no floating point and compiles
freestanding against the existing shim unchanged). The encoder is `stb_image_write` (R2: measured
byte-identical on the three platforms). Scaling and orientation are vo's own integer code (R3, R5).
All memory for a call is one 256 MiB work area that is emptied after it (R4).

**`std.web`**: `serve_app` moves to the bytes server and a new entry `handle_bytes`. A route made by
`on_upload` has a largest body and gets the bytes; `bytes_reply` answers with bytes. `Step`, `App`,
`http.Request` and `http.Response` do not change; `Route` gets one field (R8).

Three corrections to the spec came out of the research and are made in it: the pixel limit is 25
million with a 256 MiB memory limit (R4, was 40 million), the executable may grow by 250 KB (R1, was
150), and a route's limit is checked after the body is read, under the existing 16 MiB message cap
(R8).

| Part | File | What |
|---|---|---|
| Decoder | `third_party/wuffs/` (`wuffs-v0.4.c`, `VENDOR.md`, license), `src/image_wuffs.c` | vendored unmodified; the including file sets the configuration (about 30 lines) |
| Encoder | `third_party/stb/` (`stb_image_write.h`, `VENDOR.md`), `src/image_stbw.c` | vendored unmodified; allocation macros, `abs`, `frexp` (about 30 lines) |
| Image code | `src/image.c` | work area, sniffing, orientation reader, limits, decode in slices, area average, turn, flatten, encode, error table (about 400 lines) |
| Builtins | `src/vo.h`, `src/check_expr.c`, `src/rt_call.c` | `__image_info`, `__image_fit` (R9) |
| Module | `std/image.vo` | `Info`, `info`, `fit`, `content_type` with examples (about 60 lines) |
| Web | `std/web.vo` | `Route.max_body`, `on_upload`, `bytes_reply`, `handle_bytes`, `bytes_request`; `chain` and `dispatch` carry the bytes; three default error kinds; `serve_app` on `serve_workers_bytes` (about 120 lines) |
| Build | `Makefile`, `tools/vendor_wuffs.sh`, `tools/vendor_stb.sh`, `tools/quick.sh` | two objects with the vendored-code flags; pin scripts as for SQLite; an `image` area for `make quick` |
| Example | `examples/avatars/` | upload, look, fit, store in SQLite, serve (FR-020) |
| Docs | `docs/reference.md` (two rows, no growth: R10), `site/docs/guide/standard-library.md`, `site/docs/guide/apis.md`, `CHANGELOG.md`, `examples/README.md` | |
| Tests | `tests/cases/image/`, `tests/cases/web/`, `tests/cases/web_steps/`, `tests/image_fuzz.py`, `tests/image_check.py`, `tools/make_test_images.py` | golden cases first (R11) |

## Technical Context

**Language/Version**: C (C11, freestanding, no libc) for the natives; vo for `std/image.vo` and
`std/web.vo`; Python developer scripts for test images, the fuzzer and the independent check.

**Primary Dependencies**: new vendored code: Wuffs v0.4.0-alpha.12 (MIT or Apache-2.0; 3.5 MB of
source, 170 KB of code) and `stb_image_write.h` v1.19 (public domain; 17 KB of code). Builds on spec
021 (`bytes`, `serve_workers_bytes`) and spec 029 (`std.web`).

**Storage**: none. The example stores results in SQLite.

**Testing**: golden cases written first and seen to fail (`tests/cases/image/`: `info` and `fit` over
the image set, printing format, size and `sha256`, or the `err`; `tests/cases/web/`: `on_upload`,
`bytes_reply`, `handle_bytes`, 413, 400, steps). `tests/image_fuzz.py` (20,000 inputs in `make test`,
1,000,000 in the gate, also under `build-instrumented`). `tests/image_check.py` against Pillow.
`make quick AREA=image` or `AREA=web` between edits, `make test` once; the gate only when asked.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64.

**Project Type**: compiler toolchain with an embedded standard library.

**Performance Goals**: a 12-megapixel JPEG fitted to 1024 by 1024 in under 1 s natively (measured
decode alone: 187 to 422 ms); `info` under 1 ms; a header over the limits refused under 1 ms.

**Constraints**: byte-identical results on the three platforms; no input crashes, hangs or faults;
at most 256 MiB of working memory per process, outside `--max-memory`; the executable grows by under
250 KB; the reference does not grow (it is full: 15,000.7 of 15,000 by the test's count); every
existing `std.web` and `std.http` golden case unchanged.

**Scale/Scope**: about 460 lines of C and 180 of vo of our own; two vendored files; about 60 golden
cases; two test scripts; one example.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | Two functions with one form each: `fit(b, max_w, max_h, format)`, no options record, no quality or filter to choose. One upload route function beside `on_request`, with the limit as a required argument. | Pass |
| II. Machine-readable feedback | No new diagnostic code. Run-time failures are `err("KIND: DETAIL")` with four documented kinds (R7), three of them mapped to statuses by `std.web`. No schema change. | Pass |
| III. Determinism | Decoder and scaler are integer code on one C path (`AVOID_CPU_ARCH`); the encoder's `float` arithmetic is measured identical on x86-64, ARM64 and RISC-V (R2) and held by hashes in shared golden output. Limits are fixed numbers checked from the header, so a refusal depends on the file only. Every failure is an `err`; `--timeout` applies inside decode and scaling (R6). | Pass |
| IV. Test-first | Golden cases per story before its code; every error kind and every row of the decoder's error table has a case; the fuzzer and the instrumented build cover the parser. | Pass |
| V. Single source of truth, minimal surface | Reference: two rows changed, the same number of words cut (R10); growth 0. `vo doc` carries the detail. Left out: quality, filters, cropping, other formats, multipart. Three `ponytail:` marks: the filter (R3), the work area (R4), base64 answers (R8). | Pass |
| VI. Backend network services | Write: a service that accepts pictures is one route and two calls, in `std.web`, in a `scratch` image. Review: a reviewer sees the byte limit at the route and the pixel box at the call; nothing a stranger sent is stored as it came. Operate: bounded memory per worker, fixed limits, 4xx answers that say why. | Pass |
| Vendored code | Both under `third_party/`, unmodified, pinned (Wuffs: tag and commit, the 0.4 line has no stable release; stb: commit, no releases), `VENDOR.md` with checksums, license and kept files. Licenses: MIT/Apache-2.0 and public domain. Built freestanding with the shim, `-ffp-contract=off`, no assembly, upstream warnings; the instrumented build hands the work area's pieces out through `malloc` so the sanitizer sees them (R4). Security releases of Wuffs are followed as for SQLite and Mbed TLS. | Pass |
| Assembly | None. | Pass |

Re-checked after Phase 1: unchanged. One point to watch during implementation: Principle III depends
on R2's measurement holding for every image in the set, not only the 18 measured; the golden hashes
on the three platforms decide, and R2's alternative (an integer JPEG encoder of vo's own) is the way
out if one differs.

## Project Structure

### Documentation (this feature)

```text
specs/068-image-uploads/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/
│   ├── std-image.md
│   └── std-web.md
├── checklists/
│   └── requirements.md
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
third_party/
├── wuffs/               # wuffs-v0.4.c, LICENSE, VENDOR.md
└── stb/                 # stb_image_write.h, VENDOR.md
src/
├── image.c              # new: everything between bytes in and bytes out
├── image_wuffs.c        # new: configuration + #include of the decoder
├── image_stbw.c         # new: configuration + #include of the encoder
├── vo.h                 # builtin ids, prototypes
├── check_expr.c         # builtin names and types
└── rt_call.c            # dispatch
std/
├── image.vo             # new
└── web.vo               # on_upload, bytes_reply, handle_bytes, bytes_request
tools/
├── vendor_wuffs.sh, vendor_stb.sh
└── make_test_images.py
tests/
├── image_fuzz.py, image_check.py
└── cases/{image,web,web_steps}/
examples/avatars/
docs/reference.md, site/docs/guide/{standard-library,apis}.md, CHANGELOG.md, Makefile
```

**Structure Decision**: one new C file of vo's own, plus one small including file per vendored
library so that each compiles with the vendored-code flags as SQLite and Mbed TLS do. The web half
stays inside `std/web.vo`.

## Phases

1. **Vendoring and build**: the two libraries, their `VENDOR.md`, the two including files, the
   Makefile rules; the executable links on the three platforms with nothing calling them yet. The
   size is recorded here (SC-009).
2. **Story 2, `info`**: test images, golden cases, the work area, sniffing, the header, limits,
   orientation. Small, and it proves the vendored decoder end to end.
3. **Story 1, `fit`**: decode in slices, area average, turn, flatten, encode, the error table; the
   golden hashes on the three platforms (the check of R2); `image_check.py`; then `image_fuzz.py`,
   natively and under the instrumented build.
4. **Story 3, upload route**: golden cases for existing behavior first (the 400, steps), then
   `handle_bytes`, `Route.max_body`, `on_upload`, `bytes_request`, the 413, the three error kinds.
5. **Story 4, bytes answer**: `bytes_reply`, decoding in `handle_bytes`, the text entry's 500.
6. **Example and docs**: `examples/avatars`, reference rows, site pages, changelog, `results.md`.

Phases 2–3 and 4–5 do not depend on each other.

## Complexity Tracking

No violations. Two things are more than the request asked for and are recorded here so that they are
decisions, not drift:

| Addition | Why Needed | Simpler Alternative Rejected Because |
|---|---|---|
| Two vendored libraries instead of one family (stb) | the decoder is the trust boundary; `stb_image` itself points to Wuffs for that | `stb_image` alone: by its own account not for hostile input, and it needs an allocator vo does not have |
| Bytes answers in `std.web` (story 4) | a service with no file server in front cannot show what it accepted | upload only: half a feature for every service that stores pictures in its database |
