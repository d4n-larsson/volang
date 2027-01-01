# Research: std.window

Measured 2027-01-01 on a 13th Gen Core i7-1355U against a private Xvfb (`prototype/perf.c`, `prototype/ev.py`). The prototype is C with libc,
built with `gcc -O2`. It does the same work as the planned code, but it is not that code.

## R1: Two intrinsics, `__canvas` without effects and `__window` with the effect

- **Decision**: `__canvas(op, c, job)` draws, and `__window(op, a, b)` handles the window. Both are std-only and typed loosely, like `__matrix`.
  `builtin_effects` gives `__window` the bit `EF_WINDOW` and `__canvas` none.
- **Why two**: a builtin has one effect. With one intrinsic, drawing would need `window`, or the window would need no effect.
- **Arguments**: a builtin takes three words, and `draw_part` has eight arguments. The wrapper packs them in a private record (`Box`, `Blit`,
  `Line`, `Words`), and C reads the fields by position, as it reads a `Matrix`.
- **Remembered calls (spec 140) are safe**: a function that calls a builtin outside `repeated[]` (`src/rt_call.c`) is never remembered. Neither
  intrinsic is added there.

## R2: `EF_WINDOW` is bit 16384

- **Decision**: the 15th effect, after `shared` in the canonical order. `EF_ALL` becomes 32767.
- It fits `builtin_effects`, which is `unsigned short`. One more effect fits after it, and the one after that needs a wider type. A comment says so.
- **Places that list the effects**: `es_names` (`src/effects.c`), E0509's text (`src/check_effects.c`, `docs/errors.md`), the reference (table and
  canonical order), `site/docs/guide/effects.md`, `tests/doc_conformance.py`, the vim syntax and the other grammars that `tests/grammars.py` checks.

## R3: Plain `PutImage` is fast enough

Canvas filled, 200 sprites of 32 × 32 drawn, converted, scaled, sent, and the server's answer awaited:

| Canvas | Scale | Sprites | CPU per frame | Of a core at 60 fps |
|---|---|---|---|---|
| 320 × 180 | 3 | half transparent | 2.3 ms | 14% |
| 640 × 360 | 2 | opaque | 1.5 ms | 9% |
| 640 × 360 | 2 | half transparent | 2.7 ms | 16% |
| 640 × 360 | 2 | half transparent, paced at 60 fps | 3.2 ms | 19% |
| 1280 × 720 | 1 | half transparent | 4.3 ms | 26% |
| 1920 × 1080 | 1 | half transparent | 7.5 ms | 45% |

- **Decision**: no MIT-SHM and no BIG-REQUESTS. SC-002 (640 × 360, scale 2, at most 25%) is met by the prototype with room for the VM's part.
- **Not measured**: the same through vo, and the X server's own processor time.
- **Strips**: the server allows requests of 65,535 words, so 1280 pixels of width gives 51 rows a request. One strip is converted, scaled and sent
  at a time from a fixed buffer of 256 KiB, so memory does not grow with the window.

## R4: One frame on its way

- **Decision**: a `GetInputFocus` request follows each frame. The next `show` first waits for its answer.
- **Why**: without an answer to wait for, a slow server would collect frames and the game would lag more and more behind the keys.
- The socket is non-blocking. The loop polls for reading and writing together, so a server that sends while it is being sent to never deadlocks.

## R5: Order inside `show`, and the pace

1. Wait for the previous frame's answer (R4), reading events.
2. Send this canvas.
3. Wait with `ppoll` until the next frame time, reading events.
4. Read what has arrived by now, without waiting, and return the events (SC-004).

- The frame times are `start + k * 1,000,000,000 / fps` in nanoseconds of the monotonic clock. A call that comes late sets a new start, so lost
  frames are not made up for.
- The program's clock is not read. `--clock-ms` does not change the pace, and a game that uses a fixed step per frame needs no `clock`.
- Waiting ends at the `--timeout` deadline (R0009) and at the first stop signal when the program has asked `stop_requested()`, as in `rt_sleep`.
  `out_flush()` runs before the wait, as there.

## R6: Keyboard repeat

- **Measured**: a key held for 1.2 s gives pairs of release and press (32 events) by default. With XKB's `DetectableAutoRepeat` it gives 16
  presses and one release.
- **Decision**: turn it on at open (`QueryExtension`, `UseExtension`, `PerClientFlags`). A press of a key that is already down is dropped.
- **Rejected**: pairing a release with a press of the same time. The two can come in separate reads, and then the program sees a release that
  never happened.
- Without the extension, repeats reach the program as `key_up` and `key_down`. A `ponytail:` comment says so. No server in use lacks it.

## R7: From key to `GameKey`

- **Decision**: `GetKeyboardMapping`, first column: what the key gives without Shift. Keysyms 0x20 to 0x7e and 0xa0 to 0xff are their Unicode
  characters, and 0x01000000 + N is N. Named keys come from a table, and keypad keys are mapped to the keys they stand for. The rest is
  `other(keysym)`.
- **Measured surprise**: after `setxkbmap se` the map read at open was still the US one, and `MappingNotify` came right before the first key. So
  `MappingNotify` reads the map again **before** the next key is translated. That the new map then gives `å` was confirmed
  during the implementation (`tests/window.py --group xvfb`), and with it that XKEYBOARD's own events are needed: without them a layout changed while
  the window is open is never told.
- A release is translated with what its press gave, not with the new map, so a key never sticks.
- Left and right Shift are both `shift`. `key_down` comes with the first of them and `key_up` with the last.
- **Limit**: older keysyms for Greek, Cyrillic and Central European letters are `other`. A table can be added when a game needs it.

## R8: Recording

- **Decision**: one new event kind, `window`. Its name is `open`, or `frame 412, checksum 1a2b3c4d`. Its value is the outcome and the events.
- **Why the checksum is in the name**: replay already compares an event's name with the program's, and reports the first difference as a changed
  program. So FR-016's check needs no new code.
- The checksum is CRC-32 of width, height and the low 32 bits of each pixel. It is computed only while recording or replaying.
- `is_down` and `close_window` are not recorded. The held keys follow from the events, by the same code in both modes.

## R9: The font

- **Decision**: `6x10` from X.Org's `font-misc-misc`, as a BDF file in `third_party/misc-fixed/`. `tools/window_font.py` makes
  `src/window_font.c` from it, as `tools/unicode_width.py` makes the width table.
- **Checked** on the installed copy: it has all of 32–126 and 160–255, and its notice says "Public domain terminal emulator font. Share and enjoy."
  `å` and `Ö` read well. In 5x8 the marks touch the letters. 8x13 leaves only 40 characters on a 320-pixel canvas.
- The release, its checksum and its license text are recorded in `VENDOR.md` when the file is fetched. If the text there differs, the work stops.
- It takes 191 glyphs of 10 bytes, about 2 KiB.

## R10: `picture` and `to_png` reuse `src/image.c`

- `picture` stops after decoding and turning, and fills a `list[int]`. Unlike `fit`, it keeps the color under transparent pixels, or
  `picture(to_png(c))` would not equal `c`.
- `to_png` writes three channels when every pixel is opaque, and four otherwise.
- **Limit**: the encoder works within std.image's 256 MiB. It grows its output by doubling, so a canvas of noise above roughly 2900 × 2900 may not
  fit (computed, not measured). That is R0006, and the doc comment says so.

## R11: Lines

- **Decision**: with `n` the longer side and `m` the shorter, step `k` from 0 to `n` has the minor offset `(2 * k * m + n) / (2 * n)`, rounded
  down. A tie goes away from the start. When both sides are 0 it is one pixel.
- **Why not the usual error loop**: this form gives any step directly, so a line that is mostly outside starts at the edge of the canvas.
- Coordinates are limited to ±1,000,000 (R0012), so the products fit 64 bits. 128-bit division would need the compiler's support library.

## R12: Connecting

- `DISPLAY` as `:N`, `:N.0` or `unix:N` is local. Anything else is `unsupported`.
- From the authority file, an entry with the name `MIT-MAGIC-COOKIE-1`, this display number (or none) and the family Local or Wild is used. An
  entry for this machine's name comes first. The name is read from `/proc/sys/kernel/hostname`, since `uname` is not among vo's system calls.
- **No new system call**: `socket`, `connect`, `ppoll`, `recvfrom`, `sendto`, `openat`, `read` and `close` are all in use today.
- The answer to the connection and each reply at open have 10 seconds together. Then it is `err(other("the display does not answer"))`.
- The screen must have 24-bit TrueColor with the usual masks, 32 bits a pixel, low byte first. A 30-bit desktop is `unsupported`.

## R13: Other processes

- `window_forget()` stands beside `term_forget()` in its four places (`task.c`, `workers.c`, `serve_workers.c`, `tls_front.c`). It closes the
  connection in the child and sets a flag, and every `__window` call there is R0007.
- E0511 for `concurrent_map` tests `EF_INPUT` today (`src/check_func.c`) and gets `EF_WINDOW` beside it, with its own text.
