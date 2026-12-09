# Research: Reading gzip data

As of `7c017152`.

## R1. The reader: reuse `src/inflate.c` as it is

`gzip_unpack(in, n, &out, &out_n, &cap, limit, &why)` (spec 041) reads one or more gzip members,
checks CRC-32 and length per member, allows zero padding after the last, bounds every read and write,
and stops at `limit` bytes of output. The output buffer is mapped (`pk_map`), starts at 1 MiB (or the
limit, if smaller) and doubles, never past the limit.

Measured on the reference machine (x86-64), standalone build of the file at `-O2`:

| Input | Output | `gzip_unpack` | `gzip -dc` |
|---|---|---|---|
| 10 MB JSON, level 6 (579 KB) | 9,995,692 B | 0.085 s | 0.048 s |
| 10 MB random (stored blocks) | 10,000,000 B | 0.077 s | — |

**Decision**: no new decoder. SC-004 (a few times `gzip`, well under a second) is met by the
bit-at-a-time reader spec 041 chose.

**Alternatives**: a table-driven decoder (faster, more code to fuzz; not needed); vendoring zlib
(a dependency for what 400 lines already do).

## R2. The limit's message

`room()` fails with "it unpacks to more than 64 MiB", the text `vo package` reports. The std function
needs "more than N bytes" with the caller's N.

**Decision**: `Inf` gains an `over` flag set by `room()` when the limit is the reason; `gzip_unpack`
returns -2 in that case (-1 for every other failure, `*why` set as now). `packages.c` treats -2 as -1
(its text unchanged); the std builtin writes `more than N bytes`. `zlib_unpack` (git packs) is
unchanged.

## R3. Surface: `bytes.from_gzip(b: bytes, max_bytes: int) -> result[bytes]`

- In std.bytes, named by the reference's rule "`from_X` decodes" (spec Assumptions).
- Errors: `invalid gzip: <reason>`, the reasons of `src/inflate.c` as they are ("the gzip header is
  damaged", "the compressed data ends early", "the gzip checksum does not match: the file is damaged",
  ...) and `more than N bytes`; `max < 0`: `invalid gzip: the maximum is negative`. Not std.bytes'
  `invalid()` helper: it puts the input in the message, which for binary data is useless.
- No effect; deterministic; nothing recorded (a pure function, like `from_base64`).

## R4. The builtin

`__gunzip(b: bytes, max_bytes: int) -> result[bytes]`, builtin id 133 (`B_GUNZIP`, `B_LAST` 133,
`B_COUNT` 133), signature `"yi>Y"`, no effect bit. Runtime `bytes_from_gzip(Str *b, long max)` in
`src/inflate.c`: `gzip_unpack`, then `bytes_alloc(out_n)` and a copy, then `pk_unmap`. The input `Str`
is rooted across the allocation (it is read before, but the root keeps the pattern of `bytes.c`).

Memory for one call: the input, the mapped buffer (≤ max, ≤ 2× the output while doubling), then the
result on the heap (= the output). The heap allocation is under `--max-memory` like any other; the
mapped buffer is outside it, bounded by `max`.

## R5. Tests

- Golden case `tests/cases/bytes/gzip`: small inputs written as base64 in the source (made with
  Python's `gzip`, `mtime=0`): empty, "hello", two members, a stored name and comment; each damaged
  part (header byte, method, block type, truncation, CRC, length, trailing garbage); `max` 0, exact,
  one under, negative; the veamo chain (base64 → gzip → text → JSON).
- `tests/gzip_check.py` (new, in `make test` with `--quick`): `corpus` (levels 1/6/9, sizes 0 B to
  1 MiB, text/JSON/random, with and without name; compare with the original), `fuzz` (10,000 mutations
  of corpus files, `--quick` 1,000: every one gives the same bytes as Python's `gzip.decompress` when
  Python succeeds, else an err, and never a runtime error), `bomb` (1 GiB of zeros gzipped, `max` 1 MiB:
  err within 1 s), `speed` (10 MB JSON under 1 s). One vo program per group reading many inputs from a
  file, so the run count stays small.
- The new case and `gzip_check.py --quick` under the instrumented build and GC stress.

## R6. Reference budget

std.bytes row: `text, ints, hex and base64 to and from bytes` → add `; from_gzip(b, max_bytes)`: +2 words
(~3 tokens) at 15,199 of 15,200: a cut of at least 2 words elsewhere.
