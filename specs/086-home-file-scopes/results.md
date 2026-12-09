# Results: File scopes in the user's home and configuration directories

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

A file scope may start with an anchor: `"config:app/"` (`$XDG_CONFIG_HOME` when absolute, else
`$HOME/.config`) or `"home:notes/"` (`$HOME`). `es_add_scope` keeps the prefix and normalizes the rest;
`"home:"` alone and a scope starting `~/` are E0506 (the latter with the fix `home:`). A scope without
an anchor never covers an anchored one. `std.fs.config_path(p)`/`home_path(p)` (builtin `__anchor`)
give absolute paths with no effect, so no file operation changed. At run time `scope_dir` resolves an
anchored scope from `anchor_base`, the one place a base is found: recorded the first time in a run
(event `anchor`), taken from the recording in a replay; `open_parent` opens an anchored scope by its
resolved absolute directory and walks below it as before. Under `vo test` each test's anchors are
`$TMPDIR|/tmp/vo-test-PID-N` (made 0700 on first use, refused if it already exists) and it is removed
after the test without following links.

## Measured

| Criterion | Result |
|---|---|
| SC-001 veamo's shape | `effects Storage = file.read("config:veamo/"), file.write("config:veamo/")`, no `env`: `anchored_scopes.py use`, the quickstart, `effects/anchored_record` (record line `"config:veamo/"`; widening to `"config:"` is E0504). |
| SC-002 escapes | `escape`: a sibling, `..`, an absolute path elsewhere and a link leading out are each R0010 with nothing written outside. A link swapped after the check is covered by the shared component walk (`tests/scope_paths.py`, unchanged and passing); not re-run against an anchored scope. |
| SC-003 real home untouched | `tests`: a `vo test` run (a pass, a failure after writing, a timeout after writing) leaves the fake `HOME` and `/tmp/vo-test-*` as they were. Every script sets `HOME` to a scratch directory. |
| SC-004 replay | `replay`: recorded with `HOME=A`, replayed with `HOME=B` and with `HOME` unset: same output; one `anchor` event. |
| SC-005 nothing else changes | `make quick` areas effects, fs, docs, testing, recorded pass. Changed golden files: five E0506 outputs (the generic message now names the anchors), two recordings' fingerprint lines (`fs_steps/record_replay`, `replay_denied`: they import std.fs). |
| SC-006 reference | 15,199 → 15,200 of 15,200 tokens: the anchors and the two functions in the scopes sentence (+16 words), cut from the query section's opening and the record paragraph's last clause. |

## Notes

- Before this spec, `"config:veamo/"` was accepted as a directory named `config:veamo` under the start
  directory, and `"~/x/"` as one named `~`; both now mean something else or are refused (CHANGELOG).
- A test that prints an absolute anchored path prints the PID: the guide says to compare contents.
- File permissions (veamo's `process("chmod")`) stay out of scope.

## Deferred (the user's call: long-running tests after the feedback batch)

`make test`; the new cases under GC stress and the instrumented build (`rm_contents`, `anchor_base`);
ARM64 and RISC-V; the gate.


## Long tests (run 2026-12-09, after the feedback batch, over specs 084–093 together)

- `make test`: passes, after three fixes the batch run found (commits `39589e14`, `117cda08`): std.bytes'
  base64url back on builtins (spec 088 had made token-authenticated requests 16 µs slower), recordings'
  fingerprints, and `migrate.py`/`spec_identity.py` following spec 093's R0009 message.
- Instrumented build (ASan, UBSan): 1,652 of 1,652 golden cases, no report.
- GC stress at interval 1: 1,652 of 1,652 (`run/oom_small` timed out once under the parallel load, passes
  alone in 25 s; untouched by the batch).
- ARM64 and RISC-V under qemu: all golden cases (`crypto/password` and `image/fit_sizes` timed out once under
  load, pass alone on both).
- The gate was not run.
