# Feature Specification: std.window, a window, a canvas and keys for 2D games on X11

**Created**: 2027-01-01

**Status**: Implemented (2027-01-01) except the Wayland half of SC-007, see [results.md](results.md)

**Input**: the user asked whether vo can do graphics without libc, for games, and then for this spec. X11 is a byte protocol over a Unix
socket, so the runtime can speak it with the system calls it has. It also runs on Wayland desktops that have XWayland. OpenGL and Vulkan
are out: their drivers are shared libraries that need libc.

What a vo program lacks today:
- **A way to the X server.** `std.tcp` is IPv4 only, and X servers normally do not listen on TCP. A package cannot add this.
- **Pixels it can change.** `bytes` is immutable, and no library function gives the pixels of a PNG.
- **Held keys.** `std.terminal` gives key presses. A terminal does not tell when a key is released, so "move while the arrow is down" cannot
  be written.

## Decisions

- **D0. It enters the core, as the one exception to Principle VI** (decided with the user, 2027-01-01; constitution 1.10.0). The
  principle otherwise keeps graphical windows out. The alternative was Unix sockets in `std.tcp` and the window as a package in vo. It would
  have needed no exception, but each pixel drawn in vo is slow, and PNG sprites and tests that compare pixels would have been lost.
- **D1. Drawing is pure and the window is the effect.** A `Canvas` is a plain record with a `list[int]` of pixels, as `Matrix` is over
  `list[float]`. C draws into the list in place, and vo code can read and set any pixel. So a game's drawing runs and is tested without a display.
- **D2. One call per frame: `show`.** It puts the canvas in the window, waits for the next frame's time and returns what happened since the
  last call. With separate calls for showing, waiting and reading events, a program could forget one, and would then freeze or use a whole core.
- **D3. Software drawing, sent with `PutImage`.** No X extension is required. Shared memory (MIT-SHM) would save copies. It is added only if
  SC-002 is missed.
- **D4. The canvas keeps its size, and the window scales it** by the largest whole number that fits, centered on black. Games with small
  canvases stay sharp, and the game never handles a resize.
- **D5. A new effect, `window`, without scopes.** Under `console` or `net` a reviewer would not see that a program opens a window and reads
  keys from it. The effect also covers what the runtime reads to connect: `DISPLAY`, `XAUTHORITY`, `HOME` and the authority file. The program
  never sees those values.
- **D6. Keys are a variant, not text.** `"Left"` for `"left"` would compile and never match. `terminal.Key` has no Shift and no space case, and
  it describes what terminals send, so this module has its own `GameKey`.
- **D7. One window per program**, in the program's own process.
- **D8. Integer arithmetic only in drawing**, so the same calls give the same pixels on every platform.

## The module

Names are checked against the other std modules (`tests/std_names.py`). A color is an `int`, `0xAARRGGBB`; only its low 32 bits are used.

```
export record Canvas { width: int; height: int; pixels: list[int]; }   # (x, y) is pixels[y * width + x]

new_canvas(width: int, height: int) -> Canvas                  # opaque black
picture(b: bytes) -> result[Canvas]                            # a PNG or a JPEG, e.g. from embed
to_png(c: Canvas) -> bytes
rgb(r: int, g: int, b: int) -> int                             # opaque
fill(c: Canvas, color: int)
fill_rect(c: Canvas, x: int, y: int, width: int, height: int, color: int)
draw_line(c: Canvas, x0: int, y0: int, x1: int, y1: int, color: int)
draw(c: Canvas, sprite: Canvas, x: int, y: int)
draw_part(c: Canvas, sheet: Canvas, from_x: int, from_y: int, width: int, height: int, x: int, y: int)
draw_text(c: Canvas, text: str, x: int, y: int, scale: int, color: int)

export record Window { id: int; }

open_window(title: str, width: int, height: int, scale: int, fps: int) -> result[Window, WindowError] uses window
show(w: Window, c: Canvas) -> result[list[WindowEvent], WindowError] uses window
is_down(w: Window, key: GameKey) -> bool uses window
close_window(w: Window) uses window
window_error_text(e: WindowError) -> str

export record Spot { x: int; y: int; }                         # on the canvas
export record Click { button: MouseButton; x: int; y: int; }

export variant WindowEvent {
    key_down(GameKey);  key_up(GameKey);
    mouse_moved(Spot);                                         # its last place
    mouse_down(Click);  mouse_up(Click);
    wheel(int);                                                # steps, up is positive
    focus_lost;
    close_asked;                                               # the user closed the window; the program decides
}
export variant GameKey { char(str); space; enter; escape; tab; backspace; left; right; up; down; shift; ctrl; alt; f(int); other(int); }
export variant MouseButton { left; middle; right; }
export variant WindowError { no_display; refused(str); unsupported(str); closed; too_many; other(str); }
```

A whole game loop:

```
import std.window;

fn main() -> result[void] uses window {
    return map_err(play(), window.window_error_text);
}

fn play() -> result[void, window.WindowError] uses window {
    let w = try window.open_window("Square", 320, 180, 3, 60);
    let c = window.new_canvas(320, 180);
    var x = 0;
    while true {
        for e in try window.show(w, c) {
            if e == window.WindowEvent.close_asked {
                window.close_window(w);
                return ok();
            }
        }
        if window.is_down(w, window.GameKey.right) {
            set x = x + 2;
        }
        window.fill(c, window.rgb(20, 20, 40));
        window.fill_rect(c, x, 80, 16, 16, window.rgb(255, 200, 0));
    }
}
```

The example was checked and run against a stub of the module. The first version gave the mouse's cases several values each, which a vo variant cannot
have; `Spot` and `Click` replaced them during the implementation.

## User Scenarios & Testing

### User Story 1 - Draw and test without a display (Priority: P1)

An agent writes the drawing of a game, looks at it as a PNG and tests its pixels, on a machine without a screen.

**Why this priority**: an agent cannot see a window. This is its only feedback on what it drew, and it is useful without the other stories.

**Independent Test**: golden cases under `tests/cases/library/window_*`, with no X server.

**Acceptance Scenarios**:

1. **Given** a canvas, **When** each drawing function is called with fixed arguments, **Then** the pixels equal those of a plain vo
   implementation of the same rule, on every platform.
2. **Given** a shape or sprite partly or wholly outside the canvas, **When** it is drawn, **Then** the part inside is drawn and nothing fails.
3. **Given** a PNG with transparency, **When** `picture` reads it and `draw` draws it, **Then** transparent pixels leave the canvas as it was.
4. **Given** a canvas, **When** `to_png` writes it and `picture` reads it back, **Then** the pixels are equal.
5. **Given** text with `å`, `ä` and `ö`, **When** it is drawn, **Then** each has its own glyph. A character the font lacks is drawn as a box.

### User Story 2 - A window that shows frames (Priority: P1)

A developer opens a window and sees the canvas change at a steady rate.

**Independent Test**: `tests/window.py` runs a small X server of its own, written in Python, which checks the requests it gets. A second run
against Xvfb reads the screen back where Xvfb is installed.

**Acceptance Scenarios**:

1. **Given** a display, **When** the window opens at scale 3 with a canvas of 320 × 180, **Then** it is 960 × 540 and has the title given.
2. **Given** an open window, **When** `show` is called in a loop at 60 fps, **Then** it returns about 60 times a second, and the waiting uses
   almost no processor time.
3. **Given** a frame that took too long, **When** `show` is called, **Then** it returns at once, and the lost frames are not made up for.
4. **Given** the user resizes or uncovers the window, **When** `show` is next called, **Then** the whole window is right again, as D4 says.
5. **Given** no `DISPLAY`, a server that refuses the connection, or a screen without 24-bit color, **When** the window is opened, **Then** the
   program gets `no_display`, `refused` or `unsupported`, and nothing hangs.

### User Story 3 - Keys and mouse (Priority: P1)

A player holds an arrow to move, presses space to jump and points with the mouse.

**Independent Test**: the Python X server sends key, button and motion events.

**Acceptance Scenarios**:

1. **Given** a key held for 2 seconds, **When** the keyboard repeats it, **Then** the program gets one `key_down` and, at the end, one `key_up`.
2. **Given** a key pressed and released between two frames, **When** `show` returns, **Then** both events are in the list, in order.
3. **Given** a held key, **When** the window loses focus, **Then** the program gets `key_up` for it and then `focus_lost`, so nothing sticks.
4. **Given** a Swedish keyboard, **When** `å` is pressed, **Then** the key is `char("å")`. With Shift held the key is the same.
5. **Given** a scaled window, **When** the mouse moves, **Then** positions are in canvas pixels. Several moves between two frames give the last one.
6. **Given** the user closes the window, **When** `show` returns, **Then** the list has `close_asked` and the window is still open.

### User Story 4 - Record and replay a game (Priority: P2)

A player hits a bug, and the agent replays that session on a machine without a display.

**Independent Test**: a session recorded against the Python X server is replayed with no server.

**Acceptance Scenarios**:

1. **Given** `vo run --record`, **When** the recording is replayed, **Then** the program gets the same events in the same frames, no window
   opens, and the output and exit status are the same.
2. **Given** a changed program, **When** a replayed frame has other pixels than the recorded one, **Then** the replay names the first such frame.

### Edge Cases

- **The X server goes away, or the window is destroyed from outside**: `show` gives `err(closed)`, as it does after `close_window`.
  A second `close_window` does nothing.
- **A canvas of another size than the window was opened with**: R0012 at `show`.
- **A canvas whose fields disagree** (`len(pixels) != width * height`): R0012 at every function that takes it.
- **A sprite drawn onto itself**: as if it had been copied first.
- **A window smaller than the canvas** (a tiling window manager): the middle of the canvas is shown at scale 1.
- **A minimized or hidden window**: `show` keeps its pace.
- **An X server that reads slowly**: at most one frame is on its way. `show` waits for the server, and events are still read.
- **A hostile or broken X server**: wrong lengths, cut replies and endless data give an `err`, never a crash or unbounded memory.
- **`DISPLAY` on another machine or through SSH** (`host:0`, `localhost:10.0`): `unsupported`, since those use TCP.
- **`vo test`**: `open_window` always gives `err(no_display)`, so tests give the same result everywhere.
- **A worker, a server's request worker or a `concurrent_map` task**: every function with the effect is refused (R0007, E0511). Child processes do not inherit the connection.
- **The program ends in any way**: the connection closes, and the server removes the window.

## Requirements

**Canvas**

- **FR-001**: a canvas or picture has sides of 1 to 4096. Outside that, `new_canvas` is R0012 and `picture` is an err with std.image's kinds.
- **FR-002**: `picture` uses the decoder and the limits of `std.image`. It turns the picture upright and keeps PNG transparency.
- **FR-003**: a source pixel with alpha `a` over a canvas pixel gives, for each channel, `(s * a + d * (255 - a) + 127) / 255` in integers, and
  alpha 255. A source pixel with alpha 0 changes nothing. `fill` alone writes its color as it is, so a transparent canvas can be made.
- **FR-004**: `draw_line` is Bresenham's line with both ends included. The plan states its rule for ties.
- **FR-005**: coordinates are any `int`, except in `draw_line`, where they are within ±1,000,000 (R0012). Clipping never overflows, and the work is in proportion to the pixels inside the canvas.
- **FR-006**: the font is one bitmap font in the binary, covering printable ASCII and Latin-1. Its license meets the constitution's vendoring rules.
- **FR-007**: drawing needs no effect, charges the `--timeout` work budget by pixels, and allocates nothing that grows with the canvas, except in
  `new_canvas`, `picture`, `to_png` and a sprite drawn onto itself.

**Window**

- **FR-008**: the runtime connects to `/tmp/.X11-unix/X<N>` for a local `DISPLAY`, with the MIT-MAGIC-COOKIE-1 of the authority file when it has one.
- **FR-009**: `scale` is 1 to 16 and `fps` is 1 to 240, R0012 otherwise. A window over the protocol's size limit is `unsupported`.
- **FR-010**: a frame larger than the server's request limit is sent in strips.
- **FR-011**: a program without `--timeout` runs until it ends itself. Ctrl-C and SIGTERM end it as they do today.
- **FR-012**: `is_down` tells the state after the events of the last `show`, so it never disagrees with them. A key that never comes, such as
  `char("A")` (the key is `char("a")`), is R0012.
- **FR-013**: at most 1,024 events wait for a `show`. Beyond that new presses are dropped together with their
  releases. The release of a press the program got is never dropped.
- **FR-014**: every length and count from the server is checked before use, and no reply may take more than 1 MiB.

**The rest of vo**

- **FR-015**: the effect `window` is in the checker, `vo.effects`, `--vo-effects`, the reference and the editors' grammars.
  `docs/security.md` S3 gains what the effect reaches.
- **FR-016**: recordings hold the outcome of `open_window`, and the events and a checksum of the canvas for each `show`. They hold no pixels.
  Old recordings still replay.
- **FR-017**: programs that do not use the module behave as before, and no existing golden case changes except where it lists effects or modules.
- **FR-018**: the reference gains a library row and an effect row. It is at 15,200 of 15,200 tokens today, so each must be paid for by a cut.
- **FR-019**: every exported item has a doc comment with an example that runs, and the site has a guide with a small game.
- **FR-020**: it works on x86-64, ARM64 and RISC-V 64, still with no C library.

## Success Criteria

The numbers for speed are targets. A prototype in C met SC-002 (research R3). Nothing has been measured through vo.

- **SC-001**: every drawing function equals its plain vo implementation on 1,000 seeded inputs each, on all three platforms.
- **SC-002**: on the native x86-64 build, a 640 × 360 canvas at scale 2 with 200 sprites of 32 × 32 holds 60 fps and uses at most 25% of one core
  in the vo process.
- **SC-003**: over 600 frames at 60 fps, 99% of the `show` calls return within 2 ms of their time on an idle machine.
- **SC-004**: an event is in the list of the first `show` that returns after it arrived, every time.
- **SC-005**: 20 recorded sessions each replay to the same output and frame checksums, with no display.
- **SC-006**: a fuzzer that answers as a broken X server finds no crash, hang or sanitizer report in 10,000 runs.
- **SC-007**: the window opens and takes keys by hand on one X11 desktop and one Wayland desktop with XWayland.

## Not in this spec

- **Sound.** A game wants it, but it is another device and protocol. It gets its own spec when a game needs it.
- **Gamepads**, typed text (a name for a high score), the clipboard, a hidden or captured mouse, and fullscreen from the program.
- **Wayland without XWayland, macOS and Windows.**
- **3D, rotation, smooth scaling and other fonts.** A program can set pixels itself.
- **Tear-free frames.** That needs the Present extension, so a fast-moving picture may tear on some desktops.
