#!/usr/bin/env python3
"""Spec 167 SC-002 and SC-003: a game of ordinary size holds 60 frames a second, against Xvfb.

  window_speed.py [--quick]

SC-002  a 640 x 360 canvas at scale 2, filled, with 200 half-transparent sprites of 32 x 32: at most 25% of a core in
        the vo process
SC-003  over 600 frames, 99% of the shows return within 2 ms of their time
--quick runs 120 frames and asks for half a core and 90% (a smoke check on a busy machine). Needs an idle machine otherwise.
Native build (VO_BIN picks another). Left out where Xvfb is not installed.
"""
import os
import shutil
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import window  # noqa: E402  (tests/window.py: start_xvfb)

VO = os.environ.get("VO_BIN", os.path.join(window.ROOT, "build", "vo"))
QUICK = "--quick" in sys.argv
FRAMES = 120 if QUICK else 600

PROGRAM = """import std.time;
import std.window;

fn main() -> result[void] uses window, console, clock {
    return map_err(play(), window.window_error_text);
}

fn play() -> result[void, window.WindowError] uses window, console, clock {
    let w = try window.open_window("Speed", 640, 360, 2, 60);
    let c = window.new_canvas(640, 360);
    let sprite = window.new_canvas(32, 32);
    window.fill(sprite, 0x80FF8000);
    let times = new list[int];
    for n in 0..FRAMES {
        window.fill(c, window.rgb(32, 32, 64));
        for i in 0..200 {
            window.draw(c, sprite, (i * 37 + n) % 624, i * 53 % 344);
        }
        let events = try window.show(w, c);
        push(times, time.elapsed_us() + len(events) * 0);
    }
    for t in times {
        print(str(t));
    }
    return ok();
}
""".replace("FRAMES", str(FRAMES))


def main():
    started = shutil.which("Xvfb") and window.start_xvfb()
    if not started:
        print("window_speed: left out, Xvfb is not here")
        return 0
    p, number, _ = started
    try:
        with tempfile.TemporaryDirectory(prefix="vo-window-") as d:
            path = os.path.join(d, "main.vo")
            with open(path, "w") as f:
                f.write(PROGRAM)
            r, w = os.pipe()
            begun = time.time()
            pid = os.fork()
            if not pid:
                os.dup2(w, 1)
                os.execve(VO, [VO, "run", path], {**os.environ, "DISPLAY": f":{number}"})
            os.close(w)
            with os.fdopen(r) as f:
                times = [int(x) for x in f]
            _, status, usage = os.wait4(pid, 0)
            wall = time.time() - begun
    finally:
        p.terminate()
        p.wait()
    if status or len(times) != FRAMES:
        print(f"window_speed: FAILED, status {status}, {len(times)} frames")
        return 1
    share = (usage.ru_utime + usage.ru_stime) / wall * 100
    off = sorted(abs(b - a - 1e6 / 60) / 1000 for a, b in zip(times, times[1:]))
    within = sum(x <= 2 for x in off) / len(off) * 100
    ok = share <= (50 if QUICK else 25) and within >= (90 if QUICK else 99)
    print(f"window_speed: {share:.1f}% of a core; {within:.1f}% of {len(off)} shows within 2 ms (99% within {off[int(len(off) * 0.99)]:.2f} ms)"
          f"{'' if ok else ': FAILED'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
