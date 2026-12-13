# Feature Specification: fs.read_at, and the background's stop in the docs

**Feature Branch**: `119-read-at`

**Created**: 2026-12-13

**Status**: Implemented (2026-12-13; not released)

**Input**: the voswarm experiment's report (`/home/dan/dev/priv/voswarm`, a BitTorrent-like peer):

- "Each peer holds its whole file in memory to serve pieces, because std.fs can't read at an offset."
  Memory then grows with the file: 16 MiB per peer in the kit's load step. `each_chunk` reads a file
  in pieces, but only from the start, so reading piece i means reading every piece before it.
- "Peers never announce stopped. On SIGTERM the server kills the background task without waiting."
  The peer runs as the background function of an HTTP server, the only way a long-running program
  escapes `vo run`'s 10 s default timeout (that is a separate spec). The behaviour it wanted exists:
  with a setup from `http.with_teardown`, the background function sees `stopping()` and is waited for
  (spec 072). Only `with_teardown`'s doc comment said so. `serve_workers_background`'s said "ended
  without being waited for", and `web.serve_app_background`'s said nothing about the stop.

Decisions, taken by default and open to change:
- **`fs.read_at(path, offset, n) -> result[bytes] uses file.read`** over the builtin `each_chunk`
  already uses (`__fs_block`). It reads up to `n` bytes from byte `offset`: fewer at the end of the
  file, none past it. `n` is 1 to 16777216 (each_chunk's limit) and `offset` 0 or more, else an err
  (checked in vo, so the err names read_at's arguments, not "the chunk size"). Only regular files, as
  each_chunk.
- **No write at an offset.** A peer can keep each piece in a file of its own until the file is complete.
  A write in place is a bigger change (a file opened for writing and kept open, or a rewrite of the
  rest) and waits for a program that needs it.
- **Docs only for the stop.** The two background functions' comments now say both cases. The behaviour
  doesn't change.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A piece of a large file (Priority: P1)

A peer serving piece i of a shared file reads `fs.read_at(path, i * piece_size, piece_size)` and holds
only that piece in memory.

**Independent Test**: `tests/cases/fs_steps/read_at`.

**Acceptance Scenarios**:

1. On a 10-byte file: offset 0 by 4 is `0123`, 4 by 4 is `4567`, 8 by 4 is `89` (the end), and 10 or 99
   by 4 is empty.
2. A negative offset, n of 0 or of 16777217 are errs naming the value. A missing file, a directory and a
   pipe are the errs each_chunk gives.
3. A recorded run replays with the file gone, with the same output.

### User Story 2 - A background that says goodbye (Priority: P2)

A background function that has to tell another service it is leaving (a tracker, a registry) finds, in
the doc comment of the function it calls, that it needs a setup from `with_teardown` and a loop that
checks `stopping()`.

**Acceptance Scenarios**:

1. `vo doc std.http` and `vo doc std.web` show the sentence under `serve_workers_background` and
   `serve_app_background`.
2. Checked by hand on 2026-12-13: a background looping until `stopping()`, with a teardown, printed its
   last line at SIGTERM, and the stop record said `"background":"returned"`.

## Requirements *(mandatory)*

- **FR-001**: std.fs exports `read_at(path: str, offset: int, n: int) -> result[bytes]` with the rules
  above; its scope is checked as every file.read operation's.
- **FR-002**: Its doc comment has examples that `vo test` runs.
- **FR-003**: The language reference does not change.

## Results (2026-12-13)

- Shipped as specified. `fs_steps/read_at` covers story 1. The `vo doc` listings of std.fs, std.http
  and std.web changed, and so did the recording fingerprints, as for every std change.
- The site's "Files and processes" guide names read_at after each_chunk, and the changelog
  (Unreleased) names both changes.
