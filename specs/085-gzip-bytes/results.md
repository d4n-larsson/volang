# Results: Reading gzip data

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

`bytes.from_gzip(b, max_bytes)` calls the new builtin `__gunzip` (id 133), which runs `vo package`'s
gzip reader (`src/inflate.c`, spec 041) unchanged but for an `over` flag: `gzip_unpack` returns -2 when
the output passed the limit, so the message names the caller's maximum (`vo package` keeps its
"64 MiB" text). The parameter is `max_bytes`, not `max`: `max` is a builtin and cannot name a local.

## Measured

| Criterion | Result |
|---|---|
| SC-001 corpus | `gzip_check.py` `corpus`: 36 inputs (empty, 1 byte, text, 64 KiB lorem, 1 MiB JSON, 1 MiB random × levels 1, 6, 9 × with and without a name) give the original's SHA-256. The `gzip` tool's own output (with its timestamp) decodes in the quickstart. |
| SC-002 fuzz | 10,000 mutated inputs (`build/vo`): every answer the original's hash or `invalid gzip: ...`, no `ok` wrong. 103 refusals of what Python reads, all of the two kinds Python is laxer on: the empty input (Python gives `b""`) and reserved header flags (zlib refuses those too). **Not yet run under the instrumented build or GC stress** (deferred, see below). |
| SC-003 bomb | 1 GiB of zeros gzipped (1,043,656 bytes) with a 1 MiB maximum: `invalid gzip: more than 1048576 bytes` in 0.03 s. |
| SC-004 speed | 9,995,479 bytes of JSON in 0.22 s, start-up and base64 included (reader alone, standalone: 0.085 s; `gzip -dc` 0.048 s). |
| SC-005 reference | 15,199 of 15,200 tokens before and after: `from_gzip(b, max_bytes)` in the std.bytes row; ": no shell" dropped from the std.process row (its bullet says it). |
| SC-006 veamo | `bytes/gzip_json`: base64 → `from_gzip` → `to_text` → `parse_json` with `try`, non-ASCII content; a damaged payload's err passed up. |

## Golden cases

New: `bytes/gzip` (17 lines: members, padding, every damage, the limits), `bytes/gzip_json`.
Changed, as `vo doc` lists std.bytes: `doc/bytes_module` (the new entry), `doc/all` and `doc/all_json`
(the module's description gains "gzip").

## Deferred (the user's call: long-running tests after the feedback batch)

- T018: `tests/cases/bytes` under GC stress at interval 1 and the instrumented build, and the full
  `gzip_check.py` under the instrumented build.
- T019: `make test`.
- Run so far: `make quick AREA=bytes` and `AREA=packages` (package_fetch, package_git and the rest),
  `gzip_check.py` in full on `build/vo`, `site_examples.py`, `ref_examples.py`.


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
