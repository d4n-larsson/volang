# Implementation Plan: R0009 says when its limit was the default

**Branch**: `093-timeout-hint` | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

## Summary

`src/main.c` remembers whether `--timeout` was given (`opt_timeout_given`); `rt_timeout`
(`src/interp.c`) picks one of three messages: the default under a test (`t_running`), the default
otherwise (`vo run`, `vo replay`), or the chosen limit (today's message). R0009's catalog entry gains
the defaults. Built executables have no limit, so they never reach it.

**Testing the default** (spec Assumption): no test-only way to lower it exists, and adding a hidden
knob would be surface for tests; two golden cases wait out the real 10 s (`run/timeout_default`,
`test/timeout_default`). The runner runs cases in parallel, so the suite grows by about 10 s of wall
time.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | The message an agent sees names the cause and both fixes. | Pass |
| II. Machine-readable feedback | Same code, exit status and fields; only the message text, when the limit was the default. | Pass |
| III. Determinism | The message depends on the command line only. | Pass |
| IV. Test-first | The two cases first, failing (today's message). | Pass |
| V. Minimal surface | No new option, field or knob; no reference change. | Pass |
| VI. Backend services | Operate: a long-running integration started with `vo run` says why it stopped and how to keep it running. | Pass |

## Project Structure

`src/main.c`, `src/interp.c`, `src/vo.h`, `docs/errors.md` (R0009), `tests/cases/run/timeout_default.*`,
`tests/cases/test/timeout_default.*`, CHANGELOG.

## Complexity Tracking

None.
