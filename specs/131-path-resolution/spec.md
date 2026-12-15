# Feature Specification: resolve a scoped path once, and each scope once

**Feature Branch**: `131-path-resolution`

**Created**: 2026-12-15

**Status**: Implemented (2026-12-15; not released)

**Input**: svorm (the voswarm experiment), on vo 0.36.0. Measured with `strace -c` over 1,000 calls of
`fs.read_at(path, 0, 5)` on one small file:

| Grant | Path | `readlinkat` calls |
|---|---|---|
| `file.read("data/")` | `data/x` | 6,001 |
| `file.read("home:svorm/")`, HOME 6 components deep | `home_path("svorm/") + "x"` | 34,001 |
| the same, HOME 4 components deeper | | 50,001 |

All of them fail with EINVAL (not a link). svorm's seeder made 338,000 of them for about 1,300 reads,
against 51,000 in 0.2.0 with a relative `data/`, and used 0.4 s more CPU over 2.6 s of wall time.

**Why:** `rt_resolve` follows a path one component at a time, calling `readlinkat` on each. One scoped
access resolves:
- the path twice, once in `rt_check_path` and again in `open_parent`;
- each granted scope's root again for every grant on the call path, in both places. A `home:` scope's
  root is the whole home directory, so it pays for every component of HOME each time.

## Decisions

- **D1. The open reuses the check's resolution.** `rt_check_path` keeps what it resolved, for up to two
  paths (a rename checks two), as bytes in fixed buffers. The open that follows takes it instead of
  resolving again, and the entry is used once.
  - This is safe because the open never trusted the resolution. It walks the resolved path from the
    scope's directory one component at a time with `O_NOFOLLOW`, so a link swapped in after the check
    fails the open (spec 013 H4), as it did before.
  - Every scoped open follows its own check, which writes the entry first.
- **D2. A scope's root is resolved once, then confirmed with one `statx` per use.**
  - The first time an access needs a root, it is resolved, and the result is kept together with the
    device and inode of what it names.
  - Each later use runs one `statx` on the root's text, following links (relative roots from the start
    directory's descriptor). The cached resolution is used only when the device and inode are the same,
    and the root is resolved again when they aren't or when `statx` fails.
  - So a directory on the root replaced by a link while the program runs is noticed, and the result is
    what it was before this spec: one system call instead of one `readlinkat` per component.
  - **The key** is the text that gets resolved: for an anchored scope (`home:`, `entry:`, spec 086), its
    base joined with its rest. A test's own home (`vo test`) is a different key.
  - **Not cached:**
    - a root with a component that doesn't exist yet;
    - the root directory itself (its text is empty);
    - resolutions in lexical mode (`rt_resolve_written`, replays), which read no links anyway.
  - At most 64 roots are kept, as permanent strings. Past that, roots are resolved each time.
- **D2a. A refusal is checked once more, every root afresh.** A device and inode can stay the same while
  the root's real path changes: a root moved elsewhere and replaced by a link to itself. So when cached
  roots would refuse an access, in the check, in the open or in `rt_path_allowed`, it is tried again
  with every root resolved, and refused only then. What is allowed is what resolving every time
  allowed.
- **D3. Rejected:**
  - `openat2` with `RESOLVE_BENEATH`, which isn't available under qemu's user mode, where two of the
    three platforms are tested (spec 013 research R3);
  - skipping the walk of a path's prefix that matches a cached root's text: after D1 and D2 the path is
    walked once, and its components are most of what is left.

## Scenarios

1. With `strace -c`, 1,000 `fs.read_at` calls under `file.read("home:x/")` with HOME 6 components deep
   make at most one `readlinkat` per component of the path per call, and none for the scope.
2. Every existing scope, link and anchor case passes unchanged: `tests/cases/fs*`, `tests/cases/security`,
   `fs_steps`, `effects`, and spec 112's link-outside cases.
3. A new case: a file read through a scope, then the scope's directory moved aside and replaced by a link
   to another directory holding the same name, then a read again. It reads the new directory's file,
   as 0.37.0 does (its expected output written with the 0.37.0 binary).

## Requirements

- **FR-001**: `src/rt_effects.c`:
  - `rt_check_path` stores its resolutions (D1), and `open_parent` takes and consumes them.
  - `scope_dir` caches roots, confirmed by device and inode (D2). `rt_resolve` reports whether every
    component existed.
- **FR-002**: `tests/path_cost.py`, skipped when `strace` is missing, checks scenario 1 and the relative
  case.
- **FR-003**: the CHANGELOG.
