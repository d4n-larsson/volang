# Results: Scopes that name a file

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-12

- `open_parent` (`src/rt_effects.c`): when opening the outermost scope as a directory fails with
  `ENOTDIR` or `ENOENT` and the path is the scope itself, it opens the scope's resolved parent (by its
  absolute path, as spec 086's anchored scopes and `fs_mkdir_one` already did) and returns the scope's
  resolved last component as the name. The strict check (delete, rename) moved after the walk: it
  refuses the scope itself when it is `.` or a directory (`statx` without following a link).
- `fs_mkdir_one`'s special case for a missing scope directory still holds: `open_parent` now gives it
  the parent and the name, which it uses as for any other directory.

| Criterion | Result |
|---|---|
| Tests | `fs_steps/file_scope`. `make test` passes (the examples and `diff_engines.py` run by hand after a `grammars.py` failure, fixed by formatting the new tests). |
| Open | `vo fmt` and every report show a file scope as `"app.lock/"`: scopes are kept with a `/` after each component, which the coverage test (a byte prefix) relies on, so a file scope reads as a directory. |
| Docs | The effects guide (the scope table; a paragraph on file scopes and SQLite), the files guide (deleting a file scope), `docs/errors.md` E0506, `docs/security.md` S2, the reference (15,200 of 15,200 tokens), CHANGELOG. |
