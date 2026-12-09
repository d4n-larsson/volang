# Results: Starting a program that outlives the call

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

`process.start_detached(program, arguments, vars)` calls `__run_detached`: checked as a run (R0007,
the `process` grant), then a first child calls `setsid`, forks the program and exits; the program gets
`/dev/null` on 0, 1 and 2, nothing else, an empty signal mask, and is not tied to vo's life. vo reaps
the first child and reads the error pipe (end of file: started; four bytes: `run`'s err for the errno).
`process.inherited(names)` is vo code over `env`. Under `vo test` (`t_running`) nothing starts and
`process.started()` (`__started`, signature code `L` = `list[list[str]]`) lists the starts the running
test asked for. Recordings hold a `detach` event written and read like `run`'s; a replay starts nothing.

## Measured

| Criterion | Result |
|---|---|
| SC-001 veamo's opener | `tests/detached.py opener`: `process("xdg-open")` and an `env` scope only; a fake `xdg-open` on `PATH` receives `https://example.test/a b?c=d&e` unchanged and `DISPLAY=:9`. |
| SC-002 survival | `survive`: 10 of 10 each after a normal return, a runtime error, `--timeout 1`, and SIGKILL of vo; the call returns before the helper's 0.5 s sleep ends. |
| SC-003 leaks | `leaks`: 1,000 starts, then no child of vo in `/proc/self/task/*/children` and the same number of open descriptors. `streams`: 0, 1, 2 are `/dev/null`, the same descriptors as a clean start, another session id. |
| SC-004 tests start nothing | `tests`: a test that starts a helper passes and the helper never runs; `process/detached_test` and the guide example check `started()`. |
| SC-005 nothing else changes | `make quick AREA=fs`, `docs`, `recorded`; `tests/cases/process`, `process_steps`, `stream.py` pass. Changed: three std.process/std.fs recordings' fingerprint lines (`fs_steps/record_replay`, `process_steps/dir_replay`, `dir_replay_02`). Reference 15,200 of 15,200 before and after: the row gained `start_detached`, `inherited`; the recording bullet's list of request fields moved to R0014's catalog entry. |

## Incident during implementation

The first version checked `rt_testing()` for "inside `vo test`", which is true only for recorded tests.
One run of `process/detached_test` therefore really started `/usr/bin/xdg-open "https://x.test/a b"`
on the development machine (with an empty environment; nothing was found running afterwards). Fixed by
using `t_running`, the flag std.terminal uses for the same rule; every later check uses fake programs.

## Deferred (the user's call: long-running tests after the feedback batch)

`make test`; GC stress and the instrumented build; ARM64 and RISC-V (the new `SYS_setsid` numbers for
ARM64 and RISC-V, 157, are untested there); the gate.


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
