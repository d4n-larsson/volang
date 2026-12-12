# Results: A file's permission bits, and links that leave the scope

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-12

- `rt_check_path` (`src/rt_effects.c`) returns 1 instead of raising R0010 when the refused path is inside
  every scoped grant as written: `rt_resolve_written` is `rt_resolve` with link following off (the
  `res_lexical` flag, beside replay's own lexical mode), for the path and the scopes. `RT_LINK_OUTSIDE`
  (`src/vo.h`) is the text. Callers that return the err: `io_fs` and `fs_block` (`src/fs.c`),
  `io_read_file`/`io_write_file` (`src/replay.c`), `sql_prim_open` (through `event()`, so it is recorded),
  `open_dir` in `src/process.c`. `slot_of` (a database whose path was swapped for a link after its open)
  keeps R0010.
- `fs_info`'s detail ends with the three octal digits; `__fs(8, path, bits)` is `set_mode`. `fs_chmod`
  (was `fs_set_executable`) opens the file with `O_PATH` through `rt_open_file` (no link followed,
  beneath the scope) and changes it with `fchmodat2(fd, "", mode, AT_EMPTY_PATH)`, or on a kernel before
  6.6 (`ENOSYS`) through `/proc/self/fd/N`. This removes spec 110's limit that a file its owner may not
  read could not be changed. Event kind 51 `set_mode`.
- `fx_report_literals` (`src/check_effects.c`) accepts a literal inside either as written or resolved.

| Criterion | Result |
|---|---|
| Tests | `fs_steps/mode`, `fs_steps/link_outside`. By hand: the `/proc/self/fd` fallback forced on gives the same output. `make test` passes except `held_ws.py --quick`'s memory group under the full suite's load (3 of 255; 0 in two runs on its own; no WebSocket code changed). |
| Changed expectations | R0010 → the err in `effects/path_scope_link`, `fs_steps/links`, `fs_steps/replay_link_denied` (now a recorded err that replays), `security/h1_subscope_link`, `security/h4_inside_link`; nothing is read in any of them. `fs_steps/record_replay` and `replay_denied`: the fingerprint (std/fs.vo changed). `tests/scope_fuzz.py`'s oracle: R0010 exactly when outside both as written and resolved, never a read when outside; `tests/anchored_scopes.py`: a link out of `config:veamo/` is the err. |
| Docs | The files guide (`mode`, a row for `set_mode`, links out of the scope), the effects guide, `docs/errors.md` R0010, `docs/security.md` S2, the reference (std.fs row; the run-time check, 15,199 of 15,200 tokens), CHANGELOG. |
