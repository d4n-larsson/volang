# Feature Specification: Scopes that name a file

**Feature Branch**: `113-file-scopes`

**Created**: 2026-12-12

**Status**: Implemented (2026-12-12; not released)

**Input**: found while testing spec 112: `uses file.read("outside.txt")` passes `vo check` and the
run-time check, but the operation fails: `fs.info("outside.txt")` says `missing`, `read_file` is
"cannot read outside.txt", and with `file.write("new.txt")`, `write_file("new.txt", ...)` is "cannot
write new.txt". Every scoped operation opened its scope as a directory, which a file is not.

Review (2026-12-12):
- **Make file scopes work, not reject them.** A scope naming one file is the narrowest grant there is
  (`file.read("app.toml")`), agents write it unprompted, and the checker cannot tell a file scope from a
  directory scope: the text is normalized (`"data"` and `"data/"` are one scope, and `vo.effects`
  records rely on it), and the target may not exist yet when the program is checked. So it is decided
  by the disk at run time: a scope that is not a directory (a file, or nothing yet) is reached as its
  name in its resolved directory.
- **A file scope may be deleted and renamed onto.** Delete and rename never remove a scope directory
  (spec 017: that would let the grant's structure change under the program). A file scope exists to
  reach that file, so `file.delete("app.lock")` removes it; a directory scope stays refused (R0010).
- **A scope is shown as written** (found while testing): `vo fmt`, `vo.effects` and messages showed
  `"app.lock"` as `"app.lock/"`, which reads as a directory. A scope written without a final `/` is
  now shown without it; what it grants and how it compares are unchanged.
- **Declined: a database's companion files.** SQLite writes `app.db-journal` (or `-wal`, `-shm`) beside
  the database; a scope naming only `app.db` does not cover them, and the R0010 names the journal. A
  database needs a scope for its directory, as before.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - The narrowest grant (Priority: P1)

**Independent Test**: `tests/cases/fs_steps/file_scope` (a file scope that is a link to a file read and
its `info`; a missing file scope written, appended, read, its mode set; `list_dir` on a file scope is
"not a directory"; a lock file deleted, then "not found"; a file scope nested in a directory scope
deleted; renamed onto when missing, "already exists" when present; recorded and replayed; a directory
scope's delete still R0010; a literal sibling of a file scope E0503; SQLite under a file scope R0010 on
the journal).

## Requirements *(mandatory)*

- **FR-001**: `open_parent` (`src/rt_effects.c`), through which every scoped operation reaches its
  path, opens a scope that is not a directory as a name in its resolved parent directory when the path
  is the scope itself; every operation then acts on it as on any file, without following a link.
- **FR-002**: Delete and rename refuse the scope itself only when it is a directory.
- **FR-003**: Nothing else changes: the run-time check (`path_under`) and `vo check` already accepted
  a path equal to its scope.
