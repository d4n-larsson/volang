# Feature Specification: big-endian numbers in std.bytes

**Feature Branch**: `118-uint-be`

**Created**: 2026-12-13

**Status**: Implemented (2026-12-13; not released)

**Input**: the voswarm experiment kit (`/home/dan/dev/priv/voswarm`, a BitTorrent-like peer over
`std.tcp`). Its wire protocol frames every message with a 4-byte big-endian length, and carries 2-byte
ports and 4-byte piece indexes. std.bytes converts to and from text, hex, base64 and lists of ints,
but nothing writes or reads a number as bytes. So every binary protocol or file format in vo (frames,
PNG chunks, WebSocket lengths, DNS) has to hand-write shifts over `to_ints` and `from_ints`. Getting the
byte order or the bounds wrong there is easy, and it doesn't show until the program runs against another
implementation.

Decisions, taken by default and open to change:
- **`bytes.from_uint_be(n, width) -> bytes`** and **`bytes.to_uint_be(b, at, width) -> int`**, with
  width 1 to 8. Reading takes an index so a frame is read in place:
  `to_uint_be(frame, 0, 4)`, not a `slice` and then a read.
- **Unsigned, with width 8 as the 64-bit pattern.** vo's `int` is 64-bit signed. Widths 1 to 7 hold
  0 to 256^width - 1. At width 8 every int is its 64-bit pattern, as std.bits treats ints (`-1` is
  eight 255s), so no 8-byte value fails to read.
- **Bad arguments stop the program with R0007**, as `from_ints` does for a value outside 0 to 255:
  - a width outside 1 to 8;
  - a number that does not fit its width (port 70000 in 2 bytes is a bug, not data);
  - a read past the end, like an index out of range. A reader of untrusted input checks `len(b)` first,
    as it does before `b[i]`.
- **In C** (builtins 149 `__bytes_be` and 150 `__bytes_unbe`, `src/bytes.c`). The checks need R0007
  with a message, which vo code cannot raise, and a read at width 8 would overflow `int` arithmetic in
  vo.
- **Out of this spec:** little-endian (no program here needs it yet; when one does it is the same two
  functions with the bytes the other way round), signed numbers of 1 to 7 bytes, and floats as bytes.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Frames of a binary protocol (Priority: P1)

A program speaks a length-prefixed protocol over `std.tcp`. It writes a frame as
`from_uint_be(len(body) + 1, 4) + from_ints([kind]) + body`, and reads the length of an incoming one
with `to_uint_be(head, 0, 4)`.

**Independent Test**: `tests/cases/bytes/uint_be`.

**Acceptance Scenarios**:

1. `to_hex(from_uint_be(443, 2))` is `"01bb"`, `to_hex(from_uint_be(4294967295, 4))` is `"ffffffff"`
   and `to_hex(from_uint_be(-1, 8))` is `"ffffffffffffffff"`.
2. `to_uint_be(from_ints([0, 0, 1, 187]), 2, 2)` is 443, and 8 bytes of 255 read as -1.
3. For any int, width and padding, `to_uint_be(pad + from_uint_be(v, w) + pad, len(pad), w)` is `v`,
   where `v` is the int cut to `w` bytes (a property).
4. `from_uint_be(65536, 2)`, `from_uint_be(1, 9)` and `to_uint_be(three_bytes, 1, 4)` each stop with
   R0007, naming the range, the width, or the index and length (`uint_be_fit`, `uint_be_width`,
   `uint_be_end`).

## Requirements *(mandatory)*

- **FR-001**: std.bytes exports `from_uint_be(n: int, width: int) -> bytes` and
  `to_uint_be(b: bytes, at: int, width: int) -> int`, with the rules above. They are pure.
- **FR-002**: Each has a doc comment with examples that `vo test` runs.
- **FR-003**: The language reference does not change: its std.bytes row already says "ints ... to and
  from `bytes`".

## Success Criteria *(mandatory)*

- **SC-001**: A voswarm-style frame (4-byte length, kind, 4-byte index) is written and read with these
  functions alone, without `to_ints` or arithmetic on bytes.
- **SC-002**: The property passes, and the R0007 cases give their messages, also under GC stress at
  interval 1.
- **SC-003**: Every existing case is unchanged, apart from the `vo doc std.bytes` listing.

## Results (2026-12-13)

- Shipped as specified. The new cases are `bytes/uint_be` (values, reading, the round-trip property),
  `uint_be_fit`, `uint_be_width` and `uint_be_end`. The `doc/bytes_module` listing grew by the two
  functions.
- GC stress at interval 1 passes on the four cases. `make quick AREA=bytes,crypto` passes.
- The reference is unchanged. The changelog (Unreleased) and the site's std.bytes section name both
  functions.
