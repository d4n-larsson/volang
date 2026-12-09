# Results: Terminal input (keys and window size)

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

`std.terminal` (new): `key_mode()`, `line_mode()`, `size()`, `receive_key_or_first(ws, wait)` with `Key`,
`Size` and `KeyOrArrival[Out]`. The runtime is `src/terminal.c` (about 280 lines: settings, handlers,
size, recording), key boundaries beside the input buffer in `src/rt_io.c`, spec 081's wait taking a keys
flag and the SIGWINCH signalfd in `src/workers.c`, and five operations of the existing `__worker`
builtin (9 to 13), so no new builtin.

## Measured

| Criterion | Result |
|---|---|
| SC-001 keys | `tests/terminal.py` `keys`: each of 20 keys (text, Enter, Tab, Backspace, arrows, Home, End, pages, Insert, Delete, F1, F12, Ctrl-A, Ctrl-S, `é`, Escape) typed 100 times arrives as itself; Escape alone within 50 ms (the partial-key timer is 25 ms); nothing echoed; text typed before key mode arrives as keys. Piped, every row of the Key table plus Alt+x, Ctrl+Up, an invalid byte and a final Escape (`keys_piped`). |
| SC-002 with a worker | ticks every 100 ms, keys at 250 and 550 ms: in order, each key within 20 ms (x86-64; order only under qemu). |
| SC-003 restoring | 50 runs each of return, `exit`, runtime error, `--timeout`, Ctrl-C, Ctrl-C during a 60 s sleep, SIGTERM, SIGHUP: the pty's settings equal those before every time, and the exit status is the one the same program has without key mode. Ctrl-Z: restored while stopped, key mode and `resized` after SIGCONT. A worker killed alone leaves key mode on. |
| SC-004 size | 24 × 80 read; a resize to 40 × 120 gives one `resized` within 50 ms and the new size; three resizes while stopped give one `resized`; with output redirected the size comes from the input's terminal. |
| SC-005 replay | 50 recorded sessions (keys at random times racing a worker every 20 ms, one resize; 49 different outputs) each replay, inside a pty, to their own output and status with the pty's settings untouched. `vo test` in a pty passes and leaves it untouched (FR-017). |
| SC-006 | Reference 15,197 of 15,200 tokens (+23: one library row, no cuts needed); 533 doc examples, 0 failures; the guide page's example checked; `make test` passed (1,619 and 310 golden cases, `terminal.py` 23 checks in 107 s); the new cases and every `terminal.py` group pass on ARM64 and RISC-V under qemu, under the instrumented build (cases, keys, restore) and under GC stress at interval 1. |

## Golden cases

`tests/cases/terminal/`: `keys_piped`, `not_a_terminal`, `keys_then_lines`, `keys_with_workers`,
`key_in_worker` (R0007), `key_mode_in_worker` (R0007), `key_task` (E0511), `key_effect` (E0501),
`size_effect` (E0501), step case `replay/`; `tests/cases/test/terminal_keys`. `tests/terminal.py`, 5
groups, 23 checks. `tests/cases/doc/all*.out` gained the module's line; no other existing case changed.

## Decided while implementing

- **`vo_sigreturn` only on x86-64**: ARM64 and RISC-V kernels return from a handler through the vDSO when
  no restorer is given, and RISC-V's `sigaction` has no restorer field (`SA_HAS_RESTORER`,
  `SA_HAS_FIELD` in the platform headers). Verified under qemu-user, which delivers signals itself; not
  yet on ARM64 or RISC-V hardware.
- **The partial-key timer is 25 ms**, not 50: SC-001 wants Escape alone within 50 ms.
- **Effects of `__worker` operations** (`fx_builtin_worker` in `src/check_effects.c`): 8 to 10, 12 and
  13 need `input`, 11 `console`, as `__fs` already depends on its operation; without it the library's
  own functions were reported as declaring effects they do not need (W0501).
- **Size answers as `result[list[int]]`** from the runtime; `std/terminal.vo` makes the `Size`.

## Fixed on the way

- **Spec 081's wait could let a worker's message pass input that was already there**: with an empty
  buffer it chose a ready worker before reading standard input, so a file's end (or its next bytes)
  could come after arrivals (`workers/line_first` and `terminal/keys_with_workers` failed about once in
  ten runs). The wait now checks standard input once without waiting before it looks at the workers.
- **The replay mismatch tables** (`d_table`, `n_table` in `src/replay.c`) had no words for event kinds 42
  to 45, so a mismatch on one read past the end; filled, with `_Static_assert`s that every kind has its
  words.
- A rooting bug of this change (an `err` result unrooted across the recording's allocation) found by GC
  stress at interval 1, fixed before commit.

## Not done

- `make gate` (T042): to be run when the user asks.
