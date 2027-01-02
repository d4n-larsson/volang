# Feature Specification: smooth shapes in std.window, and a fix for a typed anonymous function that works

**Created**: 2027-01-02

**Status**: Implemented (2027-01-02), see [results.md](results.md)

**Input**: points 15, 16 and 17 of the notes from voblast (`docs/vo-notes.md` there).

- **Only upright rectangles and sprites** (15). A spinning square is 25 lines of sines and one `fill_rect` for each row of pixels.
- **No round corners** (17). A block is about 50 calls of `fill_rect`, with a square root for each row and a fainter pixel at its ends.
- **The fix offered for a typed anonymous function does not work** (16). `let at = fn(x: int) => xs[x];` gets `: fn(int) = fn(x)`, without a return type, and
  the next check is E0301. The mistake also gives an error at each use, about `void`.

## Decisions

- **D1. `fill_polygon(c, points, color)` and no angle for `draw`.** The note asks for one of them. A polygon also gives triangles, arrows and thick lines;
  a turned sprite needs a rule for mixing its pixels.
- **D2. A corner is a `Point` of two floats.** What turns slowly jerks when its corners are whole pixels. (0, 0) is the canvas's top left corner, not the
  middle of a pixel, so a polygon from (1, 1) to (3, 3) is `fill_rect(c, 1, 1, 2, 2, color)`.
- **D3. Edges are smooth, and the same on every machine.** Corners are rounded to 1/256 pixel, and the rest is whole numbers. Each row of pixels is cut at four
  heights, and the width covered at each is exact to 1/256 pixel. The color's alpha is scaled by the part covered. There is no option for hard edges.
- **D4. Where a polygon crosses itself, what is inside twice is outside** (even-odd).
- **D5. A radius over half the shorter side is that half.** So `fill_round_rect(c, x, y, d, d, d, color)` is a disc, and there is no `fill_circle`.
- **D6. An anonymous function with written parameter types and no return type gets it from its body**, as one without types does. It is still E0342. Code
  of 0.4 that meant "returns nothing" returns nothing in its body too, so its type is the same.

## Requirements

- **FR-001**: `Point { x: float; y: float; }` and `fill_polygon(c: Canvas, points: list[Point], color: int)`. Fewer than 3 points draw nothing. R0012 for
  more than 1000 points, or a coordinate that is not within 1000000 of 0 (so also for nan).
- **FR-002**: `fill_round_rect(c, x, y, width, height, radius, color)`: as `fill_rect` at any x, y, width and height; radius is 0 to 4096 (R0012), and 0 is
  exactly `fill_rect`.
- **FR-003**: no pixel is blended twice, so a color with alpha has no seams inside a shape.
- **FR-004**: for D6's mistake there is one error, and its fix gives a program that checks.

## Success criteria

- **SC-001**: both equal a version in plain vo of the rule in D3, pixel for pixel, on 1,000 generated inputs each.
- **SC-002**: 64 blocks of 50 by 50 pixels with round corners take less time than with voblast's rows of `fill_rect`.
