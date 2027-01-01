# Data model: std.window

Public types are in [contracts/std-window.md](contracts/std-window.md).

## In vo (`std/window.vo`, private)

C reads these by position, so their field order is fixed. A comment in each file points at the other.

| Record | Fields |
|---|---|
| `Canvas` (public) | `width`, `height`, `pixels` |
| `Box` | `x`, `y`, `width`, `height`, `color` |
| `Line` | `x0`, `y0`, `x1`, `y1`, `color` |
| `Blit` | `sheet`, `from_x`, `from_y`, `width`, `height`, `x`, `y` |
| `Words` | `text`, `x`, `y`, `scale`, `color` |

A `Canvas` is valid when both sides are 1 to 4096 and `len(pixels) == width * height`. The wrapper checks it with `requires`. C checks it again
before it touches memory, as `src/matrix.c` does.

**Key code** (one `int` between C and vo): a character is its code point. Named keys are 0x200000 and up, F1 to F35 are 0x200100 + n, and
`other(k)` is 0x40000000 + k.

**Event** (three `int`s in the list C returns): a kind, then two values.

| Kind | 1 `key_down` | 2 `key_up` | 3 `mouse_moved` | 4–6 `mouse_down` | 7–9 `mouse_up` | 10 `wheel` | 11 `focus_lost` | 12 `close_asked` |
|---|---|---|---|---|---|---|---|---|
| Values | key code | key code | x, y | x, y (left, middle, right) | x, y | steps | – | – |

## In C (`src/window.c`)

One static `Win`, since a program has at most one window:

- `id` (0: none is open; counts up, so an old handle is `closed`), `fd`, `fps`, canvas size;
- from the server: id base, window, graphics context, atoms, request limit, XKB's opcode;
- the window's current size, and from it the scale and the offset;
- `held[256]`: per keycode the key code its press gave, 0 when up. In replay the keycodes are unknown, so the codes fill free places;
- the frame number, the start of the pace, whether an answer is awaited;
- an input buffer of 1 MiB, the longest message accepted (the memory is used only as far as it is touched), and a strip buffer of 256 KiB, mapped
  at open and unmapped at close.

**States**: none → open → closed.

| From | On | To |
|---|---|---|
| none or closed | `open_window` succeeds | open |
| none or closed | `open_window` fails | unchanged, nothing left open |
| open | `open_window` | open, `err(too_many)` |
| open | `close_window`, the connection ends, `DestroyNotify`, a broken message | closed |
| any | the process is forked | the child is refused (R0007) |

**Event list**: at most 1,024 per `show`. When it is full, further presses, clicks and wheel steps are dropped together with the release that
belongs to them. Releases of keys reported as down always fit: there is room for 256 more.
