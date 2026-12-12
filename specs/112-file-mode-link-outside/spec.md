# Feature Specification: A file's permission bits, and links that leave the scope

**Feature Branch**: `112-file-mode-link-outside`

**Created**: 2026-12-12

**Status**: Implemented (2026-12-12; not released)

**Input**: two findings from a bug sweep of voke (`~/dev/priv/voke`, a build tool in vo), which voke
could not fix alone: "restored outputs lose their file permissions: a `-rw-------` file comes back as
`-rw-r--r--`, so private outputs become readable by everyone; only the executable bit survives", and "a
symlink input or output that points outside the project crashes voke with R0010: vo's function for
checking a path stops the program when a link points outside the allowed folder, though listing a
folder reports such a link without stopping".

Review (2026-12-12):
- **`fs.mode(path) -> result[str]`** (file.read): the permission bits of a file or directory as three
  octal digits, as `chmod` takes them (`"644"`); `err("not found")` for a missing path. Text, not an
  int: vo has no octal literal, and `420` for 644 is unreadable. Setuid, setgid and sticky are not shown.
- **`fs.set_mode(path, bits) -> result[void]`** (file.write): a regular file's permission bits become
  `bits`, exactly three octal digits (`err("invalid mode: X")` otherwise, so `"4755"` cannot set
  setuid); the bits above them are cleared. Only a regular file (`err("not a regular file")`), as
  `set_executable`. Spec 110 kept to the executable bit "until a program asks for other modes"; voke
  has: vo creates every file as 644, so no program could make a private file without `chmod`.
- **A link out of the scope is an err, not R0010.** R0010 is a program asking for what its declaration
  does not grant: a bug in the program's text. A link on the disk is data the program cannot know in
  advance, and voke could only avoid the stop by listing every input's directory each build. So a path
  that is inside the scopes as written (`..` and absolute paths applied, links not followed, as replay
  already checks) but outside once its links are followed is `err("link outside the scope")`;
  `read_file` and `write_file` keep their form, `"cannot read PATH: link outside the scope"`. A path
  outside as written is still R0010. Nothing outside is touched either way, so the grant is no weaker.
- **Declined: R0010 naming the link.** The old report `file.read("in2") is not allowed` named a path
  that looks inside the scope; with the change, that report no longer happens for a link.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A build cache that keeps permissions (Priority: P1)

**Independent Test**: `tests/cases/fs_steps/mode` (a 644 file and a 750 directory read; 600, 000, 755
and back to 644 set and read back, 000 included, which needs no read access; `"4755"`, `"9"`, `"rw-"`
refused; a directory and a missing path refused; recorded and replayed; a literal path outside
`file.write`'s scope is E0503).

### User Story 2 - A project holding a link that leaves it (Priority: P1)

**Independent Test**: `tests/cases/fs_steps/link_outside` (a link to a file and one to a directory
outside `work/`: `info`, `read_file`, `read_bytes`, `each_line`, `write_file`, `append_file`, `mode`,
`set_mode`, `set_executable`, `list_dir`, SQLite's `open` and `run_with`'s directory each give the err,
a link inside keeps working, `delete` removes the link, the literal passes `vo check`, the run replays,
the file outside is unchanged; `work/../outside.txt` is still R0010).

## Requirements *(mandatory)*

- **FR-001**: `mode` and `set_mode` check their paths against the grant (static targets for `vo check`,
  R0010 at run time) and stay beneath the scope as the other `std.fs` functions do.
- **FR-002**: `set_mode` is recorded (event `set_mode`, its path and result) and replays without touching
  the file; `mode` records as an `info` event.
- **FR-003**: `rt_check_path` decides a link out of the scope in one place for every caller; a caller
  that does not turn it into an err fails closed (`rt_open_parent` finds no scope that holds the path:
  R0010). The err is recorded like the operation's own, so replay gives the same result.
- **FR-004**: `vo check` refuses a literal path (E0503) only when it is outside both as written and with
  its links followed, as the run-time check does.
