# Quickstart: checking std.window

Needs: `make`, Python 3. For the last two parts also Xvfb and a desktop.

| What | Command | Expected |
|---|---|---|
| Drawing (story 1) | `tests/run.sh` on the `library/window_*` cases | pass, with no display |
| Window, keys, record (stories 2–4) | `python3 tests/window.py` | every group passes against its own X server |
| A real server | `python3 tests/window.py --group xvfb` | the screen read back equals the canvas, scaled. Skipped with a note without Xvfb |
| A broken server (SC-006) | `python3 tests/window.py --group fuzz --count 10000` with the instrumented build | no crash, hang or report |
| Speed (SC-002, SC-003) | `python3 tests/window_speed.py` | at most 25% of a core; 99% of frames within 2 ms |
| Collector | `make gc-check` | pass |
| Budget | `python3 tests/ref_examples.py` | at most 15,200 tokens |

Run one suite at a time.

## By hand (SC-007)

On an X11 desktop and on a Wayland desktop with XWayland, run the spec's example with `bin/vo run`:

1. The window is 960 × 540 with the title "Square".
2. Hold the right arrow: the square moves evenly, without the pause that keyboard repeat has. Release: it stops at once.
3. Hold the arrow and switch to another window: the square stops.
4. Make the window larger: the picture grows in whole steps with black around it.
5. Close the window: the program ends with status 0.
6. Run it again and press Ctrl-C in the terminal: the window is gone.

## Record and replay

`bin/vo run --record r.jsonl game.vo`, then `env -u DISPLAY bin/vo replay r.jsonl`: the same output and status, no window. Change the square's
color and replay again: the report names frame 1.
