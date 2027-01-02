# Games

`std.window` draws 2D games and shows them in a window. A game draws on a canvas, a plain record of pixels,
which needs no effect. So its rules and its pictures can be tested without a screen, and only the loop around
them needs the effect `window`.

## A whole game

Catch the falling drop with the paddle. The arrow keys move it.

```vo-test
import std.window;

record Game {
    paddle: int;
    drop_x: int;
    drop_y: int;
    caught: int;
    missed: int;
}

fn new_game() -> Game {
    return new Game { paddle: 70, drop_x: 30, drop_y: 0, caught: 0, missed: 0 };
}

fn step(g: Game, left: bool, right: bool) {
    if left {
        set g.paddle = max(0, g.paddle - 3);
    }
    if right {
        set g.paddle = min(140, g.paddle + 3);
    }
    set g.drop_y = g.drop_y + 2;
    if g.drop_y >= 110 {
        if g.drop_x + 4 > g.paddle and g.drop_x < g.paddle + 20 {
            set g.caught = g.caught + 1;
        } else {
            set g.missed = g.missed + 1;
        }
        set g.drop_y = 0;
        set g.drop_x = (g.drop_x * 7 + 31) % 156;
    }
}

fn paint(c: window.Canvas, g: Game) {
    window.fill(c, window.rgb(20, 20, 40));
    window.fill_rect(c, g.paddle, 112, 20, 4, window.rgb(255, 200, 0));
    window.fill_rect(c, g.drop_x, g.drop_y, 4, 4, window.rgb(90, 180, 255));
    window.draw_text(c, format("caught {}  missed {}", g.caught, g.missed), 2, 2, 1, window.rgb(255, 255, 255));
}

fn play() -> result[void, window.WindowError] uses window {
    let w = try window.open_window("Catch", 160, 120, 4, 60);
    let c = window.new_canvas(160, 120);
    let g = new_game();
    while true {
        paint(c, g);
        for e in try window.show(w, c) {
            if e == window.WindowEvent.close_asked or e == window.WindowEvent.key_down(window.GameKey.escape) {
                window.close_window(w);
                return ok();
            }
        }
        step(g, window.is_down(w, window.GameKey.left), window.is_down(w, window.GameKey.right));
    }
}

fn main() -> result[void] uses window {
    return map_err(play(), window.window_error_text);
}

test "a drop above the paddle is caught" {
    let g = new_game();
    for _ in 0..13 {
        step(g, true, false);
    }
    for _ in 0..42 {
        step(g, false, false);
    }
    expect_eq(g.paddle, 31);
    expect_eq([g.caught, g.missed], [1, 0]);
}

test "the paddle is where the game says" {
    let c = window.new_canvas(160, 120);
    paint(c, new_game());
    expect_eq(c.pixels[112 * c.width + 70], window.rgb(255, 200, 0));
    expect_eq(c.pixels[112 * c.width + 69], window.rgb(20, 20, 40));
}
```

```output
PASS a drop above the paddle is caught (0ms)
PASS the paddle is where the game says (0ms)
2 passed, 0 failed
```

`show` is the heart of the loop. It puts the canvas in the window, waits until the next frame is due, and returns
what happened since the last call. A program that may open a window has no time limit under `vo run`.

- **Two ways to read a key.** `is_down(w, key)` tells whether it is held, for movement. `key_down(key)` in the list from
  `show` comes once for each press, for a jump or a menu, also when the press was shorter than a frame.
- **Keys are named without Shift.** `GameKey.char("a")` is the A key whether Shift is held or not, and `GameKey.shift`
  is a key of its own. `char("A")` never comes, so asking for it stops the program (R0012).
- **One step a frame.** `step` moves the game by one frame, not by measured time. At 60 frames a second that is steady, and
  the game does the same thing in every test and every replay.
- **The window scales the canvas** by the largest whole number that fits, with black around it. Positions of the mouse
  are in the canvas's pixels.
- **A picture that has not changed is not sent again**, so a game that waits for the player can go on calling `show`.
- **When the player goes to another window**, every held key comes as `key_up`, then `focus_lost`.

It needs Linux with an X11 display, or a Wayland desktop with XWayland, which most have. There is no sound and no gamepad.

## Colors and transparency

A color is an `int`, `0xAARRGGBB`; `rgb(r, g, b)` makes an opaque one. Drawing blends: half-transparent `0x80000000` over
the canvas darkens it. `fill` alone writes its color as it is, so `fill(c, 0)` makes a transparent canvas to draw as a
sprite. `with_alpha(color, 128)` is the color half-transparent. A program can also set any pixel:
`set c.pixels[y * c.width + x] = color`.

`text_width(text, scale)` tells how wide `draw_text` draws, to center it: `(c.width - window.text_width(text, 2)) / 2`.

## Shapes

`fill_rect` draws rectangles along the pixels. `fill_round_rect` rounds their corners, and draws a disc when the width, the
height and the radius are the same. `fill_polygon` draws any shape from its corners. They are `Point`s of two floats, so a
shape can turn or move by less than a pixel. Both have smooth edges.

```vo
import std.math;
import std.window;

fn turned_square(x: float, y: float, half: float, angle: float) -> list[window.Point] {
    let corners = new list[window.Point];
    for k in 0..4 {
        let a = angle + float(k) * math.pi() / 2.0;
        push(corners, new window.Point { x: x + half * math.cos(a), y: y + half * math.sin(a) });
    }
    return corners;
}

fn main() uses console {
    let c = window.new_canvas(64, 64);
    window.fill_round_rect(c, 4, 4, 56, 56, 12, window.rgb(40, 60, 120));
    window.fill_polygon(c, turned_square(32.0, 32.0, 20.0, 0.3), window.rgb(255, 200, 0));
    print(str(c.pixels[0] == window.rgb(0, 0, 0)));
    print(str(c.pixels[32 * c.width + 32] == window.rgb(255, 200, 0)));
}
```

```output
true
true
```

## Sprites

`picture` reads a PNG or a JPEG, and `embed_bytes` puts the file in the program, so an executable from `vo build`
carries its pictures. One file can hold many: `draw_part` draws a part of it.

```vo
import std.window;

fn sheet() -> window.Canvas {
    # Four pictures of 8 by 8 in a row. In a game: window.picture(embed_bytes("sprites.png"))
    let s = window.new_canvas(32, 8);
    for i in 0..4 {
        window.fill_rect(s, i * 8, 0, 8, 8, window.rgb(60 * i, 0, 200));
    }
    return s;
}

fn main() uses console {
    let c = window.new_canvas(64, 64);
    let frame = 30;
    window.draw_part(c, sheet(), frame / 10 % 4 * 8, 0, 8, 8, 20, 20);
    print(str(c.pixels[20 * c.width + 20] == window.rgb(180, 0, 200)));
}
```

```output
true
```

## Seeing a frame without a screen

`to_png` gives the canvas as a file, the same bytes on every machine. An agent that cannot see a window can look at
what the game draws:

```vo
import std.fs;
import std.window;

fn main() -> result[void] uses file.write("out/") {
    let c = window.new_canvas(160, 120);
    window.draw_text(c, "GAME OVER", 26, 50, 2, window.rgb(255, 80, 80));
    try fs.make_dir("out");
    return fs.write_bytes("out/frame.png", window.to_png(c));
}
```

## Testing the loop

Under `vo test` there is never a window: `open_window` gives `err(no_display)`. So let the loop be a function that takes
its window, and give it a `scripted_window` in a test. Each `show` gives the next list of events at once, `is_down`
follows the keys, and after the last list the window is closed.

```vo-test
import std.window;

record Player {
    x: int;
}

fn run(w: window.Window, p: Player) -> result[void, window.WindowError] uses window {
    let c = window.new_canvas(160, 120);
    while true {
        window.fill(c, window.rgb(20, 20, 40));
        window.fill_rect(c, p.x, 60, 8, 8, window.rgb(255, 200, 0));
        for e in try window.show(w, c) {
            if e == window.WindowEvent.close_asked {
                window.close_window(w);
                return ok();
            }
        }
        if window.is_down(w, window.GameKey.right) {
            set p.x = p.x + 2;
        }
    }
}

fn main() -> result[void] uses window {
    let opened = window.open_window("Walk", 160, 120, 4, 60);
    return map_err(run(try map_err(opened, window.window_error_text), new Player { x: 0 }), window.window_error_text);
}

test "the player walks while the arrow is held" uses window {
    let down = window.WindowEvent.key_down(window.GameKey.right);
    let up = window.WindowEvent.key_up(window.GameKey.right);
    let p = new Player { x: 0 };
    let w = window.scripted_window([[], [down], [], [up], [window.WindowEvent.close_asked]]);
    expect_eq(run(w, p), ok());
    expect_eq(p.x, 4);
}
```

```output
PASS the player walks while the arrow is held (0ms)
1 passed, 0 failed
```

## Recording a session

`vo run --record session.jsonl game.vo` writes down what the player did, and `vo replay session.jsonl` plays it again on a
machine without a display. Each frame's checksum is in the recording, so after a change to the program the replay
names the first frame that looks different. The recording holds every key pressed in the window: do not type a password
there.
