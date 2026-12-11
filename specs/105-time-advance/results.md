# Results: time.advance

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-11

Builtin 140, `__advance` (effect `clock`), calls `rt_advance` (`src/rt_effects.c`): R0007 for a negative
duration or a real clock outside a replay, else `rt_sleep`. `std/time.vo` `advance` wraps it, after
`sleep`, with a documented example.

| Criterion | Result |
|---|---|
| Tests | `time/advance`, `time/advance_real`; `--clock-ms 1000` runs `advance` without error. |
| Reference | unchanged (`vo doc` lists it). |

Also changed: the fingerprint in `replay/expiring`'s recording (it imports std.time, whose text changed).
