# Results: R0009 says when its limit was the default

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

`src/main.c` records whether `--timeout` was given; `rt_timeout` (`src/interp.c`) then says, for the
default limit, "Time limit of 10 s exceeded: `vo run` stops a program after 10 s unless given `--timeout
SEC`; a program meant to run longer takes `--timeout 0` (no limit) or is built with `vo build`.", under
`vo test` "... each test gets 10 s unless `vo test --timeout SEC` gives it more.", and with `--timeout N`
given, today's "Time limit of N s exceeded.". The default stays 10 s (review in the spec).

| Criterion | Result |
|---|---|
| SC-001 | `run/timeout_default` and `test/timeout_default` (each waits out the real 10 s) show the two messages exactly. |
| SC-002 | All 1,652 golden cases pass; the 19 golden and 9 step cases that reach R0009 (all with `--timeout`) are unchanged. `catalog.py` passes with R0009's entry describing the defaults. |

No reference change (it already states the default). Long tests deferred with the rest of the batch.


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
