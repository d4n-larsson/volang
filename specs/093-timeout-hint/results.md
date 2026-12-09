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
