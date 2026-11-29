#!/usr/bin/env python3
"""Spec 068: std.image's results checked with an independent decoder (Pillow).

The golden cases of tests/cases/image hold the bytes of every result steady; this script checks that
they are the right picture. Every good file of tests/cases/image/files is fitted to three boxes as
JPEG and as PNG; each result must open in Pillow with the expected format and size, and be close to
Pillow's own reduction of the upright input (mean absolute difference per channel at most 2 for PNG
results; 10 for JPEG results, whose 4:2:0 color blurs the edges of a 20-pixel picture. A turned or
mirrored picture, or swapped channels, is above 30).
Transparent input: transparent stays transparent in PNG and is white in JPEG.

  image_check.py            the checks
  image_check.py --speed    SC-005 and SC-007 on the native build: a 12-megapixel JPEG fitted to
                            1024 by 1024 in under 1 s; info, and the refusal of a header over the
                            limits, under 1 ms each
Skipped (exit 0, with a line saying so) when Pillow is not installed.
"""
import os, subprocess, sys, tempfile, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN", os.path.join(ROOT, "build", "vo"))
FILES = os.path.join(ROOT, "tests", "cases", "image", "files")
BOXES = [(32, 32), (20, 40), (1000, 1000)]

PROGRAM = r"""import std.fs;
import std.image;

fn main() -> result[void] uses console, file.read, file.write {
    let dir = args()[0];
    let out = args()[1];
    let boxes = [[32, 32], [20, 40], [1000, 1000]];
    for e in try fs.list_dir(dir) {
        let b = try fs.read_bytes(dir + "/" + e.name);
        for i, box in boxes {
            for output in ["jpeg", "png"] {
                try fs.write_bytes(out + "/" + e.name + "." + str(i) + "." + output, try image.fit(b, box[0], box[1], output));
            }
        }
    }
    return ok();
}
"""

SPEED = r"""import std.fs;
import std.image;

fn main() -> result[void] uses console, file.read, clock {
    let b = try fs.read_bytes(args()[0]);
    let bomb = try fs.read_bytes(args()[1]);
    let t0 = now_ms();
    let small = try image.fit(b, 1024, 1024, "jpeg");
    let t1 = now_ms();
    var seen = 0;
    for _ in 0..1000 {
        let i = try image.image_info(b);
        set seen = seen + i.width;
    }
    let t2 = now_ms();
    for _ in 0..1000 {
        match image.image_info(bomb) {
            case ok(_) {
            }
            case err(_) {
                set seen = seen + 1;
            }
        }
    }
    let t3 = now_ms();
    if seen != 4001000 {
        return err("unexpected answers");
    }
    print(str(t1 - t0) + " " + str(t2 - t1) + " " + str(t3 - t2) + " " + str(len(small)));
    return ok();
}
"""


def run(program, args):
    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "main.vo")
        open(path, "w").write(program)
        p = subprocess.run([VO, "run", path, "--"] + args, capture_output=True, text=True, timeout=600, cwd=d)
        if p.returncode != 0:
            sys.exit("image_check: the vo program failed:\n" + p.stdout + p.stderr)
        return p.stdout


def expected_size(w, h, bw, bh):
    if w <= bw and h <= bh:
        return w, h
    if w * bh <= h * bw:
        return max(1, (w * bh + h // 2) // h), bh
    return bw, max(1, (h * bw + w // 2) // w)


def difference(a, b):
    """Mean absolute difference per channel of two images of one size and mode."""
    pa, pb = a.tobytes(), b.tobytes()
    return sum(abs(x - y) for x, y in zip(pa, pb)) / max(1, len(pa))


def checks():
    from PIL import Image, ImageOps
    problems, count = [], 0
    with tempfile.TemporaryDirectory() as out:
        run(PROGRAM, [os.path.join(FILES, "good"), out])
        for name in sorted(os.listdir(os.path.join(FILES, "good"))):
            src = Image.open(os.path.join(FILES, "good", name))
            src.load()
            upright = ImageOps.exif_transpose(src)
            alpha = upright.mode in ("RGBA", "LA", "PA") or "transparency" in upright.info
            ref = upright.convert("RGBA")
            for i, (bw, bh) in enumerate(BOXES):
                want = expected_size(ref.width, ref.height, bw, bh)
                small = ref if want == ref.size else ref.resize(want, Image.BOX, reducing_gap=None)
                for output in ("jpeg", "png"):
                    count += 1
                    tag = "%s to %dx%d as %s" % (name, bw, bh, output)
                    got = Image.open(os.path.join(out, "%s.%d.%s" % (name, i, output)))
                    got.load()
                    if got.format != output.upper() or got.size != want:
                        problems.append("%s: %s %s, expected %s %s" % (tag, got.format, got.size, output.upper(), want))
                        continue
                    if got.info.get("exif") or got.info.get("icc_profile") or len(got.info.get("comment", b"")):
                        problems.append("%s: the result carries metadata %s" % (tag, sorted(got.info)))
                    if output == "png":
                        if (got.mode == "RGBA") != alpha:
                            problems.append("%s: mode %s for an input %s transparency" % (tag, got.mode, "with" if alpha else "without"))
                        # compare premultiplied: the color under a transparent pixel is not part of the picture
                        a, b = got.convert("RGBA").convert("RGBa"), small.convert("RGBa")
                        limit = 2
                    else:
                        white = Image.new("RGBA", small.size, (255, 255, 255, 255))
                        a, b = got.convert("RGB"), Image.alpha_composite(white, small).convert("RGB")
                        limit = 10
                    d = difference(a, b)
                    if d > limit:
                        problems.append("%s: differs from Pillow's reduction by %.2f a channel (limit %d)" % (tag, d, limit))
    for p in problems:
        print("FAIL " + p)
    print("image_check: %d results, %d problems" % (count, len(problems)))
    return 1 if problems else 0


def speed():
    from PIL import Image
    if os.environ.get("VO_BIN", "").find("build-") >= 0:
        print("image_check --speed: skipped (not the native build)")
        return 0
    with tempfile.TemporaryDirectory() as d:
        im = Image.effect_noise((4000, 3000), 30).convert("RGB")
        grad = Image.linear_gradient("L").resize((4000, 3000))
        Image.merge("RGB", (grad, im.split()[1], grad.transpose(Image.ROTATE_90).resize((4000, 3000)))).save(
            os.path.join(d, "big.jpg"), quality=90)
        fit_ms, info_us, bomb_us, n = (int(x) for x in run(SPEED, [os.path.join(d, "big.jpg"), os.path.join(
            FILES, "bad", "jpeg_60000x60000.jpg")]).split())
    print("image_check --speed: fit of 12 megapixels to 1024 by 1024: %d ms (%d bytes); info: %d us; "
          "refusal of 60000 by 60000: %d us" % (fit_ms, n, info_us, bomb_us))
    return 0 if fit_ms < 1000 and info_us < 1000 and bomb_us < 1000 else 1


def main():
    try:
        import PIL  # noqa: F401
    except ImportError:
        print("image_check: skipped (Pillow is not installed: pip install pillow)")
        return 0
    return speed() if "--speed" in sys.argv else checks()


if __name__ == "__main__":
    sys.exit(main())
