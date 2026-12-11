# Results: One note per callee, and a test's servers' logs kept with the test

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-11

- `src/effects_record.c` `rec_via`: a note only for the first edge of a caller-callee pair
  (`rec_called_before`), counting the later ones (`rec_calls_after`); the JSON list is unchanged.
- `cap_child` (`src/rt_io.c`): set where a worker (`src/workers.c`), a server's worker
  (`src/serve_workers.c`) or a task (`src/task.c`) turns `cap_on` off under a test, inherited by the
  processes it starts. `rt_log_write` (`src/rt_log.c`) then skips the level filter and writes to stdout,
  the pipe the parent captures.

| Criterion | Result |
|---|---|
| Notes | `effects/repeated_calls`; the 201 effects, effect sets, spec and const cases are unchanged (none had a callee called twice). |
| Logs | `log/worker_records`; a std.web app with `request_logs()` tested through vo-e2e 0.2.0: before, its request records were on the terminal between PASS and FAIL; now one is shown under the failing test and none under the passing one. |
