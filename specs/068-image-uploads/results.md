# Results: A service receives images and controls them

Implemented 2026-11-29 on `main`. Not committed (T001 and T002 say to commit the vendored files: left
with everything else for one commit).

## Checks run

| Check | Outcome |
|---|---|
| `make test` | run once: 1,506 golden cases and 304 step cases passed; 75 of 77 scripts passed. The two that failed were then fixed or explained and run again alone: `spec_identity.py` compared the new example with a build from before spec 064, which has no `std.image` (programs that import it are now left out, as programs with newer syntax are): 0 problems; `workers.py` missed a timing bound under the suite's load (four workers 2.38 times one, bound 2.5): 3.05 times alone, 32 checks passed. The examples step and `diff_engines.py`, which the failure skipped, were run by hand: all examples pass, 1,000 programs with 0 disagreements. |
| After that run, one build change: the vendored objects without debug information and with `-Os` (SC-009 below). Verified again: `tests/cases/image` on the three platforms, `tests/cases/image` and `tests/cases/web` under the instrumented build, `make quick AREA=image,web`, the fuzzer (below). |
| `tests/cases/image` on ARM64 and RISC-V (`build-aarch64`, `build-riscv64`, qemu) | 4 of 4 on each, against the expected output of x86-64, which holds a hash of every result |
| `tests/run.sh --stress 1 tests/cases/image` | 4 passed |
| Instrumented build (ASan, UBSan; the work area's pieces from `malloc`) | `tests/cases/image` and `tests/cases/web` pass; `image_fuzz.py --count 20000` three times with different seeds: 0 problems, no report |
| `image_fuzz.py --count 1000000` (native) | 0 problems, twice (seeds 7 and 11; the second on the final build) |
| `image_check.py` (Pillow) | 168 results, 0 problems |
| Build | zero warnings under the strict set for `src/image.c`; zero warnings from the two including files |
| Reference budget (`tests/ref_examples.py`) | about 14,996 of 15,000 tokens: 3 words fewer than before |
| The gate, the full suite on other architectures, 1,000,000 inputs under the instrumented build | not run: only on request |

## Existing cases that changed

- `tests/cases/web/errors.err` and `tests/cases/web/steps.err`: the stack traces of a crashing
  operation run through `std/web.vo`; its line numbers moved, `handle_request` now calls
  `handle_bytes`, and `Route` prints its new field. Standard output and exit status are unchanged.
- `tests/cases/doc/all.out`, `all_json.out`: one more module in the list.

No other golden or step case of `web`, `web_steps`, `http`, `serve`, `sse`, `websocket` or `security`
changed (FR-016, SC-008). `tests/cases/web_steps/not_utf8` was recorded with the unchanged `std.web`
and passes with the new one: a body that is not UTF-8 to a text route is the bare 400, and no step
runs.

## Success criteria

| | Outcome | How |
|---|---|---|
| SC-001 | partly | `examples/avatars/src/main.vo` never leaves `std.web`, and the two operations and the route table are 12 statements; as the formatter lays them out they are 51 lines, over the criterion's 40 (signatures generic in their effects, so the tests run on a database in memory, and one argument a line for the SQL parameters). Not measured: an agent writing it from `vo doc` alone |
| SC-002 | met | `tests/cases/image/fit_clean`: `Exif`, `ICC_PROFILE`, `iCCP`, `eXIf`, `tEXt` and the planted strings are in the inputs and in no result; `image_check.py` finds no metadata in any of 168 results |
| SC-003 | met | the hashes in `tests/cases/image/fit.out` (102 results and refusals) are equal on x86-64, ARM64 and RISC-V |
| SC-004 | met | 1,000,000 mutated inputs natively, twice: 0 problems (about 27% give a picture, 60% `bad_image`, 10% `unsupported_media`, 3% `image_too_large`); 60,000 under the instrumented build: no report |
| SC-005 | met | 12 megapixels fitted to 1024 by 1024 in 278 ms (227 ms before `-Os`); `image_info` 8 microseconds |
| SC-006 | met by construction, not measured | a request that declares 100 MB is refused from its `Content-Length` before any of the body is read (`tests/cases/web_steps/upload`: the runtime's bare 413, and the server answers the next request); 6 MB to a 5 MB route is the 413 problem and the operation does not run. What is read into memory is bounded by the existing 16 MiB cap; peak memory was not sampled |
| SC-007 | met | an 805-byte JPEG declaring 60000 by 60000 is refused in 9 microseconds; only the decoder's state (16 KB) is touched in the work area |
| SC-008 | met | see "Existing cases that changed": two stack traces and the module list |
| SC-009 | met on x86-64 | `build/vo` 12,170,536 to 12,382,424 bytes: 211,888 more (decoder 128 KB, encoder 15 KB, `src/image.c` 8 KB of code; the rest is the standard library's text and `image.c`'s debug information). With `-O2` and debug information for the decoder it was 1,038,736 more; without debug information 254,312. ARM64 and RISC-V have no measurement from before the change |

## What was built differently from the plan

- **Names**: `image_info` and `ImageInfo`, not `info` and `Info` (taken by `std.fs`; an exported name
  belongs to one module). `fit`'s last parameter is `output`, because `format` is a builtin.
- **One builtin**, `__image(op, b, box)`, not two (research R9): builtins take three arguments and
  there is no signature code for `result[list[int]]`. `image_info`'s answer comes back as five bytes.
- **The work area is mapped per call and unmapped after it** (research R4 said: kept, and its pages
  given back with `madvise`). `mmap` and `munmap` are already among the system calls the toolchain
  uses; `madvise` is not.
- **`on_upload` takes any method**, as `on_request` does; the contract first said POST, PUT or PATCH.
- **Error details carry the decoder's own words in parentheses** (`bad_image: the PNG is cut off or
  damaged (bad checksum)`); the kind before the colon is the contract.
- **Golden cases** are four programs over the whole image set (`info`, `fit`, `fit_sizes`,
  `fit_clean`) instead of the six named in the tasks; transparency is checked on pixels by
  `image_check.py`. The existing 50 `web` cases stand for the "unchanged behavior" case of T026,
  with the new served case `web_steps/not_utf8`.
- **JPEG tolerance in `image_check.py`** is 10 a channel, not 6: at 20 pixels across, 4:2:0 color
  blurs the edges between the test picture's quadrants. PNG results are within 2.
- **`docs/roadmap.md`** has no rows after spec 065; none was added (T038).
- **`tests/spec_identity.py`** leaves out programs that import `std.image`.

## Known limits (as specified)

- JPEG results of a picture with fine color detail are 4:2:0, as the encoder writes at quality 85.
- A result as large as the pixel limit is encoded without a time-limit check in between.
- Not counted in `--max-memory`: up to 256 MiB per process while an image is fitted.
