# Implementation Plan: std.window

**Branch**: `167-window` | **Date**: 2027-01-01 | **Spec**: [spec.md](spec.md)

## Summary

A new module, `std.window`, over two std-only intrinsics. `__canvas` draws into a `list[int]` in C and has no effect. `__window` speaks X11 over a
Unix socket and has the new effect `window`. Nothing is linked and no system call is added. The decisions and measurements are in
[research.md](research.md) (R1–R13).

## Technical Context

- **Language**: C11, freestanding, for the runtime; vo for `std/window.vo`; Python 3 for tests and the font tool (dev only).
- **Dependencies**: one vendored font file, `6x10.bdf` from X.Org (public domain, R9). The PNG and JPEG code is std.image's.
- **Testing**: golden cases, `tests/window.py` with its own X server, `tests/window_speed.py`, `make gc-check`, the instrumented build.
- **Platforms**: Linux x86-64, ARM64, RISC-V 64, with an X server that has 24-bit color. XWayland counts.
- **Performance**: SC-002 and SC-003. The prototype uses 19% of a core where 25% is allowed (R3).
- **Constraints**: no libc; the reference is at 15,200 of 15,200 tokens; one window per program.
- **Size**, estimated: `src/canvas.c` 350 lines, `src/window.c` 650, `std/window.vo` 350 (mostly doc comments), `tests/window.py` 600.
- **Unknowns**: none that block. Two are measured late: speed through vo, and behaviour under XWayland.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One call per frame, so pacing and events cannot be forgotten. Keys are cases the checker knows. `is_down` refuses a key that can never come. | Pass |
| II. Feedback | No new codes: R0012, R0007, E0511, R0006, R0009. Typed errors. A changed frame is an ordinary replay difference (R8). | Pass |
| III. Determinism | Integer drawing, compared with a plain vo version on three platforms. What comes from outside is under the effect and recorded. | Pass |
| IV. Test-first | Each story's cases land first and fail with an unknown module. The X server in `tests/window.py` lands before `src/window.c`. | Pass |
| V. Minimal surface | 15 functions, 6 types, 1 effect. No shared memory, no second protocol, no sound. The two reference rows are paid for by cuts. | Pass, if the cuts are found (risk 1) |
| VI. Backend services | It serves no network service. Version 1.10.0 excepts this module by name. It has no widgets, layout or pages. | Pass by the exception |
| C rules | Sizes are checked before use, in C as well as in vo. Everything from the server is checked ([x11.md](contracts/x11.md)) and fuzzed. | Pass |
| Vendoring | Pinned release, checksum and license in `VENDOR.md`, file unmodified. | Pass |
| Security | `docs/security.md` S3 and A1–A4 gain the X server: what is read to connect, and that its answers are not trusted. | Pass |

Checked again after the design: no change. No violation needs the Complexity Tracking table.

## Project Structure

```text
specs/167-window/    spec.md plan.md research.md data-model.md quickstart.md contracts/ prototype/
src/canvas.c         drawing, the checksum, to and from std.image                   (new)
src/window.c         X11: connect, open, show, keys, record and replay              (new)
src/window_font.c    the font's table, made by tools/window_font.py                 (new)
std/window.vo        types, wrappers, doc comments                                  (new)
third_party/misc-fixed/  6x10.bdf, VENDOR.md                                        (new)
src/image.c          decode to pixels; encode from pixels
src/vo.h, check_expr.c, check_effects.c, check_func.c, effects.c, rt_call.c    the two builtins and the effect
src/replay.c         the event kind `window`
src/task.c, workers.c, serve_workers.c, tls_front.c    window_forget()
tests/cases/library/window_*, tests/cases/effects/window_*    golden cases         (new)
tests/window.py, tests/window_speed.py                                             (new)
docs/reference.md, errors.md, security.md, roadmap.md; site/; editors/; CHANGELOG.md; Makefile
```

**Structure Decision**: drawing and the window are separate C files, because drawing has no effect and is useful and testable without the other.

## Order of work

Each step leaves the suite passing.

1. **Canvas** (story 1): the font, `__canvas`, `picture`, `to_png`, and the comparison with plain vo. Usable on its own.
2. **The effect**: `window` in every place of R2. Recordings that hold std's fingerprint change here.
3. **Window** (story 2): the test server, connect, open, `show`, the pace. Then the Xvfb group.
4. **Keys and mouse** (story 3).
5. **Record and replay** (story 4).
6. **Hardening**: the fuzzer, child processes, speed, `make gc-check`, ARM64 and RISC-V.
7. **Documents**: reference with its cuts, security, the site's guide with a small game, changelog. Then SC-007 by hand, with the user.

## Spec amendments

Made in `spec.md` with this plan:

1. **FR-005**: `draw_line` takes coordinates within ±1,000,000 (R11). The other functions still take any `int`.
2. **FR-013**: when 1,024 events wait, the **newest** presses are dropped, each with its release. Dropping the oldest would have left releases
   without a press.
3. **FR-012**: `is_down` is R0012 for a key that never comes, such as `char("A")`. It would otherwise be false forever, without a word.
4. **Edge case added**: a request worker of a server is refused too.

## Risks

1. **The reference budget.** The two rows and the word in the canonical order need about 40 tokens (estimated) of cuts. Under Principle V the
   feature does not ship without them. Step 7 finds them, but the candidates should be named before step 3.
2. **Speed through vo.** 200 `draw` calls a frame go through the VM with a record each. It is measured at the end of step 3. If SC-002 is missed,
   the order of remedies is: a faster opaque path, then MIT-SHM.
3. **Window managers.** Xvfb has none. Focus, closing and resizing are only tested with made-up events until SC-007.
4. **Secrets in recordings.** A recording holds the keys pressed in the window. `--record` says what it keeps; the guide must say this too.
