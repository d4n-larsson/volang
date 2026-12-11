# Results: A file's modification time and executable bit

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-11

- `fs_info` (`src/fs.c`) takes a detail flag: with `__fs(1, path, "d")` the text after the kind is
  `" <ms> <1|0>"` (statx's `stx_mtime`, the owner's executable bit). `info` and listings pass no flag, so
  their recordings are unchanged.
- `__fs(7, path, "1"|"0")` is `fs_set_executable`: opened through `rt_open_file` (the scope's link rules),
  checked to be a regular file, `fchmod`. It needs read access to the file, a known limit (`ponytail:` in
  the code). Effect `file.write` in `fs_op_effects`; the three functions are static targets.
- Event kind 50 `set_executable` (`src/vo.h`, the tables in `src/replay.c`).

| Criterion | Result |
|---|---|
| Tests | `fs_steps/executable`. By hand: times agree with `stat -c %.3Y`; 644 → 755, 600 → 700; a computed path through a link out of the scope is R0010; a run recorded with `set_executable` replays without changing the modes. |
| Fixed after | A run denied because of a link did not replay (R0014 naming the same path twice), since replay checks paths lexically; older than this spec. A recorded `denied` that the lexical check lets through now repeats the R0010 (`rp_denied`, `src/replay.c`), without the file system, so a forged recording still learns nothing about it (L2): `security/m1_forged_ok`'s probe is R0010 instead of R0014. Test: `fs_steps/replay_link_denied`. |
| Docs | The files guide (the two readers, a row for `set_executable`); the reference's std.fs row (15,200 of 15,200 tokens: `ceil` left out of the std.math row). |
