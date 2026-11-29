#!/usr/bin/env python3
"""Spec 068: writes the image set of tests/cases/image/files (good/ and bad/). A developer script
(needs Pillow); the files are committed, so the tests themselves need nothing. Run it again only to
change the set: the golden cases hold a hash of every result.

Every good picture shows the same four quadrants (red, green / blue, yellow), so a turn or a mirror
shows, and so that every file should fit to nearly the same picture.
"""
import io, os, struct, zlib
from PIL import Image, ImageCms, PngImagePlugin

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "tests", "cases", "image", "files")
RED, GREEN, BLUE, YELLOW = (220, 40, 40), (40, 180, 60), (40, 60, 220), (230, 210, 50)


def quadrants(w, h, mode="RGB"):
    im = Image.new("RGB", (w, h))
    for (x, y, c) in [(0, 0, RED), (w // 2, 0, GREEN), (0, h // 2, BLUE), (w // 2, h // 2, YELLOW)]:
        im.paste(c, (x, y, x + (w + 1) // 2, y + (h + 1) // 2))
    return im.convert(mode) if mode != "RGB" else im


def put(kind, name, data):
    os.makedirs(os.path.join(OUT, kind), exist_ok=True)
    with open(os.path.join(OUT, kind, name), "wb") as f:
        f.write(data)


def saved(im, fmt, **kw):
    b = io.BytesIO()
    im.save(b, fmt, **kw)
    return b.getvalue()


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def png(w, h, color, depth, rows, interlace=0, extra=b"", idat=True):
    """A PNG written by hand: rows are the raw bytes of each row (of each pass when interlaced)."""
    raw = b"".join(b"\0" + r for r in rows)
    body = chunk(b"IDAT", zlib.compress(raw, 9)) if idat else chunk(b"IDAT", b"")
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, color, 0, 0, interlace))
            + extra + body + chunk(b"IEND", b""))


def exif_orientation(o, more=None):
    e = Image.Exif()
    e[0x0112] = o
    for k, v in (more or {}).items():
        e[k] = v
    return e


# The stored picture for each orientation is the inverse of what a viewer applies.
INVERSE = {1: None, 2: Image.FLIP_LEFT_RIGHT, 3: Image.ROTATE_180, 4: Image.FLIP_TOP_BOTTOM, 5: Image.TRANSPOSE,
           6: Image.ROTATE_90, 7: Image.TRANSVERSE, 8: Image.ROTATE_270}


def stored_for(im, o):
    return im if o == 1 else im.transpose(INVERSE[o])


def patched(data, marker, at, new):
    """data with the bytes `at` after the first FF `marker` replaced by new."""
    i = data.index(bytes([0xff, marker]))
    return data[:i + at] + new + data[i + at + len(new):]


def main():
    base = quadrants(64, 48)
    put("good", "jpeg_baseline.jpg", saved(base, "JPEG", quality=90))
    put("good", "jpeg_progressive.jpg", saved(base, "JPEG", quality=90, progressive=True))
    put("good", "jpeg_444.jpg", saved(base, "JPEG", quality=90, subsampling=0))
    put("good", "jpeg_gray.jpg", saved(base.convert("L"), "JPEG", quality=90))
    put("good", "jpeg_cmyk.jpg", saved(base.convert("CMYK"), "JPEG", quality=90))
    put("good", "jpeg_1x1.jpg", saved(Image.new("RGB", (1, 1), RED), "JPEG"))
    for o in range(1, 9):
        put("good", "orient_%d.jpg" % o, saved(stored_for(base, o), "JPEG", quality=90, exif=exif_orientation(o)))

    put("good", "png_rgb.png", saved(base, "PNG"))
    rgba = base.convert("RGBA")
    rgba.paste((0, 0, 0, 0), (32, 24, 64, 48))        # the yellow quadrant: transparent
    rgba.paste(GREEN + (128,), (32, 0, 64, 24))       # the green one: half
    put("good", "png_rgba.png", saved(rgba, "PNG"))
    put("good", "png_gray.png", saved(base.convert("L"), "PNG"))
    put("good", "png_gray_alpha.png", saved(rgba.convert("LA"), "PNG"))
    pal = base.convert("P", palette=Image.ADAPTIVE, colors=4)
    put("good", "png_palette.png", saved(pal, "PNG"))
    put("good", "png_palette_trns.png", saved(pal, "PNG", transparency=pal.getpixel((40, 30))))
    put("good", "png_1x1.png", saved(Image.new("RGB", (1, 1), BLUE), "PNG"))
    put("good", "png_tall_10000x3.png", saved(quadrants(10000, 3), "PNG"))
    put("good", "png_exif_6.png", saved(stored_for(base, 6), "PNG", exif=exif_orientation(6)))
    put("good", "png_animated.png", saved(base, "PNG", save_all=True, append_images=[base.transpose(Image.ROTATE_180)],
                                          duration=100))
    px = rgba.load()
    rows16 = [b"".join(struct.pack(">HHHH", *(v * 257 for v in px[x, y])) for x in range(64)) for y in range(48)]
    put("good", "png_16bit_rgba.png", png(64, 48, 6, 16, rows16))
    rgb = base.load()
    passes = [(0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2)]
    rows = [bytes(c for x in range(x0, 64, dx) for c in rgb[x, y]) for (x0, y0, dx, dy) in passes
            for y in range(y0, 48, dy)]
    put("good", "png_interlaced.png", png(64, 48, 2, 8, rows, interlace=1))
    info = PngImagePlugin.PngInfo()
    info.add_text("Comment", "PLANTED-TEXT")
    put("good", "png_text_trailer.png", saved(base, "PNG", pnginfo=info) + b"PLANTED-TRAILER")

    # One large file, as a phone writes it: stored on its side, with a position, a maker, a comment and
    # a color profile. Flat colors keep it small.
    photo = stored_for(quadrants(3000, 4000), 6)
    exif = exif_orientation(6, {0x010f: "PLANTED-CAMERA", 0x0131: "PLANTED-SOFTWARE"})
    gps = exif.get_ifd(0x8825)
    gps[1], gps[2], gps[3], gps[4] = "N", (59.0, 19.0, 46.0), "E", (18.0, 4.0, 7.0)
    icc = ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB")).tobytes()
    put("good", "photo_4000x3000_rot90_gps.jpg",
        saved(photo, "JPEG", quality=85, exif=exif, icc_profile=icc, comment=b"PLANTED-COMMENT"))

    jpg = saved(base, "JPEG", quality=90)
    pngb = saved(base, "PNG")
    # FF C0 (the frame header): length 2, precision 1, height 2, width 2.
    put("bad", "jpeg_60000x60000.jpg", patched(jpg, 0xc0, 5, struct.pack(">HH", 60000, 60000)))
    put("bad", "jpeg_16385x10.jpg", patched(jpg, 0xc0, 5, struct.pack(">HH", 10, 16385)))
    put("bad", "jpeg_arithmetic.jpg", patched(jpg, 0xc0, 1, b"\xc9"))
    put("bad", "jpeg_12bit.jpg", patched(jpg, 0xc0, 4, b"\x0c"))
    put("bad", "jpeg_cut_in_header.jpg", jpg[:20])
    put("bad", "jpeg_cut_at_half.jpg", jpg[:len(jpg) // 2])
    put("bad", "jpeg_byte_changed.jpg", jpg[:-40] + bytes([jpg[-40] ^ 0x55]) + jpg[-39:])
    put("bad", "png_60000x60000.png", png(60000, 60000, 2, 8, [], idat=False))
    put("bad", "png_6000x4000_16bit.png", png(6000, 4000, 6, 16, [], idat=False))
    put("bad", "png_5001x5000.png", png(5001, 5000, 2, 8, [], idat=False))
    put("bad", "png_cut_in_header.png", pngb[:20])
    put("bad", "png_cut_at_half.png", pngb[:len(pngb) // 2])
    put("bad", "png_byte_changed.png", pngb[:60] + bytes([pngb[60] ^ 0x55]) + pngb[61:])
    put("bad", "other.gif", saved(base, "GIF"))
    put("bad", "other.webp", b"RIFF\x1a\0\0\0WEBPVP8 \x0e\0\0\0" + b"\0" * 14)
    put("bad", "other.heic", b"\0\0\0\x18ftypheic\0\0\0\0mif1heic")
    put("bad", "other.avif", b"\0\0\0\x1cftypavif\0\0\0\0avifmif1miaf")
    put("bad", "other.bmp", saved(base, "BMP")[:200])
    put("bad", "other.tiff", saved(base, "TIFF")[:200])
    put("bad", "other.pdf", b"%PDF-1.7\n1 0 obj\n<< >>\nendobj\n")
    put("bad", "other.svg", b'<?xml version="1.0"?>\n<svg xmlns="http://www.w3.org/2000/svg" width="4" height="4"/>\n')
    put("bad", "other.txt", "not a picture: text\n".encode())
    put("bad", "other_empty.bin", b"")
    n = sum(len(fs) for _, _, fs in os.walk(OUT))
    size = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(OUT) for f in fs)
    print("make_test_images: %d files, %d bytes in %s" % (n, size, os.path.relpath(OUT, ROOT)))


if __name__ == "__main__":
    main()
