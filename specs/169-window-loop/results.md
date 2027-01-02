# Results

Measured 2027-01-01 on a 13th Gen Core i7-1355U, x86-64 build, against a private Xvfb at 480 by 720, 60 frames a second, scale 1. Share of one core
in the vo process, three runs of 6 seconds:

| Program | Before | After |
|---|---|---|
| Shows a still canvas, draws nothing | 4.0 to 4.5% | 1.5 to 1.7% |
| voblast, nobody playing (it still draws every frame) | 7.5% | 3.5 to 4.5% |
| The same still program with a canvas of 8 by 8 | not measured | 0.0% |

- **SC-001 is nearly met**: 37% of what it was, not 33%. What is left is reading the canvas, 2.7 MB a frame, to see that it is the same. The first version
  wrote its copy in every frame (2.0 to 2.5%); now a still picture is only read, and the loop is vectorized.
- **SC-002**: 18.1% of a core (at most 25%) and 100% of the shows within 2 ms.
- **Story 1.4**: in a copy of voblast, with its loop taking a `Window`, the test of a record move and `close_asked` in one frame fails with the old bug and
  passes without it.
- `tests/window.py`: 155 checks. New: `frames/still-*` and `xvfb/uncovered`, where a second window covers the first and goes away. Without the handling of
  `Expose`, `xvfb/uncovered` fails.
- `tests/cases/library/window_scripted`, `window_err_script`, `window_err_width`, `window_err_alpha`.
- With the sanitizers: the `frames` group, and 2,000 runs against a broken server with 0 findings. `make gc-check` was not run.
