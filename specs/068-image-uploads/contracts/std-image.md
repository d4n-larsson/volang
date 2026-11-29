# Contract: `std.image` (spec 068)

```text
export record ImageInfo { format: str; width: int; height: int; }

export fn image_info(b: bytes) -> result[ImageInfo]
export fn fit(b: bytes, max_w: int, max_h: int, output: str) -> result[bytes]
export fn content_type(name: str) -> result[str]       # "jpeg" -> "image/jpeg", "png" -> "image/png"
```

Names as built: `info` and `Info` are taken by `std.fs` (an exported name belongs to one module,
`tests/std_names.py`), and `format` is a builtin, so a parameter cannot have that name.

No effect. Equal arguments give equal results, byte for byte, on every platform and in every release
until the changelog says the encoding changed.

## `image_info`

- Reads the header only. `format` is `"jpeg"` or `"png"`; `width` and `height` are the picture as
  shown (an EXIF orientation of 5 to 8 swaps them).
- Errors: `unsupported_media`, `bad_image` (the header itself is cut off or damaged),
  `image_too_large`.

## `fit`

- `output` is `"jpeg"` or `"png"`; `max_w` and `max_h` are at least 1; otherwise `invalid`, before `b`
  is looked at.
- The result is the picture of `b`, upright, encoded as `output`:
  - not scaled when it is at most `max_w` by `max_h` as shown; otherwise scaled down, proportions
    kept, to the largest size that fits, each side at least 1 (4000 by 3000 into 512 by 512 is 512 by
    384); scaling is an area average;
  - 8 bits per channel; JPEG at quality 85, transparency flattened onto white; PNG as RGB, or RGBA
    when the input has transparency;
  - nothing of `b` but its pixels: no EXIF, comment, thumbnail, color profile or trailing bytes.
- Always encoded again, also when nothing was scaled.
- Errors: as `image_info`, plus `bad_image` for damage anywhere in the file. Never a partial picture.

## Accepted input

JPEG: baseline and progressive, color, grayscale, Adobe CMYK, 8 bits. PNG: every color type and bit
depth, interlaced or not; of an animated PNG the first frame. Everything else is `unsupported_media`,
including JPEG with arithmetic coding, lossless, hierarchical or 12-bit.

## Limits

16,384 pixels a side, 25,000,000 pixels, 256 MiB of working memory (about 4.5 bytes a pixel for a
phone JPEG, up to 12 for a 16-bit PNG). Over any: `image_too_large`, from the header, before
decoding. The working memory is outside `--max-memory` and is given back after each call.

## Errors

```text
unsupported_media: the bytes are a GIF image; send JPEG or PNG
unsupported_media: the bytes are not an image; send JPEG or PNG
unsupported_media: a JPEG of a kind that is not read (unsupported arithmetic coding); send an ordinary JPEG or PNG
bad_image: the JPEG is cut off or damaged (truncated input)
bad_image: the PNG is cut off or damaged (bad checksum)
image_too_large: 9000 by 9000 pixels; at most 25000000 pixels and 16384 a side
image_too_large: 6000 by 4000 pixels need 275 MiB to read; at most 256 MiB
image_too_large: the picture needs more than 256 MiB of working memory
invalid: max_w and max_h must be at least 1
invalid: format `webp` is not `jpeg` or `png`
```

Formats named in the first message: GIF, WebP, HEIC, AVIF, BMP, TIFF, PDF, SVG or XML. The text in
parentheses is the decoder's own word for what it met; the kind before the colon is the contract.

## Example

```text
import std.image;

fn avatar(upload: bytes) -> result[bytes] {
    return image.fit(upload, 512, 512, "jpeg");
}

fn small_enough(upload: bytes) -> result[bool] {
    let i = try image.image_info(upload);
    return ok(i.width <= 4096 and i.height <= 4096);
}
```

## Builtin (internal)

```text
__image(op: int, b: bytes, box: int) -> result[bytes]
    op 0: the header as 5 bytes: 1 jpeg | 2 png, width and height as shown (two bytes each, high first)
    op 1, 2: b as a JPEG, a PNG that fits box = max_w * 65536 + max_h (each 1 to 16384)
```

One builtin, not the two of research R9: a builtin takes at most three arguments, and there is no
signature code for `result[list[int]]`.
