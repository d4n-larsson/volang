#!/usr/bin/env python3
"""Specs 167 and 169: std.window against an X server of this file's own, and against Xvfb.

  window.py [--group NAME]                       every group (part of `make test`), or one
  window.py --group fuzz [--count N] [--seed N]  a broken server (SC-006; 200 runs without --count)

open    what is sent at open (specs/167-window/contracts/x11.md: anything else fails), the cookie, every WindowError
frames  the pixels sent are the canvas, scaled; strips; resizes; the pace; a slow server; a still picture; the connection's end
ends    return, exit, a runtime error, --timeout, Ctrl-C and SIGTERM end the program at once; children do not hold the socket
keys    held and repeated keys, every named key, two Shifts, a changed keyboard, lost focus, the event limit, SC-004
mouse   places, buttons and the wheel
replay  recorded sessions replay without a display (SC-005); a changed picture is found
fuzz    wrong lengths, cut replies, impossible counts, random events, early ends: never a crash, a hang or a report
xvfb    a real server: the screen read back, real keys with repeat, a Swedish keyboard (left out without Xvfb)

The servers listen on display numbers nobody uses, in /tmp/.X11-unix, where the runtime looks for them.
"""
import collections
import os
import random
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
import zlib
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")  # bin/vo runs $VO_BIN when it is set
EMULATED = any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64"))
INSTRUMENTED = "instrumented" in os.environ.get("VO_BIN", "")
SLOW = 20 if EMULATED else 3 if INSTRUMENTED else 1

failures = []
cases = 0


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(name)
        print(f"FAIL {name}: {detail}")


class Wrong(Exception):
    """The program sent something the contract does not have."""


def need(ok, what):
    if not ok:
        raise Wrong(what)


# ---- the server ----

ROOT_WINDOW, VISUAL, BASE = 0x123, 0x21, 0x400000
ATOMS = {"WM_PROTOCOLS": 301, "WM_DELETE_WINDOW": 302, "_NET_WM_NAME": 303, "UTF8_STRING": 304}
XKB = 135
PER = 2
NAMED = {9: 0xff1b, 22: 0xff08, 23: 0xff09, 36: 0xff0d, 37: 0xffe3, 50: 0xffe1, 62: 0xffe2, 64: 0xffe9, 65: 0x20, 105: 0xffe4,
         111: 0xff52, 113: 0xff51, 114: 0xff53, 116: 0xff54, 80: 0xff97, 83: 0xff96, 85: 0xff98, 88: 0xff99, 104: 0xff8d, 108: 0xffea,
         110: 0xff50, 79: 0xff95, 34: 0xe5, 47: 0xf6, 200: 0xfe03, 201: 0x010003b1, 202: 0x01000410, 203: 0xffac, 204: 0xffb7, 205: 0xffbd}
KEYS = dict(NAMED)
KEYS.update({24: ord("q"), 25: ord("w"), 26: ord("e"), 38: ord("a"), 39: ord("s"), 40: ord("d"), 10: ord("1"), 59: ord(",")})
KEYS.update({67 + i: 0xffbe + i for i in range(12)})  # F1 to F12
KEYS.update({120: 0xffe0, 121: ord("A")})  # F35, and a map with only the capital
NAMES = {9: "escape", 22: "backspace", 23: "tab", 36: "enter", 37: "ctrl", 50: "shift", 62: "shift", 64: "alt", 65: "space",
         105: "ctrl", 111: "up", 113: "left", 114: "right", 116: "down", 80: "up", 83: "left", 85: "right", 88: "down", 104: "enter",
         108: "alt", 110: "other 65360", 79: "other 65360", 34: "char å", 47: "char ö", 200: "other 65027", 201: "char α", 202: "char а",
         203: "char ,", 204: "char 7", 205: "char =", 24: "char q", 25: "char w", 26: "char e", 38: "char a", 39: "char s", 40: "char d",
         10: "char 1", 59: "char ,", 120: "f 35", 121: "char a"}
NAMES.update({67 + i: f"f {i + 1}" for i in range(12)})


def pad(b):
    return b + b"\0" * (-len(b) % 4)


def setup_reply(depth=24, bpp=32, order=0, red=0xff0000, max_request=65535, screens=1):
    vendor = b"vo test"
    formats = struct.pack("<BBB5x", 1, 1, 32) + struct.pack("<BBB5x", depth, bpp, 32)
    visuals = struct.pack("<IBBHIII4x", VISUAL + 1, 4, 8, 256, 1, 2, 4) + struct.pack("<IBBHIII4x", VISUAL, 4, 8, 256, red, 0xff00, 0xff)
    screen = struct.pack("<IIIIIHHHHHHIBBBB", ROOT_WINDOW, 0x20, 0xffffff, 0, 0, 1280, 800, 300, 200, 1, 1, VISUAL, 0, 0, depth, 2)
    screen += struct.pack("<BxH4x", 1, 0) + struct.pack("<BxH4x", depth, 2) + visuals
    body = struct.pack("<IIIIHHBBBBBBBB4x", 11, BASE, 0x1fffff, 256, len(vendor), max_request, screens, 2, order, 0, 32, 32, 8, 255)
    body += pad(vendor) + formats + screen
    return struct.pack("<BBHHH", 1, 0, 11, 0, len(body) // 4) + body


def refusal(reason, status=0):
    body = pad(reason)
    return struct.pack("<BBHHH", status, len(reason) if status == 0 else 0, 11, 0, len(body) // 4) + body


class Server:
    """One display. Its methods run in the test's thread: a program that sends nothing more runs into the time limit."""

    def __init__(self, keys=None, **setup):
        self.setup = setup_reply(**setup)
        self.keys = dict(KEYS if keys is None else keys)
        os.makedirs("/tmp/.X11-unix", mode=0o1777, exist_ok=True)
        self.listener = socket.socket(socket.AF_UNIX)
        for n in random.sample(range(1000, 60000), 50):
            try:
                self.listener.bind(f"/tmp/.X11-unix/X{n}")
                break
            except OSError:
                continue
        self.number = n
        self.listener.listen(4)
        self.listener.settimeout(15 * SLOW)
        self.conn = None
        self.problems = []
        self.change = lambda b: b  # the fuzzer's: every message goes through it

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.end()
        self.listener.close()
        try:
            os.unlink(f"/tmp/.X11-unix/X{self.number}")
        except OSError:
            pass

    def end(self):
        if self.conn:
            self.conn.close()
        self.conn = None

    def accept(self):
        self.conn, _ = self.listener.accept()
        self.conn.settimeout(15 * SLOW)
        self.seq = 0
        self.screen, self.size = None, None
        head = self.take(12)
        need(head[:6] == b"l\0\x0b\0\0\0", f"setup {head}")
        name, data = struct.unpack_from("<HH", head, 6)
        self.auth = self.take((name + 3) & ~3)[:name], self.take((data + 3) & ~3)[:data]

    def take(self, n):
        b = b""
        while len(b) < n:
            k = self.conn.recv(n - len(b))
            if not k:
                raise EOFError
            b += k
        return b

    def send(self, b):
        self.conn.sendall(self.change(b))

    def request(self):
        head = self.take(4)
        n = struct.unpack_from("<H", head, 2)[0] * 4
        need(4 <= n <= struct.unpack_from("<H", self.setup, 8 + 18)[0] * 4, f"request {head} of {n} bytes")
        self.seq = (self.seq + 1) & 0xffff
        return head[0], head[1], self.take(n - 4)

    def reply(self, body=b"", data=0, seq=None):
        body = body.ljust(24, b"\0")
        self.send(struct.pack("<BBHI", 1, data, self.seq if seq is None else seq, (len(body) - 24) // 4) + body)

    def error(self, code=8):
        self.send(struct.pack("<BBHIHB21x", 0, code, self.seq, 0, 0, 0))

    def keymap(self, data):
        first, count = data[0], data[1]
        need((first, count) == (8, 248), f"GetKeyboardMapping {data}")
        body = b"".join(struct.pack("<II", self.keys.get(k, 0), 0x41) for k in range(first, first + count))
        self.reply(b"\0" * 24 + body, PER)

    def opened(self, xkb=True):
        """Everything up to the window being open, in the contract's order."""
        self.send(self.setup)
        for name in ("WM_PROTOCOLS", "WM_DELETE_WINDOW", "_NET_WM_NAME", "UTF8_STRING"):
            op, only, d = self.request()
            need((op, only, d) == (16, 0, struct.pack("<Hxx", len(name)) + pad(name.encode())), f"InternAtom {name}: {op} {d}")
            self.reply(struct.pack("<I", ATOMS[name]))
        op, _, d = self.request()
        need(op == 98 and d == b"\x09\0\0\0" + pad(b"XKEYBOARD"), f"QueryExtension: {op} {d}")
        self.reply(bytes([1 if xkb else 0, XKB, 85, 137]))
        if xkb:
            need(self.request() == (XKB, 0, struct.pack("<HH", 1, 0)), "UseExtension")
            self.reply(struct.pack("<HH", 1, 0), 1)
            need(self.request() == (XKB, 21, struct.pack("<HxxIIIII", 0x100, 1, 1, 0, 0, 0)), "PerClientFlags")
            self.reply(struct.pack("<II", 1, 1))
            need(self.request() == (XKB, 1, struct.pack("<HHHHHH", 0x100, 3, 0, 1, 0xff, 0xff)), "SelectEvents")
        op, _, d = self.request()
        need(op == 101, f"GetKeyboardMapping: {op}")
        self.keymap(d)
        op, depth, d = self.request()
        win, parent, x, y, w, h, border, cls, visual, mask, back, events = struct.unpack("<IIhhHHHHIIII", d)
        need((op, depth, win, parent, x, y, border, cls, visual, mask, back) == (1, 0, BASE | 1, ROOT_WINDOW, 0, 0, 0, 1, 0, 0x802, 0), f"CreateWindow: {op} {d}")
        need(events == 0x1 | 0x2 | 0x4 | 0x8 | 0x40 | 0x8000 | 0x20000 | 0x200000, f"events {events:x}")
        self.asked = self.size = (w, h)
        self.screen = bytearray(w * h * 4)
        self.props = {}
        for _ in range(4):
            op, mode, d = self.request()
            win, name, kind, fmt, n = struct.unpack_from("<IIIBxxxI", d)
            need((op, mode, win) == (18, 0, BASE | 1), f"ChangeProperty: {op} {d}")
            self.props[name] = (kind, fmt, d[20:20 + n * fmt // 8])
        need(self.request() == (55, 0, struct.pack("<III", BASE | 2, BASE | 1, 0)), "CreateGC")
        need(self.request() == (8, 0, struct.pack("<I", BASE | 1)), "MapWindow")
        need(self.request() == (43, 0, b""), "GetInputFocus")
        self.reply()
        self.event(9)  # FocusIn
        return self

    def frame(self, answer=True):
        """Takes one frame into self.screen: the requests up to GetInputFocus."""
        self.strips = 0
        while True:
            op, data, d = self.request()
            if op == 43:
                break
            if op == 101:
                self.keymap(d)
                continue
            if op == 61:
                need(d == struct.pack("<IHHHH", BASE | 1, 0, 0, 0, 0), f"ClearArea {d}")
                self.screen = bytearray(len(self.screen))
                continue
            need(op == 72 and data == 2, f"a frame has request {op} {data}")
            win, gc, w, h, x, y, left, depth = struct.unpack_from("<IIHHhhBB", d)
            need((win, gc, left, depth) == (BASE | 1, BASE | 2, 0, 24) and len(d) == 20 + w * h * 4, f"PutImage {d[:20]}")
            self.put(d[20:], w, h, x, y)
            self.strips += 1
        if answer:
            self.reply()

    def put(self, px, w, h, x, y):
        sw, sh = self.size
        lo, hi = max(0, -x), min(w, sw - x)
        for j in range(max(0, -y), min(h, sh - y)):
            if lo < hi:
                at = ((y + j) * sw + x + lo) * 4
                self.screen[at:at + (hi - lo) * 4] = px[(j * w + lo) * 4:(j * w + hi) * 4]

    def event(self, code, detail=0, x=0, y=0):
        self.send(struct.pack("<BBHIIIIhhhhHBx", code, detail, self.seq, 0, ROOT_WINDOW, BASE | 1, 0, 0, 0, x, y, 0, 1))

    def expose(self):
        self.send(struct.pack("<BxHIHHHHH14x", 12, self.seq, BASE | 1, 0, 0, 4, 4, 0))

    def press(self, *codes):
        for c in codes:
            self.event(2, c)

    def release(self, *codes):
        for c in codes:
            self.event(3, c)

    def mapping(self, which=1, xkb=None):
        """The keyboard changed: as the core protocol tells it, or as XKEYBOARD does (0 another keyboard, 1 another map)."""
        if xkb is not None:
            self.send(struct.pack("<BBH28x", 85, xkb, self.seq))
            return
        self.send(struct.pack("<BxHBBB25x", 34, self.seq, which, 8, 248))

    def resize(self, w, h):
        self.size, self.screen = (w, h), bytearray(w * h * 4)
        self.send(struct.pack("<BxHIIIhhHHHBx4x", 22, self.seq, BASE | 1, BASE | 1, 0, 0, 0, w, h, 0, 0))

    def ask_close(self):
        self.send(struct.pack("<BBHIII16x", 33 | 0x80, 32, self.seq, BASE | 1, ATOMS["WM_PROTOCOLS"], ATOMS["WM_DELETE_WINDOW"]))

    def destroy(self):
        self.send(struct.pack("<BxHII20x", 17, self.seq, BASE | 1, BASE | 1))


# ---- the program ----

NAMES_VO = """import std.window;

fn key_name(k: window.GameKey) -> str {
    match k {
        case char(s) {
            return "char " + s;
        }
        case f(n) {
            return "f " + str(n);
        }
        case other(n) {
            return "other " + str(n);
        }
%s    }
}

fn button_name(b: window.MouseButton) -> str {
    match b {
        case left {
            return "left";
        }
        case middle {
            return "middle";
        }
        case right {
            return "right";
        }
    }
}

fn spot(c: window.Click) -> str {
    return button_name(c.button) + " " + str(c.x) + " " + str(c.y);
}

fn event_name(e: window.WindowEvent) -> str {
    match e {
        case key_down(k) {
            return "+" + key_name(k);
        }
        case key_up(k) {
            return "-" + key_name(k);
        }
        case mouse_moved(s) {
            return "moved " + str(s.x) + " " + str(s.y);
        }
        case mouse_down(c) {
            return "+" + spot(c);
        }
        case mouse_up(c) {
            return "-" + spot(c);
        }
        case wheel(n) {
            return "wheel " + str(n);
        }
        case focus_lost {
            return "focus_lost";
        }
        case close_asked {
            return "close_asked";
        }
    }
}

fn error_name(e: window.WindowError) -> str {
    match e {
        case no_display {
            return "no_display";
        }
        case refused(t) {
            return "refused " + t;
        }
        case unsupported(t) {
            return "unsupported " + t;
        }
        case closed {
            return "closed";
        }
        case too_many {
            return "too_many";
        }
        case other(t) {
            return "other " + t;
        }
    }
}
""" % "".join(f"        case {n} {{\n            return \"{n}\";\n        }}\n" for n in
              "space enter escape tab backspace left right up down shift ctrl alt".split())

# Arguments: width, height, scale, fps, frames (then it returns), what else. It prints each list of events on a line, and a
# line when is_down disagrees with them. Pixel x, y of frame n is rgb(x, y, n); "blank" changes one pixel of each frame and
# "still" none, until its frame 100.
GAME = NAMES_VO + """
import std.time;
import std.workers;

fn num(s: str) -> int {
    match parse_int(s) {
        case ok(n) {
            return n;
        }
        case err(_) {
            return 0;
        }
    }
}

fn paint(c: window.Canvas, n: int) {
    for y in 0..c.height {
        for x in 0..c.width {
            set c.pixels[y * c.width + x] = window.rgb(x % 256, y % 256, n % 256);
        }
    }
}

fn main() -> result[void] uses window, console, clock {
    let a = args();
    let what = a[5];
    match window.open_window(a[6], num(a[0]), num(a[1]), num(a[2]), num(a[3])) {
        case ok(w) {
            print("open");
            play(w, window.new_canvas(num(a[0]), num(a[1])), num(a[4]), what);
        }
        case err(e) {
            print("err " + error_name(e));
        }
    }
    if find(what, "again") >= 0 {
        match window.open_window("Again", 8, 8, 1, 60) {
            case ok(_) {
                print("open again");
            }
            case err(e) {
                print("again err " + error_name(e));
            }
        }
    }
    return ok();
}

fn play(w: window.Window, c: window.Canvas, frames: int, what: str) uses window, console, clock {
    let held = new map[str, window.GameKey];
    let seen = new map[str, window.GameKey];
    if find(what, "second") >= 0 {
        match window.open_window("Second", 8, 8, 1, 60) {
            case ok(_) {
                print("a second window");
            }
            case err(e) {
                print("second err " + error_name(e));
            }
        }
    }
    if find(what, "child") >= 0 {
        let started: result[workers.Worker[int, int], workers.WorkerError] = workers.start_worker(fn(link) {
            let m = workers.next_message(link, workers.Wait.forever);
        });
        match started {
            case ok(_) {
                print("worker");
            }
            case err(_) {
            }
        }
    }
    for n in 1..frames + 1 {
        if find(what, "still") >= 0 {
            if n == 1 or n == 100 {
                paint(c, n);
            }
        } else if find(what, "blank") >= 0 {
            set c.pixels[len(c.pixels) - 1] = window.rgb(0, 0, n % 256);
        } else {
            paint(c, n);
        }
        if find(what, "late") >= 0 and n == 10 {
            time.sleep(300);
        }
        match window.show(w, c) {
            case ok(events) {
                let names = new list[str];
                for e in events {
                    push(names, event_name(e));
                    match e {
                        case key_down(k) {
                            set held[key_name(k)] = k;
                            set seen[key_name(k)] = k;
                        }
                        case key_up(k) {
                            remove(held, key_name(k));
                        }
                        case mouse_moved(_) {
                        }
                        case mouse_down(_) {
                        }
                        case mouse_up(_) {
                        }
                        case wheel(_) {
                        }
                        case focus_lost {
                        }
                        case close_asked {
                        }
                    }
                }
                for name, k in seen {
                    if window.is_down(w, k) != has(held, name) {
                        print("DISAGREE " + name);
                    }
                }
                if find(what, "times") >= 0 {
                    print(str(n) + " " + str(time.elapsed_ms()));
                }
                if len(names) > 0 {
                    print(join(names, ", "));
                }
                if has(held, "char e") and find(what, "fuzz") < 0 {
                    print(str(1 / (len(names) - len(names))));
                }
                if has(held, "char d") and find(what, "fuzz") < 0 {
                    exit(3);
                }
                if has(held, "char q") {
                    break;
                }
            }
            case err(e) {
                print("show err " + error_name(e));
                break;
            }
        }
    }
    window.close_window(w);
    window.close_window(w);
    print("closed, " + str(window.show(w, c) == err(window.WindowError.closed)));
}
"""


# Shows a frame for each request. The display answers no frame, so the second request runs into --timeout.
SERVE = """import std.http;
import std.window;

fn main() -> result[void] uses window, serve {
    let w = try map_err(window.open_window("Served", 8, 8, 1, 60), window.window_error_text);
    let c = window.new_canvas(8, 8);
    return http.serve("8000", fn(r) {
        match window.show(w, c) {
            case ok(_) {
                return new http.Response { status: 200, headers: [], body: "shown" };
            }
            case err(e) {
                return new http.Response { status: 200, headers: [], body: if_closed(e) };
            }
        }
    });
}

fn if_closed(e: window.WindowError) -> str {
    if e == window.WindowError.closed {
        return "closed";
    }
    return "another error";
}
"""


class Run:
    def __init__(self, d, server, *args, what="", title="Test", flags=(), env=None, source="main.vo", stdout=None):
        self.args = args
        e = {k: v for k, v in os.environ.items() if k not in ("DISPLAY", "XAUTHORITY", "HOME")}
        e["HOME"] = d
        if server is not None:
            e["DISPLAY"] = f":{server.number}"
        e.update(env or {})
        argv = [VO, "run", "--timeout", str(60 * SLOW), *flags, source, "--", *map(str, args), what, title]
        self.p = subprocess.Popen(argv, cwd=d, env=e, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    def done(self, limit=30):
        try:
            out, err = self.p.communicate(timeout=limit * SLOW)
        except subprocess.TimeoutExpired:
            self.p.kill()
            out, err = self.p.communicate()
            err += "\nKILLED: it did not end"
        self.out, self.err, self.status = out.splitlines(), err, self.p.returncode
        return self


def workdir():
    d = tempfile.TemporaryDirectory(prefix="vo-window-")
    with open(os.path.join(d.name, "main.vo"), "w") as f:
        f.write(GAME)
    return d


def session(name, d, script, *args, server=None, xkb=True, **kw):
    """Runs the program and, as its display, script(server) after the opening. The finished run, or None when it failed."""
    with server or Server() as s:
        r = Run(d, s, *args, **kw)
        try:
            s.accept()
            s.opened(xkb)
            script(s)
            while True:  # until the program leaves
                s.frame()
        except (EOFError, ConnectionError):
            pass
        except (Wrong, TimeoutError, struct.error) as e:
            case(name, False, f"{type(e).__name__} {e}")
            r.p.kill()
            r.done()
            print("   ", r.out[-3:], r.err[-400:])
            return None
        finally:
            s.end()
        return r.done()


def pattern(w, h, n):
    return [x % 256 << 16 | y % 256 << 8 | n % 256 for y in range(h) for x in range(w)]


def expected(w, h, n, size, scale):
    """The window's bytes for frame n: the canvas scaled, in the middle, on black."""
    sw, sh = size
    px = pattern(w, h, n)
    out = bytearray(sw * sh * 4)
    ox, oy = int((sw - w * scale) / 2), int((sh - h * scale) / 2)
    for y in range(sh):
        cy = (y - oy) // scale
        if not 0 <= cy < h:
            continue
        for x in range(sw):
            cx = (x - ox) // scale
            if 0 <= cx < w:
                struct.pack_into("<I", out, (y * sw + x) * 4, px[cy * w + cx])
    return bytes(out)


def shown(s):
    return b"".join(s.screen[i:i + 3] + b"\0" for i in range(0, len(s.screen), 4))


# ---- open ----

def authority(*entries):
    """(family, address, number, name, data)..."""
    out = b""
    for family, *rest in entries:
        out += struct.pack(">H", family) + b"".join(struct.pack(">H", len(x)) + x for x in rest)
    return out


def group_open():
    with workdir() as d:
        def first(s):
            case("open/size", s.asked == (960, 540), s.asked)
            case("open/title", s.props.get(39) == s.props.get(303) == (304, 8, "Spel å".encode()), s.props)
            hints = struct.unpack("<18I", s.props[40][2])
            case("open/smallest", s.props[40][:2] == (41, 32) and hints[0] == 16 and hints[5:7] == (320, 180), s.props.get(40))
            case("open/protocols", s.props.get(301) == (4, 32, struct.pack("<I", 302)), s.props.get(301))
            case("open/no-cookie", s.auth == (b"", b""), s.auth)
        r = session("open/plain", d, first, 320, 180, 3, 60, 3, title="Spel å")
        case("open/plain", r and r.status == 0 and r.out == ["open", "closed, true"], r and (r.out, r.err, r.status))
        r = session("open/no-xkb", d, lambda s: None, 8, 8, 1, 60, 2, xkb=False)
        case("open/no-xkb", r and r.out[:1] == ["open"], r and (r.out, r.err))
        r = session("open/second", d, lambda s: None, 8, 8, 1, 60, 2, what="second")
        case("open/second", r and r.out == ["open", "second err too_many", "closed, true"], r and r.out)
        r = session("open/one-long-title", d, lambda s: None, 8, 8, 1, 60, 1, title="t" * 1000)
        case("open/one-long-title", r and r.out[:1] == ["open"], r and (r.out, r.err))

        with Server() as s:  # a window after a closed one
            r = Run(d, s, 8, 8, 1, 60, 1, what="again")
            for _ in range(2):
                s.accept()
                try:
                    s.opened()  # (the second time the program ends at once, perhaps before FocusIn is sent)
                    while True:
                        s.frame()
                except (EOFError, ConnectionError):
                    s.end()
            r.done()
            case("open/again", r.out[-1:] == ["open again"] and r.status == 0, (r.out, r.err))

        # the cookie
        host, mine, other = socket.gethostname().encode(), b"M" * 16, b"o" * 16
        name = b"MIT-MAGIC-COOKIE-1"
        with Server() as s:
            num = str(s.number).encode()
            files = {
                "own-name-first": (authority((256, b"elsewhere", num, name, other), (256, host, num, name, mine)), mine),
                "wild": (authority((65535, b"", b"", name, mine)), mine),
                "wrong-number": (authority((256, host, b"7", name, other)), b""),
                "wrong-family": (authority((0, b"\x7f\0\0\1", num, name, other)), b""),
                "wrong-kind": (authority((256, host, num, b"XDM-AUTHORIZATION-1", other)), b""),
                "cut": (authority((256, host, num, name, mine))[:-3], b""),
                "too-long": (authority((256, host, num, name, b"x" * 65)), b""),
                "empty": (b"", b""),
            }
            for label, (content, want) in files.items():
                path = os.path.join(d, ".Xauthority")
                with open(path, "wb") as f:
                    f.write(content)
                r = Run(d, s, 8, 8, 1, 60, 1)
                s.accept()
                got = s.auth
                s.send(refusal(b"No\n"))
                s.end()
                r.done()
                case(f"open/cookie-{label}", got == ((name, want) if want else (b"", b"")) and r.out == ["err refused No"], (got, r.out))
            with open(os.path.join(d, "auth"), "wb") as f:
                f.write(authority((256, host, num, name, mine)))
            r = Run(d, s, 8, 8, 1, 60, 1, env={"XAUTHORITY": os.path.join(d, "auth")})
            s.accept()
            case("open/cookie-XAUTHORITY", s.auth == (name, mine), s.auth)
            s.end()
            r.done()
            case("open/ended", r.out == ["err other the display ended the connection"], r.out)
            os.unlink(os.path.join(d, ".Xauthority"))

            # the errors
            answers = {
                "refused": (refusal(b"Client is not authorized\x07\n"), "err refused Client is not authorized?"),
                "refused-silently": (refusal(b""), "err refused no reason given"),
                "more-authentication": (refusal(b"more", 2), "err refused more"),
                "depth": (setup_reply(depth=30), "err unsupported a screen without 24-bit color"),
                "masks": (setup_reply(red=0xff), "err unsupported a screen without 24-bit color"),
                "byte-order": (setup_reply(order=1), "err unsupported a screen without 24-bit color"),
                "packed": (setup_reply(bpp=24), "err unsupported a screen without 24-bit color"),
                "no-screen": (setup_reply(screens=0), "err other the display's answer makes no sense"),
                "status-9": (b"\x09" + setup_reply()[1:], "err other the display's answer makes no sense"),
                "cut-setup": (setup_reply()[:6] + struct.pack("<H", 20) + setup_reply()[8:88], "err other the display's answer makes no sense"),
            }
            for label, (answer, want) in answers.items():
                r = Run(d, s, 8, 8, 1, 60, 1)
                s.accept()
                s.send(answer)
                r.done()
                s.end()
                case(f"open/{label}", r.out == [want] and r.status == 0, (r.out, r.err))

            r = Run(d, s, 8, 8, 1, 60, 1)  # a request refused
            s.accept()
            s.send(s.setup)
            s.request()
            s.error()
            r.done()
            s.end()
            case("open/x-error", r.out == ["err other the display refused the window"], r.out)

            start = time.time()
            r = Run(d, s, 8, 8, 1, 60, 1)  # it takes the connection and says nothing
            s.accept()
            r.done()
            s.end()
            took = time.time() - start
            case("open/silent", r.out == ["err other the display does not answer"] and 9.5 < took < 11 * SLOW, (r.out, took))

        r = session("open/narrow", d, lambda s: None, 8, 8, 1, 60, 1, server=Server(max_request=1024))
        case("open/narrow", r and r.out[:1] == ["open"], r and r.out)
        with Server(max_request=1024) as s:
            r = Run(d, s, 1100, 8, 1, 60, 1)
            s.accept()
            s.send(s.setup)
            r.done()
            case("open/too-wide-for-a-request", r.out == ["err unsupported a canvas this wide"], r.out)
        for label, env, want in (("unset", {}, "no_display"), ("empty", {"DISPLAY": ""}, "no_display"), ("nobody", {"DISPLAY": ":61234"}, "no_display"),
                                 ("network", {"DISPLAY": "localhost:10.0"}, "unsupported a display that is not on this machine"),
                                 ("host", {"DISPLAY": "host:0"}, "unsupported a display that is not on this machine"),
                                 ("path", {"DISPLAY": ":../../tmp/x"}, "unsupported a display that is not on this machine")):
            r = Run(d, None, 8, 8, 1, 60, 1, env=env).done()
            case(f"open/{label}", r.out == ["err " + want] and r.status == 0, (r.out, r.err))
        for form in ("unix:{}", ":{}.0"):
            with Server() as s:
                r = Run(d, s, 8, 8, 1, 60, 1, env={"DISPLAY": form.format(s.number)})
                s.accept()
                s.send(refusal(b"No"))
                r.done()
                case(f"open/form-{form}", r.out == ["err refused No"], r.out)
        r = Run(d, None, 4096, 8, 16, 60, 1, env={"DISPLAY": ":61234"}).done()
        case("open/too-large", r.out == ["err unsupported a window over 32767 pixels"], r.out)


# ---- frames ----

def group_frames():
    with workdir() as d:
        for scale, w, h in ((1, 31, 17), (2, 31, 17), (3, 20, 11), (16, 9, 7)):
            got = []

            def look(s):
                for n in range(1, 4):
                    s.frame()
                    got.append(shown(s) == expected(w, h, n, s.size, scale))
            r = session(f"frames/scale-{scale}", d, look, w, h, scale, 60, 4)
            case(f"frames/scale-{scale}", r and got == [True] * 3, got)

        def strips(s):
            s.frame()
            case("frames/strips", s.strips > 3 and shown(s) == expected(200, 100, 1, s.size, 2), s.strips)
        session("frames/strips", d, strips, 200, 100, 2, 60, 1, server=Server(max_request=8192))

        def resizes(s):
            s.frame()
            n = 1
            for size, scale in (((100, 40), 4), ((101, 41), 4), ((59, 25), 2), ((15, 9), 1), ((21, 300), 1), ((1, 1), 1), ((40, 20), 2), ((60, 31), 3)):
                s.resize(*size)
                s.frame()  # one may be drawn for the old size
                s.frame()
                n += 2
                want = expected(20, 10, n, size, scale)
                case(f"frames/resize-{size}", shown(s) == want, "the window is not right two frames later")
        session("frames/resize", d, resizes, 20, 10, 2, 60, 17)

        def pace(s):
            s.frame()
            start = time.time()
            for _ in range(120):
                s.frame()
            case("frames/pace", abs(time.time() - start - 2) < 0.1 * SLOW, time.time() - start)
        r = session("frames/pace", d, pace, 16, 16, 1, 60, 130, what="blank")
        if r and not EMULATED and not INSTRUMENTED:
            r = session("frames/late", d, lambda s: None, 16, 16, 1, 50, 30, what="blank, times, late")
            t = [int(x.split()[1]) for x in r.out[1:-1]]
            gaps = [b - a for a, b in zip(t, t[1:])]
            case("frames/late", 300 <= gaps[8] <= 325 and all(15 <= g <= 25 for g in gaps[9:]), gaps)

        def still(s):  # spec 169: sent once, then only when the server asks, the size is new or a pixel differs
            def quiet(seconds):
                s.conn.settimeout(seconds)
                try:
                    return s.conn.recv(1) == b"never"
                except TimeoutError:
                    return True
                finally:
                    s.conn.settimeout(15 * SLOW)
            start = time.time()
            s.frame()
            case("frames/still-first", shown(s) == expected(16, 16, 1, s.size, 1), "")
            case("frames/still-quiet", quiet(0.3), "a frame like the last one was sent")
            s.screen = bytearray(len(s.screen))
            s.expose()
            s.frame()
            case("frames/still-exposed", shown(s) == expected(16, 16, 1, s.size, 1), "")
            s.resize(40, 40)
            s.frame()
            case("frames/still-resized", shown(s) == expected(16, 16, 1, s.size, 2), "")
            case("frames/still-quiet-again", quiet(0.1), "a frame like the last one was sent")
            s.frame()
            took = time.time() - start
            case("frames/still-changed", shown(s) == expected(16, 16, 100, s.size, 2), "")
            case("frames/still-pace", abs(took - 99 / 60) < 0.1 * SLOW, took)
        r = session("frames/still", d, still, 16, 16, 1, 60, 105, what="still")
        case("frames/still", r and r.status == 0 and r.out[-1] == "closed, true", r and (r.out, r.err))

        def slow(s):  # the answer to a frame is late: no other frame comes before it
            for _ in range(3):
                s.frame(answer=False)
                s.conn.settimeout(0.2)
                try:
                    early = s.conn.recv(1)
                except TimeoutError:
                    early = b""
                s.conn.settimeout(15 * SLOW)
                case("frames/one-on-its-way", early == b"", early)
                s.reply()
        session("frames/slow", d, slow, 16, 16, 1, 240, 4)

        def reads_late(s):  # the server sends before it reads: nobody waits for the other
            s.conn.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 1 << 20)
            time.sleep(0.1)
            for i in range(5000):
                s.event(6, 0, i % 100, 3)
            for _ in range(3):
                s.frame()
        r = session("frames/reads-late", d, reads_late, 600, 400, 2, 60, 3)
        case("frames/reads-late", r and r.status == 0, r and (r.out[-2:], r.err))

        for label, script in (("ended", lambda s: (s.frame(), s.end())), ("destroyed", lambda s: (s.frame(), s.destroy()))):
            r = session(f"frames/{label}", d, lambda s: (script(s), None)[1] if label == "destroyed" else ends(s, script), 16, 16, 1, 60, 50)
            case(f"frames/{label}", r and r.out == ["open", "show err closed", "closed, true"] and r.status == 0, r and (r.out, r.err))


def ends(s, script):
    script(s)
    raise EOFError


# ---- ends ----

def holders(number):
    """The processes with a connection to the display (the client's end has no name, so: the peers of the server's)."""
    out = subprocess.run(["ss", "-xpH"], capture_output=True, text=True).stdout
    peers = {m[1] for m in re.finditer(rf"X11-unix/X{number} \d+\s+\* (\d+)", out)}
    return {p for line in out.splitlines() for p in re.findall(r"pid=(\d+)", line) if line.split()[5] in peers}


def group_ends():
    with workdir() as d:
        for label, key, sig, flags, want in (("return", 24, None, (), 0), ("exit", 40, None, (), 3), ("runtime-error", 26, None, (), 70),
                                             ("timeout", None, None, ("--timeout", str(SLOW)), 124), ("ctrl-c", None, signal.SIGINT, (), -2),
                                             ("sigterm", None, signal.SIGTERM, (), -15)):
            with Server() as s:
                r = Run(d, s, 16, 16, 1, 60, 100000, flags=flags, what="blank")
                s.accept()
                s.opened()
                s.frame()
                start = time.time()
                if key:
                    s.press(key)
                if sig:
                    subprocess.run(["pkill", f"-{int(sig)}", "-P", str(r.p.pid)]) if children(r.p.pid) else r.p.send_signal(sig)
                try:
                    while True:
                        s.frame()
                except (EOFError, ConnectionError):
                    pass
                took = time.time() - start
                r.done()
                status = r.status if r.status < 128 or r.status == 124 else 128 - r.status
                case(f"ends/{label}", status == want and took < (1.5 if label == "timeout" else 0.5) * SLOW, (r.status, took, r.err[-300:]))

        # a time limit that a server in the same process survives: the window is closed, not left with half a frame sent
        with open(os.path.join(d, "serve.vo"), "w") as f:
            f.write(SERVE)
        with Server() as s, socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
            probe.close()
            r = Run(d, s, flags=("--timeout", str(SLOW), "--port", str(port)), source="serve.vo")
            s.accept()
            s.opened()
            answers = []
            for _ in range(3):
                for _ in range(100):
                    try:
                        with urllib.request.urlopen(f"http://127.0.0.1:{port}/", timeout=20 * SLOW) as a:
                            answers.append(a.read().decode())
                        break
                    except urllib.error.HTTPError as e:
                        answers.append(e.code)
                        break
                    except OSError:
                        time.sleep(0.05)
            r.p.send_signal(signal.SIGTERM) if not children(r.p.pid) else subprocess.run(["pkill", "-P", str(r.p.pid)])
            s.end()
            r.done()
            case("ends/served-timeout", answers == ["shown", 500, "closed"], (answers, r.out, r.err[-300:]))

        if shutil.which("ss"):
            with Server() as s:
                r = Run(d, s, 16, 16, 1, 60, 100000, what="blank child")
                s.accept()
                s.opened()
                for _ in range(20):
                    s.frame()
                own = holders(s.number) - {str(os.getpid())}
                case("ends/child", len(own) == 1, f"processes with the display's socket: {own}")
                s.press(24)
                s.end()
                r.done()
                case("ends/child-started", "worker" in r.out, r.out)
        else:
            print("window: `ss` is not here; not checked that a worker does not hold the socket")


def children(pid):
    with open(f"/proc/{pid}/task/{pid}/children") as f:
        return f.read().split()


# ---- keys and mouse ----

def lists(name, d, send, *args, frames=100000, server=None, **kw):
    """The events the program got while and after send(server), one list a line; it ends with a press of q."""
    def script(s):
        for _ in range(3):
            s.frame()
        send(s)
        for _ in range(3):
            s.frame()
        s.press(24)
    args = args or (16, 16, 1, 120)
    r = session(name, d, script, *args, frames, server=server, **{"what": "blank", **kw})
    if r is None:
        return None
    case(f"{name}/is_down", not [x for x in r.out if "DISAGREE" in x] and r.status == 0, (r.out, r.err))
    got = [x for x in r.out[1:-1]]
    if got and got[-1].endswith("+char q"):
        got[-1] = got[-1][:-len("+char q")].rstrip(", ")
    return [x for x in got if x]


def check(name, d, send, want, *args, **kw):
    """The events, whatever frame each came in."""
    got = lists(name, d, send, *args, **kw)
    flat = ", ".join(got) if got is not None else None
    case(name, flat == ", ".join(want), f"{flat!r}, not {', '.join(want)!r}")


def same_frame(s, *steps):
    """Everything in one list: sent while the program waits for the answer to its last frame."""
    s.frame(answer=False)
    time.sleep(0.05 * SLOW)
    for step in steps:
        step()
    s.reply()


def group_keys():
    with workdir() as d:
        def held(s):
            for _ in range(20):
                s.press(38)
                s.frame()
            s.release(38)
        check("keys/held", d, held, ["+char a", "-char a"])

        got = lists("keys/one-frame", d, lambda s: same_frame(s, lambda: (s.press(38), s.release(38), s.press(39), s.release(39))))
        case("keys/one-frame", got == ["+char a, -char a, +char s, -char s"], got)

        codes = [c for c in KEYS if c != 24 and c not in (26, 40)]
        check("keys/every", d, lambda s: [(s.press(c), s.release(c), s.frame()) for c in codes],
              [x for c in codes for x in ("+" + NAMES[c], "-" + NAMES[c])])
        check("keys/unmapped", d, lambda s: (s.press(250), s.release(250)), ["+other 0", "-other 0"])
        check("keys/two-shifts", d, lambda s: (s.press(50, 62), s.release(50), s.frame(), s.release(62)), ["+shift", "-shift"])
        check("keys/shifted", d, lambda s: (s.press(50, 34), s.release(34, 50)), ["+shift", "+char å", "-char å", "-shift"])
        check("keys/release-alone", d, lambda s: s.release(38), [])

        def changed(s):
            s.keys[38] = ord("z")
            s.mapping()
            s.press(38)
            s.release(38)
        check("keys/map-before-a-press", d, changed, ["+char z", "-char z"])

        for kind in (0, 1):
            def changed_xkb(s):
                s.keys[38] = ord("z")
                s.mapping(xkb=2)  # another event of the extension: nothing to read
                s.mapping(xkb=kind)
                s.press(38)
                s.release(38)
            check(f"keys/map-by-xkb-{kind}", d, changed_xkb, ["+char z", "-char z"])

        def while_held(s):
            s.press(38)
            s.frame()
            s.frame()
            s.keys[38] = ord("z")
            s.mapping(0)  # the modifiers: nothing to read
            s.mapping()
            s.release(38)
            s.press(38)
            s.release(38)
        check("keys/map-while-held", d, while_held, ["+char a", "-char a", "+char z", "-char z"])

        def focus(s):
            s.press(38, 50)
            s.frame()
            s.event(10)
            s.event(10)
            s.release(38)
            s.event(9)
            s.press(39)
        got = lists("keys/focus", d, focus)
        flat = ", ".join(got or []).split(", ")
        case("keys/focus", flat[:2] == ["+char a", "+shift"] and sorted(flat[2:4]) == ["-char a", "-shift"] and flat[4:] == ["focus_lost", "+char s"], flat)

        check("keys/close", d, lambda s: (s.ask_close(), s.frame(), s.frame(), s.ask_close()), ["close_asked", "close_asked"])

        def flood(s):
            s.press(39)
            for i in range(2000):
                s.press(38)
                s.release(38)
            s.release(39)
            s.event(4, 1, 2, 2)
            s.event(5, 1, 2, 2)
            s.event(4, 4)
            s.event(6, 0, 3, 4)
            s.event(10)
            s.ask_close()
        got = lists("keys/flood", d, lambda s: same_frame(s, lambda: flood(s)))
        big = max((x.split(", ") for x in got or [""]), key=len)
        ups, downs = big.count("-char a"), big.count("+char a")
        case("keys/flood", 1000 < len(big) <= 1030 and downs == ups and big[0] == "+char s" and
             big[-4:] == ["-char s", "moved 3 4", "focus_lost", "close_asked"] and "+left 2 2" not in big and "-left 2 2" not in big,
             (len(big), downs, ups, big[:3], big[-6:]))

        # SC-004: what came before the frame's time is in that frame's list
        rounds = 500 if not EMULATED else 50
        late = []

        def just_before(s):
            for i in range(rounds):
                s.frame(answer=False)
                (s.press if i % 2 == 0 else s.release)(39)
                s.reply()
        r = session("keys/at-once", d, just_before, 16, 16, 1, 120, rounds + 5, what="blank times")
        if r:
            frame = 0
            for line in r.out[1:-1]:
                if line[0].isdigit():
                    frame = int(line.split()[0])
                elif line[1:] == "char s":
                    late.append(frame)
            # sent during frame i's wait or just after it: in list i, or in i + 1 when frame i had returned already
            bad = [i for i, f in enumerate(late, 1) if f not in (i, i + 1)]
            case("keys/at-once", len(late) == rounds and not bad, (len(late), bad[:5]))


def group_mouse():
    with workdir() as d:
        check("mouse/scale-1", d, lambda s: (s.event(4, 1, 5, 6), s.event(5, 1, 7, 8)), ["+left 5 6", "-left 7 8"])
        check("mouse/buttons", d, lambda s: [(s.event(4, b, 1, 1), s.event(5, b, 1, 1)) for b in (1, 2, 3, 8, 6)],
              ["+left 1 1", "-left 1 1", "+middle 1 1", "-middle 1 1", "+right 1 1", "-right 1 1"])
        check("mouse/wheel", d, lambda s: [(s.event(4, b), s.event(5, b)) for b in (4, 4, 5)], ["wheel 1", "wheel 1", "wheel -1"])
        check("mouse/scale-3", d, lambda s: [(s.event(4, 1, x, y), s.event(5, 1, x, y)) for x, y in ((0, 2), (3, 5), (59, 32), (60, 33), (-1, -3), (-4, 0))],
              [a + f"left {x} {y}" for x, y in ((0, 0), (1, 1), (19, 10), (20, 11), (-1, -1), (-2, 0)) for a in "+-"], 20, 11, 3, 120)

        def border(s):  # 20 x 10 at scale 2 in 50 x 30: 5 pixels of black on each side
            s.resize(50, 30)
            s.event(4, 1, 5, 5)
            s.event(5, 1, 4, 4)
            s.event(4, 1, 44, 24)
            s.event(5, 1, 45, 25)
        check("mouse/border", d, border, ["+left 0 0", "-left -1 -1", "+left 19 9", "-left 20 10"], 20, 10, 2, 120)

        def moves(s):
            for i in range(10):
                s.event(6, 0, i, 1)
            s.event(4, 1, 9, 1)
            for i in range(10):
                s.event(6, 0, 9, i)
            s.event(5, 1, 9, 9)
        got = lists("mouse/moves", d, lambda s: same_frame(s, lambda: moves(s)))
        case("mouse/moves", got == ["+left 9 1, moved 9 9, -left 9 9"], got)


# ---- record and replay ----

def replay(d, recording="r.jsonl"):
    e = {k: v for k, v in os.environ.items() if k != "DISPLAY"}
    start = time.time()
    p = subprocess.run([VO, "replay", recording], cwd=d, env=e, capture_output=True, text=True, timeout=60 * SLOW)
    return p.stdout.splitlines(), p.returncode, p.stderr, time.time() - start


def group_replay():
    with workdir() as d:
        rng = random.Random(167)
        for i in range(20 if not EMULATED else 3):
            def play(s):
                down = set()
                for _ in range(rng.randrange(5, 40)):
                    for _ in range(rng.randrange(4)):
                        c = rng.choice([c for c in KEYS if c not in (24, 26, 40)])
                        (s.release if c in down else s.press)(c)
                        down ^= {c}
                        s.event(6, 0, rng.randrange(-20, 60), rng.randrange(-20, 60))
                        s.event(rng.choice((4, 5)), rng.randrange(1, 6), rng.randrange(50), 3)
                        if rng.random() < 0.05:
                            s.event(10)
                            s.event(9)
                            down.clear()
                    s.frame()
                s.press(rng.choice((24, 40, 26)))
            r = session(f"replay/{i}", d, play, 20, 10, 2, 240, 100000, what="blank" if i % 3 else "", flags=("--record", "r.jsonl"))
            if r:
                out, status, err, _ = replay(d)
                case(f"replay/{i}", (out, status) == (r.out, r.status) and len(out) > 1, (r.status, status, r.out[-3:], out[-3:], err[-300:]))

        text = open(os.path.join(d, "main.vo")).read()
        r = session("replay/long", d, lambda s: None, 20, 10, 2, 20, 30, flags=("--record", "r.jsonl"))
        out, status, err, took = replay(d)
        case("replay/no-waiting", r and (out, status) == (r.out, r.status) and took < 1 * SLOW, (took, err))
        lines = open(os.path.join(d, "r.jsonl")).read().splitlines()
        want = zlib.crc32(struct.pack("<II", 20, 10) + b"".join(struct.pack("<I", 0xff000000 | p) for p in pattern(20, 10, 1)))
        case("replay/format", '{"v":1,"kind":"window","name":"open","result":"ok"}' in lines[1] and
             f'"kind":"window","name":"frame 1, checksum {want:08x}","result":"ok","value":""' in lines[2], lines[1:3])

        for label, args in (("no-display", {}), ):
            r = Run(d, None, 8, 8, 1, 60, 3, flags=("--record", "e.jsonl")).done()
            out, status, err, _ = replay(d, "e.jsonl")
            case(f"replay/{label}", (out, status) == (r.out, r.status) == (["err no_display"], 0), (r.out, out, err))
        r = session("replay/closed", d, lambda s: (s.frame(), s.destroy()), 8, 8, 1, 60, 30, flags=("--record", "e.jsonl"))
        out, status, err, _ = replay(d, "e.jsonl")
        case("replay/closed", r and (out, status) == (r.out, r.status) and "show err closed" in out, (out, err))

        session("replay/changed", d, lambda s: None, 20, 10, 2, 240, 5, flags=("--record", "r.jsonl"))
        with open(os.path.join(d, "main.vo"), "w") as f:
            f.write(text.replace("y % 256, n % 256)", "y % 256, n % 256 + 1)"))
        recorded = open(os.path.join(d, "r.jsonl")).read()
        out, status, err, _ = replay(d)
        case("replay/changed", "frame 1, checksum" in err and status not in (0, 70 + 1) and "frame 2" not in err, (status, err, len(recorded)))


# ---- a broken server ----

outcomes = collections.Counter()


def fuzz_one(server, d, seed):
    rng = random.Random(seed)
    hurt = rng.random() * 0.3
    begun = time.time()

    def change(b):
        if rng.random() >= hurt:
            return b
        b = bytearray(b)
        kind = rng.randrange(6)
        if kind == 0:
            b = b[:rng.randrange(len(b) + 1)]
        elif kind == 1:
            b += rng.randbytes(rng.choice((1, 4, 32, 5000)))
        elif kind == 2 and len(b) > 8:
            struct.pack_into("<I", b, 4, rng.choice((0, 1, 7, 0x3fff, 0x40000, 0x7fffffff, 0xffffffff)))
        elif kind == 3 and len(b) > 8:
            struct.pack_into("<H", b, 6, rng.choice((0, 1, 9, 10, 20, 0xffff)))
        else:
            for _ in range(rng.choice((1, 2, 8))):
                b[rng.randrange(len(b))] = rng.choice((0, 1, 0x7f, 0xff, rng.randrange(256)))
        return bytes(b)

    r = Run(d, server, rng.choice((1, 16, 300)), rng.choice((1, 16)), rng.choice((1, 3)), 240, 12, what="blank again fuzz")
    end = rng.randrange(1, 30)
    try:
        server.accept()
        server.conn.settimeout(0.5 * SLOW)
        server.change = change
        server.opened(rng.random() < 0.9)
        for n in range(end):
            for _ in range(rng.choice((0, 1, 5, 40))):
                code = rng.choice((2, 3, 4, 5, 6, 9, 10, 12, 17 if rng.random() < 0.02 else 2, 22, 33, 34, 35, rng.randrange(256)))
                if code == 35:
                    server.send(struct.pack("<BBHI24x", 35, 1, 0, rng.choice((0, 1, 3))) + b"\0" * rng.choice((0, 4, 12)))
                elif code == 34:
                    server.mapping(rng.randrange(3))
                elif code == 22:
                    server.resize(rng.choice((1, 48, 900)), rng.choice((1, 48, 300)))
                else:
                    server.event(code, rng.randrange(256), rng.randrange(-32768, 32768), rng.randrange(-32768, 32768))
            server.frame()
        if rng.random() < 0.1:  # endless data
            for _ in range(200):
                server.conn.sendall(rng.randbytes(65536))
    except (OSError, EOFError, Wrong, struct.error, ValueError, IndexError):
        pass
    server.change = lambda b: b
    server.end()
    # the program's next open_window is not answered: the listener closes it
    stop = threading.Event()

    def refuse():
        server.listener.settimeout(0.05)
        while not stop.is_set():
            try:
                server.listener.accept()[0].close()
            except OSError:
                pass
    t = threading.Thread(target=refuse)
    t.start()
    r.done(20)
    stop.set()
    t.join()
    server.listener.settimeout(15 * SLOW)
    bad = r.status != 0 or "KILLED" in r.err or "anitizer" in r.err or "runtime error" in r.err
    outcomes.update(x for x in r.out if x in ("open", "show err closed") or x.startswith("err"))
    return (seed, r.status, r.out[-3:], r.err[-1500:], round(time.time() - begun, 1)) if bad else None


def group_fuzz():
    def option(name, default):
        return int(sys.argv[sys.argv.index(name) + 1]) if name in sys.argv else default
    count, seed = option("--count", 200 if not EMULATED else 20), option("--seed", 1)
    jobs = 4 * (os.cpu_count() or 1)  # they mostly wait
    with workdir() as d:
        def lane(k):
            with Server() as s:
                return [x for x in (fuzz_one(s, d, n) for n in range(seed + k, seed + count, jobs)) if x]
        with ThreadPoolExecutor(jobs) as pool:
            bad = [x for xs in pool.map(lane, range(jobs)) for x in xs]
    case("fuzz", not bad, "\n".join(map(str, bad[:5])))
    print(f"window: {count} runs against a broken server, seeds {seed} to {seed + count - 1}, {len(bad)} bad; {dict(outcomes.most_common(6))}")


# ---- Xvfb ----

class Client:
    """A second client of a real server: reads the screen and presses keys (XTEST)."""

    def __init__(self, number):
        self.f = socket.socket(socket.AF_UNIX)
        self.f.settimeout(10)
        self.f.connect(f"/tmp/.X11-unix/X{number}")
        self.f.sendall(struct.pack("<BxHHHHxx", ord("l"), 11, 0, 0, 0))
        head = self.take(8)
        b = self.take(struct.unpack_from("<H", head, 6)[0] * 4)
        vendor = struct.unpack_from("<H", b, 16)[0]
        self.root = struct.unpack_from("<I", b, 32 + (vendor + 3) // 4 * 4 + 8 * b[21])[0]
        self.f.sendall(struct.pack("<BxHHxx", 98, 4, 5) + pad(b"XTEST"))
        self.xtest = self.reply()[9]

    def take(self, n):
        b = b""
        while len(b) < n:
            b += self.f.recv(n - len(b)) or (_ for _ in ()).throw(EOFError())
        return b

    def reply(self):
        while True:
            e = self.take(32)
            if e[0] == 1:
                return e + self.take(struct.unpack_from("<I", e, 4)[0] * 4)
            if e[0] == 0:
                raise OSError(f"X error {e[1]}")

    def children(self):
        self.f.sendall(struct.pack("<BxHI", 15, 2, self.root))
        r = self.reply()
        return struct.unpack_from(f"<{struct.unpack_from('<H', r, 16)[0]}I", r, 32)

    def place(self, w):
        self.f.sendall(struct.pack("<BxHI", 14, 2, w))
        return struct.unpack_from("<hhHH", self.reply(), 12)

    def image(self, x, y, w, h):
        self.f.sendall(struct.pack("<BBHIhhHHI", 73, 2, 5, self.root, x, y, w, h, 0xffffffff))
        return self.reply()[32:32 + w * h * 4]

    def focus(self, w):
        self.f.sendall(struct.pack("<BBHII", 42, 1, 3, w, 0) + struct.pack("<BxH", 43, 1))
        self.reply()

    def fake(self, kind, detail, x=0, y=0):
        self.f.sendall(struct.pack("<BBHBBxxIII", self.xtest, 2, 9, kind, detail, 0, 0, 0) + struct.pack("<IhhII", 0, x, y, 0, 0)[:12 + 4])
        self.f.sendall(struct.pack("<BxH", 43, 1))
        self.reply()


def start_xvfb():
    for n in random.sample(range(100, 999), 20):
        if os.path.exists(f"/tmp/.X11-unix/X{n}") or os.path.exists(f"/tmp/.X{n}-lock"):
            continue
        p = subprocess.Popen(["Xvfb", f":{n}", "-screen", "0", "1280x800x24", "-ac", "-nolisten", "tcp"], stderr=subprocess.DEVNULL)
        for _ in range(100):
            if p.poll() is not None:
                break
            try:
                return p, n, Client(n)
            except OSError:
                time.sleep(0.1)
        p.kill()
    return None


def group_xvfb():
    if not shutil.which("Xvfb"):
        print("window: left out the runs against Xvfb, which is not installed")
        return
    started = start_xvfb()
    if not started:
        case("xvfb/starts", False, "Xvfb does not start")
        return
    p, number, x = started

    class Display:
        pass
    display = Display()
    display.number = number

    def begin(*args, **kw):
        before = set(x.children())
        r = Run(d, display, *args, **kw)
        for _ in range(200 * SLOW):
            new = set(x.children()) - before
            if new:
                break
            time.sleep(0.02)
        w = new.pop()
        x.focus(w)
        time.sleep(0.2 * SLOW)
        return r, w

    try:
        with workdir() as d:
            still = GAME.replace("window.rgb(x % 256, y % 256, n % 256)", "window.rgb(x % 256, y % 256, 7)")
            with open(os.path.join(d, "main.vo"), "w") as f:
                f.write(still)
            r, w = begin(320, 180, 3, 60, 100000)
            px, py, pw, ph = x.place(w)
            got = x.image(px, py, pw, ph)
            same = b"".join(got[i:i + 3] + b"\0" for i in range(0, len(got), 4)) == expected(320, 180, 7, (960, 540), 3)
            case("xvfb/screen", (pw, ph) == (960, 540) and same, (px, py, pw, ph))
            # Another window on top, and gone again: the picture has not changed, so only Expose brings it back.
            top, cover = begin(200, 200, 1, 60, 100000, what="blank")
            covered = x.image(px, py, 8, 8) != got[:4 * 8] + got[pw * 4:pw * 4 + 4 * 8]
            x.fake(2, 24)
            top.done()
            x.fake(3, 24)
            time.sleep(0.2 * SLOW)
            case("xvfb/uncovered", x.image(px, py, pw, ph) == got, f"covered: {covered}")
            x.focus(w)
            time.sleep(0.2 * SLOW)
            x.fake(2, 38)
            time.sleep(1.2)
            x.fake(3, 38)
            x.fake(6, 0, px + 30, py + 60)
            x.fake(4, 1)
            x.fake(5, 1)
            time.sleep(0.2 * SLOW)
            x.fake(2, 24)
            r.done()
            x.fake(3, 24)
            flat = ", ".join(r.out).split(", ")
            keys = [e for e in flat if "char a" in e]
            case("xvfb/held", keys == ["+char a", "-char a"], r.out)
            case("xvfb/mouse", [e for e in flat if "left" in e] == ["+left 10 20", "-left 10 20"] and "moved 10 20" in flat, r.out)
            case("xvfb/status", r.status == 0 and "DISAGREE" not in " ".join(r.out), (r.status, r.err))

            if shutil.which("setxkbmap") and shutil.which("xkbcomp"):
                for when in ("before", "while"):
                    layout = lambda name: subprocess.run(["setxkbmap", "-display", f":{number}", name], capture_output=True, text=True)
                    layout("us")
                    if when == "before":
                        layout("se")
                    r, w = begin(16, 16, 1, 60, 100000, what="blank")
                    if when == "while":
                        layout("se")
                        time.sleep(0.3)
                    for code in (34, 50):
                        x.fake(2, code)
                    for code in (34, 50):
                        x.fake(3, code)
                    time.sleep(0.2 * SLOW)
                    x.fake(2, 24)
                    r.done()
                    x.fake(3, 24)
                    case(f"xvfb/swedish-{when}", ", ".join(r.out[1:-1]) == "+char å, +shift, -char å, -shift, +char q", r.out)
            else:
                print("window: setxkbmap is not here; no Swedish keyboard tried")
    finally:
        p.terminate()
        p.wait()


GROUPS = {"open": group_open, "frames": group_frames, "ends": group_ends, "keys": group_keys, "mouse": group_mouse, "replay": group_replay,
          "fuzz": group_fuzz, "xvfb": group_xvfb}


def main():
    names = [sys.argv[sys.argv.index("--group") + 1]] if "--group" in sys.argv else list(GROUPS)
    for name in names:
        GROUPS[name]()
    if failures:
        print(f"window: {len(failures)} of {cases} checks failed")
        sys.exit(1)
    print(f"window: {cases} checks passed ({', '.join(names)})")


if __name__ == "__main__":
    main()
