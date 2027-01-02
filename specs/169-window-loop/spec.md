# Feature Specification: std.window, a game loop that can be tested and a still picture that costs little

**Created**: 2027-01-01

**Status**: Implemented (2027-01-01), SC-001 nearly met, see [results.md](results.md)

**Input**: points 2, 5, 9 and 10 of the notes from voblast, the first game built on spec 167 (`docs/vo-notes.md` there). They are done before
`std.window` is in a release, while its records can still change.

- **The loop around the window cannot be tested.** `open_window` always gives `no_display` under `vo test`. In voblast the one bug that reached
  the player was there: closing the window in the same frame as a record move lost the best score. All 20 requirements were `proven`.
- **A game that stands still costs as much as one that moves.** The same picture is sent 60 times a second. voblast waits for the player most of
  the time and uses 7.5% of a core.
- **No text width and no alpha.** Each program writes `len(chars(text)) * 6 * scale` and `alpha * 0x1000000 + tone` itself.

## Decisions

- **D1. `scripted_window(frames)` is a `Window`**, as `scripted_socket` is a `Socket`. Each `show` gives the next list of events; when there are no
  more, the window is closed. The loop is then a function that takes a `Window`, and the test needs nothing else. Without an end of its own, a
  loop that misses `close_asked` would run into the test's time limit; now it gets `closed`.
- **D2. `Window` gets no effect parameter.** `Socket[uses E]` has one since a socket can come from `net` or `serve`. A window has one source, and every
  signature in a game would be longer. So a test of the loop says `uses window`, which under `vo test` can open nothing.
- **D3. A script holds only what a real window could send.** A key that never comes (`char("A")`) is R0012, as in `is_down`. Otherwise a test would pass
  for a key that no player can press.
- **D4. `show` does not send a canvas equal to the last one sent.** The program does nothing for it, and the pace, the events and the recording are as
  before. It compares with a copy, not with a checksum: two pictures with one checksum would leave the wrong one on the screen.
- **D5. The window asks for `Expose`.** Until now an uncovered window was mended by the next frame, which always came. With D4 it is not, so what
  the server lost must be told. After an `Expose` or a resize the next `show` sends the canvas, changed or not.
- **D6. No `wait(w, ms)`.** D4 takes away most of the cost, and D2 of spec 167 holds: one call per frame.

## The module

```
scripted_window(frames: list[list[WindowEvent]]) -> Window     # for tests
text_width(text: str, scale: int) -> int                       # of the widest line, as draw_text draws it
with_alpha(color: int, alpha: int) -> int                      # 0 clear to 255 opaque
```

`Window` gets the fields `script` and `held`, which are not for the program to use.

## User Scenarios & Testing

### User Story 1 - Test the loop (Priority: P1)

1. **Given** `scripted_window([[a], [b, c]])`, **When** `show` is called three times, **Then** it gives `ok([a])`, `ok([b, c])` and `err(closed)`, at once.
2. **Given** a `key_down` in a frame, **When** that `show` has returned, **Then** `is_down` is true until the `show` that gives its `key_up` or `focus_lost`.
3. **Given** `close_window` before the script's end, **When** `show` is called, **Then** it is `err(closed)`, and `is_down` is false.
4. **Given** voblast's loop as it was before its fix, **When** a test scripts a record move and `close_asked` in one frame, **Then** the test fails.

### User Story 2 - A still picture (Priority: P1)

1. **Given** a canvas that does not change, **When** `show` is called 60 times, **Then** one frame is sent, and the 60 calls take a second.
2. **Given** one changed pixel, **When** `show` is called, **Then** the frame is sent.
3. **Given** a still canvas, **When** the window is uncovered or resized, **Then** the next `show` sends it.
4. **Given** a recorded session with a still picture, **When** it is replayed, **Then** it is the same, with a checksum for every frame.

### Edge Cases

- **A scripted window in a program that runs**: the same. It opens no display and is no window of D7 in spec 167, so a real one can be open too.
- **A script changed after the call**: the window keeps what it was given (the outer list).
- **A canvas of another size in each `show`** of a scripted window: not noticed. It has no size.
- **`text_width("", 1)`** is 0. A character that the font lacks is as wide as the others.

## Requirements

- **FR-001**: `scripted_window`, `show`, `is_down` and `close_window` on it behave as in story 1. `show` does not wait.
- **FR-002**: a script with a key that never comes is R0012 at `scripted_window`.
- **FR-003**: `text_width` is the largest number of characters in a line, times 6 times `scale` (1 to 64, R0012).
- **FR-004**: `with_alpha` replaces the alpha of a color, whatever its bits over the low 32. `alpha` outside 0 to 255 is R0012.
- **FR-005**: `show` sends nothing when the canvas is equal to the last one sent and no `Expose` or new size has come since. Otherwise it sends as before.
- **FR-006**: recordings have the same format, and those of spec 167 replay.
- **FR-007**: the reference stays within its 15,200 tokens, and the guide shows a test of a loop.

## Success Criteria

- **SC-001**: a program that only shows a still canvas of 480 by 720 (voblast's) uses at most a third of the processor time it used before.
- **SC-002**: SC-002 and SC-003 of spec 167 still hold for a picture that changes in every frame.

## Not in this spec

- **Sending only the changed part.** It would help a game where little moves. It waits for a game that needs it.
- **What a scripted window was shown.** The drawing is a pure function and is tested as one.
- **`rgba`.** `with_alpha(rgb(r, g, b), a)` says it.
