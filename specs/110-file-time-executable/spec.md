# Feature Specification: A file's modification time and executable bit

**Feature Branch**: `110-file-time-executable`

**Created**: 2026-12-11

**Status**: Implemented (2026-12-11; not released)

**Input**: a note from the agent building voman (`~/dev/priv/voman`, a build tool in vo): "there are no
file timestamps or modes in vo, so voman hashes every file each build. It also goes through sh for
programs found on PATH (outside the project), executable bits, and copying files into sandboxes."
voman's own spec (`docs/SPEC.md`, "Where vo is in the way") expected the first two.

Review (2026-12-11):
- **`fs.modified(path) -> result[int]`** (file.read): when a file or directory last changed, in
  milliseconds since 1970 as `std.time` counts; `err("not found")` for a missing path. Milliseconds, not
  nanoseconds: a build tool pairs the time with the size (`fs.info`) before it trusts either.
- **`fs.executable(path) -> result[bool]`** (file.read): whether path is a regular file its owner may
  run; anything else is false; missing is `err("not found")`.
- **`fs.set_executable(path, on) -> result[void]`** (file.write): `true` adds the executable bit
  wherever the file is readable (644 becomes 755, 600 becomes 700, as `chmod +x` under umask 022);
  `false` clears all three. Only a regular file (`err("not a regular file")`). Only the executable bit:
  voman needs nothing else, and no program has asked for other modes.
- `fs.Info` is unchanged, so no `match` on it breaks; the two readers ask `__fs(1, ...)` for more detail.
- **Declined: `fs.copy`.** voman copies with `cp -p` to keep the executable bit; with it,
  `read_bytes`, `write_bytes` and `set_executable` copy a file.
- **Declined: programs on `PATH`.** voman's grant has `file.read("./")`, so a tool in `/usr/bin` cannot
  be read and hashed; reaching it through `process("sh")` is the hole `docs/security.md` describes. A
  lookup function would give the path, but reading it would still need a scope that covers it.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A build tool without a shell for file metadata (Priority: P1)

**Independent Test**: `tests/cases/fs_steps/executable` (the time of a file and a directory; a missing
path; a 644 script made executable and run through `std.process`; a 600 file; the bit cleared; a
directory and a missing path refused; a literal path outside `file.write`'s scope is E0503).

## Requirements *(mandatory)*

- **FR-001**: `modified`, `executable` and `set_executable` check their paths against the grant (static
  targets for `vo check`, R0010 at run time) and stay beneath the scope as the other `std.fs` functions do.
- **FR-002**: `set_executable` is recorded (event `set_executable`, its path and result) and replays
  without touching the file; the readers record as `info` events.
