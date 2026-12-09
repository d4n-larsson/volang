# Feature Specification: Reading gzip data

**Feature Branch**: `085-gzip-bytes`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released; long tests pending)

**Input**: finding 2 of `docs/feedback-veamo-2026-12-09.md`. A vo program cannot decompress gzip
data, although the toolchain reads gzip already: `src/inflate.c` unpacks package archives for
`vo package` (spec 041), with every read and write bounds-checked and the output limited. Teams' push
service sends some message bodies gzip-compressed and base64-encoded (marked by the header
`X-Microsoft-Skype-Content-Encoding: gzip`, or a `cp` field), so veamo cannot read them and treats each
as "something changed: fetch everything again over REST" (`src/events.vo`, a `ponytail:` comment):
correct, but it costs requests and latency on every such push.

The finding proposed `gunzip` and `inflate` in a new `std.compress`, and perhaps `Content-Encoding:
gzip` in std.http. This spec takes the part a program needs now: gzip data, as a std.bytes decoding.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Decompressing a gzip payload (Priority: P1)

A developer whose program receives gzip data (a pushed message, a downloaded `.gz` file, a body
another service compressed) turns it into the original bytes with one call, giving the most bytes the
result may have.

**Why this priority**: it is the gap.

**Independent Test**: data compressed by the standard `gzip` tool, at several levels and sizes,
decompresses to the original bytes; the same data damaged in each part (header, compressed blocks,
checksum, length, truncated) gives an error value, never a crash.

**Acceptance Scenarios**:

1. **Given** gzip data whose original is at most the given maximum, **When** decoded, **Then** the
   result is the original bytes.
2. **Given** gzip data that is several gzip members one after another (as `cat a.gz b.gz` makes),
   **When** decoded, **Then** the result is the originals joined, as the `gzip` tool gives it.
3. **Given** gzip data whose original is larger than the maximum, **When** decoded, **Then** the
   result is an error value saying the limit was passed, and no more than about the maximum was ever
   held in memory for it.
4. **Given** data that is not gzip, or gzip that is damaged or cut short, **When** decoded, **Then**
   the result is an error value that says what is wrong in the form std.bytes uses for its other
   decodings (`invalid gzip: ...`).
5. **Given** the empty bytes value or a maximum below 0, **When** decoded, **Then** an error value,
   not a crash.

---

### User Story 2 - The veamo case end to end (Priority: P1)

A developer reads a base64 text field holding gzip-compressed JSON and gets the JSON.

**Why this priority**: it is the finding's concrete use; it shows the pieces fit (base64, gzip,
UTF-8, JSON) without glue code.

**Independent Test**: a text made with `gzip | base64` from a JSON document is read back to the same
JSON with `from_base64`, the new decoding, `to_text` and `parse_json`, each step's error passed up with
`try`.

**Acceptance Scenarios**:

1. **Given** base64 of gzip of a JSON text, **When** decoded in those four steps, **Then** the JSON
   value equals the original's.

### Edge Cases

- A gzip member with the optional header fields (file name, comment, extra field, header checksum) is
  read; the fields are ignored.
- Zero bytes after the last member (padding some tools write) are allowed; anything else after it is
  `invalid gzip`.
- A compression method other than DEFLATE, or reserved header flags, is `invalid gzip` naming that.
- A stream of maximal expansion (a few KB that would expand to gigabytes) stops at the maximum: the
  time spent is proportional to the maximum, not to what the data would expand to.
- The result is byte-for-byte the original whatever the platform (x86-64, ARM64, RISC-V).

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: std.bytes has a function that decodes gzip data (RFC 1952, DEFLATE per RFC 1951, one or
  more members) into the original bytes, given the most bytes the result may have.
- **FR-002**: Every failure is an error value `invalid gzip: <reason>`, the reasons from the existing
  reader (damaged header, unsupported method, damaged blocks, ends early, checksum, length) plus the
  limit (`more than N bytes`). It is never a runtime error, a crash or a hang.
- **FR-003**: The maximum is required in every call; a negative maximum is an error value. Memory held
  for one call is bounded by about the maximum, whatever the input.
- **FR-004**: The function needs no effect.
- **FR-005**: The reference's std.bytes row, the function's doc comment (with examples that `vo test`
  runs) and the guide's std.bytes section state it.

### Key Entities

- **gzip data**: `bytes` holding one or more gzip members.
- **Maximum**: an `int`, the most bytes the decoded result may have.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: For every file of a corpus (texts, JSON, binary, empty, 1 byte, 1 MiB; gzip levels 1, 6
  and 9; with and without a stored name), decoding gives the original exactly.
- **SC-002**: A fuzz run of at least 10,000 mutated gzip inputs (bit flips, truncations, insertions)
  ends with every input giving either the original or an error value: no crash, no runtime error, no
  sanitizer report.
- **SC-003**: A 1 MiB gzip input of maximal expansion with a maximum of 1 MiB fails within 1 second.
- **SC-004**: Decoding 10 MiB of typical JSON takes no more than a few times what the `gzip` tool
  takes, and well under a second on the reference machine.
- **SC-005**: The reference grows by at most a few words, within its token budget.
- **SC-006**: veamo's "fetch everything again" path for compressed pushes can be replaced by a decode
  (shown by the end-to-end case in User Story 2; the veamo change itself is outside this repository).

## Assumptions

- **In std.bytes, not a new module.** std.bytes already holds the decodings of binary data
  (`from_hex`, `from_base64`), and the reference's rule "`from_X` decodes" names the function
  (`from_gzip`); a module of one function would cost a reference row. A `std.compress` can be made
  when there is a second format.
- **Decoding only.** Writing gzip, raw DEFLATE and zlib streams, and other formats (zip, brotli,
  zstd) are out of scope: no current program needs them. If Teams' `cp` field turns out to be raw
  DEFLATE rather than gzip, that is a follow-up, reusing the same reader.
- **No change to std.http.** std.http does not send `Accept-Encoding`, so a server has no reason to
  compress its answer; a program that asks for gzip by its own header decodes the body with this
  function. Transparent decoding in the client is a follow-up if a program needs it.
- **The maximum is an argument, not a default.** Agents and reviewers see the bound at the call, as
  with std.http's body limits; there is no unbounded form.
- The existing reader's speed (one bit at a time, chosen in spec 041 for a few MB of archive) is
  measured against SC-004; if it falls short, a table-driven decoder is the plan's concern.
