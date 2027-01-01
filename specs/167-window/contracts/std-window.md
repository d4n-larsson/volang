# Contract: std.window

Signatures are in the [spec](../spec.md#the-module). This adds the rules that the doc comments must state.

## Canvas (no effect)

| Function | Rule | R0012 when |
|---|---|---|
| `new_canvas(width, height)` | every pixel `0xFF000000` | a side outside 1 to 4096 |
| `picture(b)` | PNG or JPEG, upright. Errors begin `unsupported_media:`, `bad_image:` or `image_too_large:` (a side over 4096 too) | – |
| `to_png(c)` | the same bytes on every platform. R0006 when a very large picture of noise does not fit in 256 MiB | invalid canvas |
| `rgb(r, g, b)` | `0xFF000000 + r * 65536 + g * 256 + b` | a value outside 0 to 255 |
| `fill(c, color)` | writes `color` to every pixel, its alpha too | invalid canvas |
| `fill_rect(...)` | blends. A width or height of 0 or less draws nothing | invalid canvas |
| `draw_line(...)` | blends each pixel once, both ends included (research R11) | invalid canvas, a coordinate outside ±1,000,000 |
| `draw(c, sprite, x, y)` | blends the sprite with its top left corner at x, y | either canvas invalid |
| `draw_part(...)` | as `draw`, for a rectangle of the sheet. The part outside the sheet draws nothing | either canvas invalid |
| `draw_text(...)` | cells of 6 × 10 pixels times `scale`; `\n` starts a new line; a character outside 32–126 and 160–255 is a box | invalid canvas, `scale` outside 1 to 64 |

**Blending** (FR-003): with the source's alpha `a`, each channel becomes `(s * a + d * (255 - a) + 127) / 255` and the alpha 255. Alpha 0 changes
nothing. The canvas under it counts as opaque.

**Any `int`** is allowed as a coordinate except in `draw_line`. What falls outside is not drawn. Functions write into the canvas they are given and
return nothing.

## Window (`uses window`)

**`open_window(title, width, height, scale, fps)`**: `width` and `height` are the canvas's. R0012 when a side is outside 1 to 4096, `scale` outside 1
to 16, `fps` outside 1 to 240, or the title is over 1,000 bytes.

| Error | When |
|---|---|
| `no_display` | `DISPLAY` is unset or empty, nothing listens on its socket, or under `vo test` |
| `refused(reason)` | the server said no; its reason |
| `unsupported(what)` | a display on another machine, a screen without 24-bit color, a window over 32,767 pixels |
| `too_many` | a window is open |
| `other(reason)` | the server does not answer, or its answer makes no sense |

**`show(w, c)`**: R0012 when `c` is invalid or not of the window's size. `err(closed)` when the window is closed or the connection ended. Otherwise
the events since the last call, in order, at the next frame's time.

- One `key_down` per press, one `key_up` per release. Keyboard repeat gives nothing.
- At most one `mouse_moved`, the last position, at its place in the order.
- Positions are in canvas pixels. Over the black border, or dragged outside the window, they are below 0 or past the canvas.
- When focus is lost: `key_up` for every held key, then `focus_lost`.
- `close_asked` leaves the window open. It comes again if the user asks again.

**`is_down(w, key)`**: whether `key` is down after the events of the last `show`. False for a closed window. R0012 for a key that never comes:
`char` with other than one character, with a space, or with a capital letter (`char("A")`; the key is `char("a")`).

**`close_window(w)`**: harmless to repeat. Another window can be opened after it.

**Refused** in a `concurrent_map` task (E0511), a worker and a server's request worker (R0007).
