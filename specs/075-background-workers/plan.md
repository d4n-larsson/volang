# Implementation Plan: Workers started by a server's background function

**Spec**: [spec.md](spec.md)

## Summary

Worker slots are already per process: `workers_forget()` empties the table in every serving process, and
each worker child arms `sys_die_with_parent`. So the background process can hold its own workers with
no new machinery. Three changes: `w_start` accepts the background process (`sw_may_start_workers`: the
background process, not a task within it); a worker child drops the server's ties it inherited
(`sw_child_forget`: socket pair, teardown, stop flag) and resets `task_depth`, so `exit` and runtime
errors take the worker path; the R0007 message and the docs of `std.workers`, `std.http` and `std.web`
name the new place.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | No new syntax or function; a place where an existing function stopped with R0007 now works. | Pass |
| II. Machine-readable feedback | R0007's message changes wording (codes and schema unchanged); golden outputs updated. | Pass |
| III. Determinism | A worker's messages and output reach the background process as they reach a program. The background is not replayed (spec 070 R10), so nothing new is recorded. | Pass |
| IV. Test-first | `serve_workers_steps/background_workers` failed with R0007 before the change. | Pass |
| V. Minimal surface | Reference unchanged (the std docs say where workers may start). | Pass |
| VI. Backend services | Write: a dispatcher beside the requests is the pattern a relay, a mailer or a job runner needs, without coordinating through a database. Operate: nothing is left running at a stop. | Pass |
| C rules | Two small functions in `serve_workers.c`, a check and a reset in `workers.c`; no new system call. | Pass |

## Complexity Tracking

None. Rejected alternative: an inward channel from request workers to the background process (the
reverse of `sse.publish`): more API, and workers in the background already let it wait on its own work
without polling for it.
