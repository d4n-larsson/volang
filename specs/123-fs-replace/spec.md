# Feature Specification: fs.replace_file, a rename over an existing file

**Feature Branch**: `123-fs-replace`

**Created**: 2026-12-14

**Status**: Implemented (2026-12-14; not released)

**Input**: the voswarm peer, finding 3:

- "Replacing a file atomically from a file on disk: fs.rename fails when the target exists, and
  fs.write_atomic needs all the bytes in memory. To replace a damaged data/NAME without holding it in
  memory I delete it, then rename the assembled file into place, which leaves a short window with no
  data/NAME (allowed by the spec, but racy in general). A rename that replaces, or write_atomic from a
  path, would close it."

`fs.rename` uses `renameat2(..., RENAME_NOREPLACE)` (`src/fs.c`), so "an existing to is an error and
nothing changes". That is a deliberate guard and stays. `write_atomic` writes the bytes to a temporary
file beside the path, syncs it, and renames it over the path. That is the same final step, but only
for bytes in memory. `fs.copy` also reads the whole file (`read_bytes`).

## Decisions for review

- **D1. A new function, not a flag on rename.**
  `fs.replace_file(from: str, to: str) -> result[void] uses file.write, file.delete`. It moves `from` to
  `to` in one step: a reader of `to` sees the old file or the new one whole, never no file. It needs
  the same grants as `rename`: file.delete for from, file.write for to. Replacing `to` needs only
  file.write, as with `write_atomic`. `rename` keeps its guard, so its existing callers can't start
  destroying files by accident.
  Rejected: `write_atomic_from(path, from)`. It would copy, which is slow for large files and still
  needs room for two copies. And a program that has already assembled the file beside the target only
  needs the rename.
- **D2. Files only.** `from` must be a regular file (or a link, which is moved, not followed). A
  directory as `from` is `err("not a regular file: ...")`. `to` may be missing or a file. A directory at
  `to` is `err("is a directory")`, never replaced, even when empty. Replacing directories is
  `rename(2)`'s hard part and no program has asked for it.
- **D3. Durable like write_atomic.** `from`'s data is synced before the rename, so after a crash `to` is
  the old file or the complete new one. The directory isn't synced, the same as `write_atomic`:
  after a crash the rename itself may be lost.
- **D4. Permission bits are `from`'s.** It's a move: what was assembled is what lands. This differs from
  `write_atomic`, which keeps the replaced file's bits. The doc comment says so. A program that wants the
  old bits reads them with `fs.mode(to)` first and sets them on `from`.
- **D5. Same file system.** Like `rename`, from and to on different file systems is an error naming
  it. Copying would lose the one-step guarantee.
- **D6. Recording.** Like rename: the outcome is recorded, and replay touches no file.
- **Out of scope.** `fs.copy` reading the whole source into memory. A copy that streams belongs with
  `each_chunk`, and nobody has hit the limit yet. It is noted here because the finding is close to it.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Replace a damaged file without a gap (Priority: P1)

A peer assembles `data/.NAME.new` from its part files with `fs.append_file`, then calls
`fs.replace_file("data/.NAME.new", "data/NAME")`. A reader polling `data/NAME` always finds a file.

**Acceptance Scenarios**:

1. `to` missing: like rename, ok.
2. `to` an existing file: ok, `to` has `from`'s bytes and bits, and `from` is gone.
3. `to` a directory: err, and nothing changes. `from` a directory: err, and nothing changes.
4. `from` missing: `err("not found")`.
5. No file.delete on from, or no file.write on to: R0010, as rename.
6. A step case: a reader loop that stats `to` thousands of times while the program replaces it 100 times
   never finds it missing.
7. A recorded run replays with the files gone, with the same output.

## Requirements *(mandatory)*

- **FR-001**: `fs.replace_file` as D1 to D6 say.
- **FR-002**: `rename`'s doc comment points at `replace_file`: "an existing to is an error and nothing
  changes (`replace_file` replaces it)".
- **FR-003**: CHANGELOG, and the site's standard-library page. The reference is unchanged.

## Success Criteria *(mandatory)*

- **SC-001**: Scenarios 1 to 7 as golden and step cases.
- **SC-002**: voswarm's delete-then-rename becomes one `fs.replace_file`, and the check is still 96 of 96.
- **SC-003**: Every existing case passes unchanged.

## Results (2026-12-14)

- **Named `replace_file`, not `replace`**: std names are unique across modules (`std_names.py`), and
  `std.text` has `replace`.
- `std/fs.vo`: `replace_file` over `__fs(10, from, to)`. `src/fs.c`: `fs_rename(from, to, replace)` checks both
  kinds (`statx`, links not followed), `fsync`s a regular file, and then calls `renameat2(..., 0)`.
  `io_fs` treats op 10 like rename (two paths, the same grants) and records it as a rename event: same
  paths, same result, so no new event kind was needed. The checker's tables (`fs_op_effects`, the
  per-argument grant table) know op 10.
- Case: `tests/cases/fs_steps/replace` covers scenarios 1–4 and 7, plus a file replaced onto itself
  (`rename(2)` does nothing, ok).
- Scenario 5: a literal `to` outside the grant is E0503 at check time, as for rename.
- Scenario 6, checked by hand: a reader called `stat` 85,337 times while the program replaced the file
  100 times, and never found it missing.
- `rename`'s doc points at `replace_file`. Docs: the site's files guide (the table, and the paragraph on atomic
  writes), the standard-library overview and CHANGELOG.
