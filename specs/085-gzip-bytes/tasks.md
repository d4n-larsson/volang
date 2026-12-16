---

description: "Task list for vo-lang spec 085: Reading gzip data"
---

# Tasks: Reading gzip data

**Input**: Design documents from `specs/085-gzip-bytes/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R6), data-model.md, contracts/from-gzip.md,
quickstart.md

**Tests**: REQUIRED (constitution IV). The golden case and `tests/gzip_check.py` land first and fail
before the code.

**Organization**:
- No setup phase. Foundational: the builtin `__gunzip` (both stories call it).
- US1 (P1) decoding with its limits and errors; US2 (P1) the veamo chain, which only needs US1 and a
  test.
- Polish: reference (with a cut), guide, CHANGELOG, sanitizer and stress runs, `make test`, results.

## Conventions

- **Surface**: exactly contracts/from-gzip.md: `export fn from_gzip(b: bytes, max_bytes: int) ->
  result[bytes]` in `std/bytes.vo`; errors `invalid gzip: <reason>` with the reasons of
  `src/inflate.c` verbatim, plus `more than N bytes` and `the maximum is negative`. Decisions:
  research.md R1–R6.
- **The reader in `src/inflate.c` is not rewritten.** Only the `over` flag and the -2 return (R2), and
  `bytes_from_gzip` at the end of the file.
- Golden case files as the other `tests/cases/bytes/*` cases (`NAME.vo`, `.out`, `.code`). Inputs are
  base64 literals made with Python `gzip.compress(data, mtime=0)` (deterministic); write the
  generating Python one-liner in a comment above each literal.
- Between edits: `make quick AREA=bytes`. Once at the end: `make test`. Never two suites at once.
- **No existing golden case may change.** `vo package`'s messages are unchanged.

---

## Phase 1: Foundational (blocking)

**Purpose**: the builtin both stories call.

- [X] T001 In `src/inflate.c`: add `int over;` to `Inf` (last member; update the two initializers
  `Inf s = {...}` with a trailing 0); in `room()` set `s->over = 1` before the "more than 64 MiB"
  fail; in `gzip_unpack` return `-2` instead of `-1` when `s.over` (the buffer is unmapped and `*why`
  set as before). Update `gzip_unpack`'s comment: "-1, or -2 when the output passed limit, with *why".
- [X] T002 In `src/packages.c` at the `gzip_unpack(...)` call: `if (gzip_unpack(...) != 0)` (it tests
  truth today, so -2 already takes the error branch; confirm and add the comment "(-2: past the limit;
  *why says 64 MiB)"). No behaviour change.
- [X] T003 In `src/inflate.c` end: `Variant *bytes_from_gzip(Str *b, long max)`: if `max < 0`,
  `make_result(1, str "the maximum is negative")`; `GC_ROOT(&b)`; call `gzip_unpack(b->data, b->len,
  &out, &n, &cap, max, &why)`; on -2 `make_result(1, msg("more than $1 bytes", int_to_str(max), 0,
  0))`; on -1 `make_result(1, str_from_cstr(why))`; on 0 `Str *r = bytes_alloc(n)`, `mem_copy`,
  `pk_unmap(out, cap)`, `make_result(0, r)`; `GC_UNROOT(1)`. Note: `room()` maps at least
  `min(1 MiB, limit)`: with `max == 0` and empty output no mapping happens (`out` 0, `cap` 0;
  `pk_unmap(0, 0)` is a no-op). Prototype in `src/vo.h` beside the spec 041 block.
- [X] T004 Register the builtin: `src/vo.h` `#define B_GUNZIP (133) /* spec 085: __gunzip(b, max) ->
  result[bytes] (src/inflate.c) */` and `B_LAST (133)`; `src/check_expr.c` `B_COUNT 133`, name
  `"__gunzip", /* spec 085 */` after `"__tls_load"`, signature `[133] = "yi>Y", /* spec 085:
  __gunzip */`; `src/rt_call.c` `BU_GUNZIP` after `BU_TLS_LOAD`, the static assert's first term
  `BU_GUNZIP == B_LAST && BU_TLS_LOAD == B_TLS_LOAD` (add `B_TLS_LOAD` if not already asserted), and
  `case BU_GUNZIP: return (long)bytes_from_gzip((Str *)a0, a1); /* spec 085 */`. `src/check_effects.c`:
  no entry (0, no effect). Check that `__gunzip` is refused outside std like the other `__` names
  (it is by the name table's prefix rule; confirm with a one-line program).
- [X] T005 `make`: zero warnings.

**Checkpoint**: `__gunzip` exists; no std surface yet.

---

## Phase 2: User Story 1 - Decompressing a gzip payload (Priority: P1) 🎯 MVP

**Goal**: `bytes.from_gzip(b, max_bytes)` gives the original bytes or an `invalid gzip: ...` err.

**Independent Test**: `tests/cases/bytes/gzip` and `python3 tests/gzip_check.py --quick` pass.

### Tests for User Story 1

- [X] T006 [P] [US1] Write `tests/cases/bytes/gzip.vo`, `.out`, `.code` (0). A helper `show(r:
  result[bytes]) -> str` printing `ok <text>` (via `to_text`, or `ok <len> bytes` for binary) or the
  err. Lines, in order: (1) `"hello"` gzipped, max 100 → `ok hello`; (2) the empty text gzipped, max 0
  → `ok ` (empty); (3) two members `gz(b"ab") + gz(b"cd")` → `ok abcd`; (4) a member with name and
  comment (`gzip.GzipFile(filename="x.txt", mtime=0)`; comment not settable in Python: build the header
  by hand with FLG 0x18) → `ok hello`; (5) `gz(b"hello") + b"\0\0"` → `ok hello`; (6) `gz(b"hello") +
  b"x"` → the header-damaged err; (7) first byte changed → `invalid gzip: the gzip header is damaged`;
  (8) method byte 7 → `invalid gzip: the gzip file uses a method vo does not read`; (9) cut at half →
  `invalid gzip: the compressed data ends early` or `... the gzip file ends early` (record what the
  reader says); (10) CRC byte flipped → the checksum err; (11) length byte flipped → the length err;
  (12) `"hello"` with max 4 → `invalid gzip: more than 4 bytes`; max 5 → `ok hello`; (13) max -1 →
  `invalid gzip: the maximum is negative`; (14) the empty bytes value → the header err; (15) a block
  type 3 (BTYPE bits set to 11 in the first deflate byte) → `invalid gzip: the compressed data is
  damaged (a block type)`. Every expected line from contracts/from-gzip.md.
- [X] T007 [P] [US1] Create `tests/gzip_check.py` (docstring: spec 085, groups, `--quick`), helpers as
  `tests/bits.py`'s (`case`, a vo program written to a temp dir and run with `bin/vo run --timeout`).
  The vo program reads standard input as lines `MAX BASE64` and prints per line `ok HEX_SHA256` or `err
  TEXT` (sha256 via std.crypto to keep output small). Groups:
  - `corpus`: data {empty, 1 byte, "hello", 64 KiB lorem text, 1 MiB JSON, 1 MiB random} × gzip level
    {1, 6, 9} × {no name, name "f.txt"}; every result `ok` with Python's sha256 of the original.
  - `fuzz`: 10,000 inputs (`--quick` 1,000), seed 1: a corpus file with 1–4 bit flips, a truncation, an
    inserted or deleted byte; each: if `gzip.decompress` succeeds and its result ≤ max, vo is `ok` with
    the same hash; otherwise vo is `err` starting `invalid gzip: `; never another output, a non-zero
    exit, or a runtime error. (Python accepts trailing garbage differently: when Python fails and vo
    succeeds, or the reverse, on an input with bytes after the last member, count it as agreed only if
    vo's answer is `err`.)
  - `bomb`: `gzip.compress(b"\0" * (1 << 30), 9)` (about 1 MiB; build once, cache under `build/`), max
    1 MiB → `err invalid gzip: more than 1048576 bytes` in under 1 s of wall time for that line.
  - `speed`: 10 MB of JSON (as research R1) at level 6, max 16 MiB → `ok` and the whole run under 1 s
    (`--quick`: 2 s).
- [X] T008 [US1] Run both; confirm they fail (`from_gzip` is E0201).

### Implementation for User Story 1

- [X] T009 [US1] `std/bytes.vo` after `from_base64`: the doc comment from contracts/from-gzip.md with
  two executed examples built with `from_ints` (which returns `bytes` directly, so no unwrapping):
  `#     from_gzip(from_ints([31, 139, 8, 0, 0, 0, 0, 0, 2, 3, 203, 200, 4, 0, 172, 42, 147, 216, 2,
  0, 0, 0]), 10) == ok(from_text("hi")) is true` (the list from `python3 -c 'import gzip;
  print(list(gzip.compress(b"hi", mtime=0)))'`; re-run it and use its output if it differs) and
  `#     from_gzip(from_text("hi"), 10) == err("invalid gzip: the gzip header is damaged") is true`.
  Body: `return __gunzip(b, max);`. Update the module's first comment line to "Conversions of binary
  data with text, integers, hex, base64 and gzip, ...".
- [X] T010 [US1] Run `tests/run.sh tests/cases/bytes/gzip` and `python3 tests/gzip_check.py --quick`;
  compare every line of the golden output with the T006 expectations before accepting it; fix the code,
  not the expectations, unless the reader's existing reason text differs from the contract (then the
  contract is corrected to the reader's text, as R3 says the reasons are "as they are").
- [X] T011 [US1] Wire the script: `Makefile` test list `"gzip_check.py --quick"` after `bits.py`;
  `tools/quick.sh` the `bytes` area's scripts `doc_conformance.py "gzip_check.py --quick"`, and map
  `src/inflate.c` to `bytes packages` (it serves both) and `tests/gzip_check.py` to `bytes`.
- [X] T012 [US1] `make quick AREA=bytes` and `make quick AREA=packages`; all pass (packages: the
  64 MiB message unchanged).

**Checkpoint**: US1 complete.

---

## Phase 3: User Story 2 - The veamo case end to end (Priority: P1)

**Goal**: base64 → gzip → UTF-8 → JSON in four `try` steps.

**Independent Test**: `tests/cases/bytes/gzip_json` passes.

- [X] T013 [US2] Write `tests/cases/bytes/gzip_json.vo`, `.out`, `.code` (0): `fn main() ->
  result[void] uses console` reading a base64 literal of `gzip.compress(b'{"type":"Message","content":
  "hé 😀"}', mtime=0)` (non-ASCII to prove UTF-8) with `from_base64`, `from_gzip(…,
  1048576)`, `to_text`, `parse_json`, then `print(try json.write_json(…))`; a second literal that is
  damaged shows the err passed up by `try` (`main` returns it: expected stderr and exit code as other
  cases with an err from main; check `tests/cases/bytes/*.code` for the convention, or match it and
  print instead).
- [X] T014 [US2] Run it; it passes with US1's code (no new code expected). Then run quickstart.md's
  end-to-end program in the scratchpad with `build/vo run`.

---

## Phase 4: Polish & Cross-Cutting Concerns

- [X] T015 [P] `docs/reference.md` std.bytes row: "text, ints, hex and base64 to and from `bytes`;
  `read_stdin`, `write_stdout`" → add "; `from_gzip(b, max_bytes)`". Cut at least as many words elsewhere
  (a phrase said twice); `python3 tests/ref_examples.py` ≤ 15,200 tokens, 0 problems. Note
  before/after for the commit.
- [X] T016 [P] `site/docs/guide/standard-library.md` "## std.bytes: binary data": one paragraph on
  `from_gzip` (the maximum is required; the error form; compression bombs stop at the maximum) and,
  if the section's example can take it in a few lines, the veamo chain; `python3 tests/site_examples.py`
  passes.
- [X] T017 [P] `CHANGELOG.md` `## Unreleased`: "std.bytes: `from_gzip(b, max_bytes)` reads gzip data (one
  or more members) into at most `max` bytes; damaged data, or more than `max`, is `err("invalid gzip:
  ...")` (spec 085)."
- [X] T018 Build the instrumented and stress binaries (`make INSTRUMENTED=1`, `make STRESS=1`); run
  `tests/cases/bytes` under `VO_BIN=build-instrumented/vo tests/run.sh` and `tests/run.sh --stress 1
  tests/cases/bytes`; run `VO_BIN=build-instrumented/vo python3 tests/gzip_check.py` (the full 10,000
  fuzz, SC-002) if the script honours `VO_BIN` (make it do so in T007).
- [X] T019 `make test` once; all pass. Write `specs/085-gzip-bytes/results.md` (as spec 084's): SC-001
  to SC-006 with measured numbers (corpus count, fuzz count, bomb time, speed), the reference count
  before and after. Mark spec.md Implemented (date; not released); `docs/reports/feedback-veamo-2026-12-09.md`
  status row 2: "done (spec 085)".

---

## Dependencies & Execution Order

- T001 → T002, T003 → T004 → T005 (one file chain through the builtin).
- T006 and T007 can be written in parallel with Phase 1; T008 after T005 (so the failure is E0201 for
  `from_gzip`, not a build error).
- T009 → T010 → T011 → T012. US2 (T013–T014) after T009.
- Polish: T015–T017 in parallel after US1; T018 → T019 last.

## Parallel Example

```text
Together: T001–T004 (builtin), T006 (golden case), T007 (gzip_check.py)
Together after US1: T015 (reference), T016 (guide), T017 (CHANGELOG)
```

## Implementation Strategy

- **MVP**: Phase 1 + US1 (T001–T012): programs can read gzip.
- US2 is a test of the chain; Polish completes docs and the memory-safety runs.
- One commit for the spec after T019: "spec 085: reading gzip data (bytes.from_gzip)".
