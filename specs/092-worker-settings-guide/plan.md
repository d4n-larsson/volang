# Implementation Plan: A worker that follows changing settings (guide)

**Branch**: `092-worker-settings-guide` | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

## Summary

One section in `site/docs/guide/workers.md`, before "Input and workers together": the pattern (tell
each new value; drain with `Wait.at_most(0)` between rounds; keep the latest in a record), an example,
and three notes (the delay bound, `timed_out` as the only error, restarting instead).

**Determinism of the example** (SC-001): the program sends three settings and then `done`; the worker
drains until it has seen `done` and reports the last settings. Messages arrive in the order sent, so
the output is the same whatever the timing; `tests/site_examples.py` runs it.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I–III | No language, toolchain or library change. | Pass |
| IV | The example is run by `tests/site_examples.py` with its output compared. | Pass |
| V | No reference change. | Pass |
| VI | Operate: a long-running integration follows renewed credentials without a restart. | Pass |

## Project Structure

`site/docs/guide/workers.md` only (and the feedback status).

## Complexity Tracking

None.
