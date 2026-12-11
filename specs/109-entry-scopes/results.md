# Results: File scopes from the entry file's directory

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-11

- `scope_anchor` (`src/effects.c`) knows `entry:` (3); `es_add_scope` keeps leading `..` components of
  one and refuses any after a name.
- `entry_scope_inside` (`src/rt_effects.c`) finds the repository (the nearest `.git` above the entry's
  resolved directory, `entry_tree` in `src/loader.c`) and resolves the scope with `rt_anchor_path`;
  `check_effects.c` reports E0506 when it is outside. A built program skips it.
- `anchor_find(3)` is the entry's directory (none in a built program); `rt_anchor_path` lets an
  `entry:` path start with `..`, which leaves the base's last directories off. `std/fs.vo` `entry_path`.

| Criterion | Result |
|---|---|
| Tests | `fs_steps/entry_scope`. By hand: the same program from the repository's root, from `src/` and from `/tmp` reads the same file; a path outside the grant is R0010; a built program prints its fallback; `vo test --record` and `--replay` pass. `anchored_scopes.py` (30 cases), `scope_paths.py` (300 programs). |
| Changed | E0506's general message names `entry:` (5 golden cases); the recordings' fingerprints in `fs_steps/record_replay`, `replay_denied` (std.fs changed). |
| Docs | E0506 in `docs/errors.md`, the effects guide ("Files beside the program"), the reference's scope bullet (15,198 of 15,200 tokens: the structure paragraph's note on effect parameters, which W0704's entry gives, was cut). |
