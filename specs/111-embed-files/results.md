# Results: Files embedded in a program

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-12

- `embed` and `embed_bytes` are builtins 141 and 142. `check_builtin` (`src/check_expr.c`) takes the path
  through `const_template` (a literal or a constant), reads the file with `embed_load` (`src/embed.c`),
  and turns an `embed` call into an `N_STR` literal marked `NF_CONST`, as a constant's use is; an
  `embed_bytes` call keeps the bytes in its `N_E` for the builtin. `check_const.c` lets `embed` be a
  constant's value and a literal position's argument (`embed_call`).
- `embed_load` resolves the path from the naming file's directory and requires the resolved file inside
  `entry_repo()` (the repository search moved out of spec 109's `entry_scope_inside`), or `entry_tree()`
  without one: a regular file of at most 16 MiB, UTF-8 for `embed`. A package file is refused.
- Every embedded file of a check is listed (`embed_begin` in `check_program`): `rp_fingerprint` adds them
  (unchanged when there are none), `vo build` writes a `K_EMBED` record and the bytes per path, and a
  built program registers them (`embed_add_app`) and reads them from there. `vo impact` maps a diff of an
  embedded file to the items that name it (`embed_diff_path`, `embed_changed_in`).

| Criterion | Result |
|---|---|
| Tests | `embed_steps/files` (a constant, bytes and `sql(embed(...))`; the built program runs with the sources gone), `embed_steps/errors` (seven E0218 cases, the fix to `embed_bytes`), `embed_steps/nogit` (the entry's directory bounds it). By hand: a replay after an embedded file changed notes the change; `vo impact` reports the constant, the function using it and its test. |
| Security review | Fixed the same day, before any release: (1) a NUL in the path passed the bound check and opened a file outside it, so a program without `file.read` printed any file; now E0218 for control characters. (2) A repository at or above `$HOME` no longer bounds anything (`entry_repo`), also for `entry:` scopes. (3) "outside" no longer depends on whether the file exists (`rt_resolve` before any open). (4) `em_read` opens once and checks `/proc/self/fd/N` and the type on that descriptor, so a swapped link or a pipe is not read and does not hang the check. (5) 64 MiB in all, a path counted once. Cases `embed_steps/errors` (now 10), `home` (steps' `env` takes `{work}`), `total`. |
| SC-001 | voke's `src/help.vo` can be `export fn page() -> str { return embed("../site/docs/agents.md"); }`. Not changed in voke here. |
| Docs | E0218 in `docs/errors.md`, E0212's text; the reference's constants paragraph and builtin table (15,198 of 15,200 tokens: the `vo test` paragraph's `--list` fields and failure display were shortened, both in the JSON fields); the files guide ("Files in the program"); `vo build`. `tests/doc_examples.py` takes a `text` block with a `# file:` line as an embedded file, `tests/catalog.py` an `assets/` file. |
