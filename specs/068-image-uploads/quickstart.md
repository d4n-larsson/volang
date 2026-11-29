# Quickstart: checking spec 068

Prerequisites: `make` has built `build/vo`; Pillow for the two Python checks
(`python3 -c "import PIL"`). Contracts: [std-image.md](contracts/std-image.md),
[std-web.md](contracts/std-web.md).

## 1. The image functions

```sh
make quick AREA=image
```

Expected: every case in `tests/cases/image/` passes. By hand:

```sh
cat > /tmp/fit.vo <<'EOF'
import std.bytes;
import std.crypto;
import std.fs;
import std.image;

fn main() -> result[void] uses file.read, file.write, console {
    let photo = try fs.read_bytes("tests/cases/image/files/good/photo_4000x3000_rot90_gps.jpg");
    let before = try image.image_info(photo);
    print(format("{} {} by {}, {} bytes", before.format, before.width, before.height, len(photo)));
    let small = try image.fit(photo, 512, 512, "jpeg");
    let after = try image.image_info(small);
    print(format("{} {} by {}, {} bytes", after.format, after.width, after.height, len(small)));
    print(bytes.to_hex(crypto.sha256(small)));
    try fs.write_bytes("/tmp/small.jpg", small);
    return ok();
}
EOF
bin/vo run /tmp/fit.vo
```

Expected: `jpeg 3000 by 4000` (the file stores 4000 by 3000 turned), then `jpeg 384 by 512`, then a
hash that is the same on every machine. `/tmp/small.jpg` opens upright in an image viewer;
`strings /tmp/small.jpg | grep -i -e exif -e gps` prints nothing.

Refusals, each a one-line `err`:

```sh
bin/vo run tests/cases/image/info.vo -- $PWD/tests/cases/image/files
```

Expected: one line per file: the good ones with format and size, then the kinds `unsupported_media`
(GIF, WebP, text, empty), `bad_image` (files cut inside the header), `image_too_large` (the 60000 by
60000 headers).

## 2. The same bytes on three platforms

```sh
make quick AREA=image ARCH=aarch64
make quick AREA=image ARCH=riscv64
```

Expected: pass, against the same expected output as step 1 (the hashes are in it).

## 3. Independent check and fuzzing

```sh
python3 tests/image_check.py            # every result opens in Pillow, size and mean color agree
python3 tests/image_check.py --speed    # 12 megapixels to 1024: under 1 s; info under 1 ms
python3 tests/image_fuzz.py --count 20000
make instrumented && VO_BIN=$PWD/build-instrumented/vo python3 tests/image_fuzz.py --count 20000
```

Expected: no failures, no sanitizer report. The gate runs the fuzzer with `--count 1000000`.

## 4. Upload and download through `std.web`

```sh
make quick AREA=web
cd examples/avatars && mkdir -p data && ../../bin/vo run src/main.vo &     # port 8080 must be free
curl -s -o /dev/null -w '%{http_code}\n' -X PUT --data-binary @../../tests/cases/image/files/good/photo_4000x3000_rot90_gps.jpg localhost:8080/users/7/avatar
curl -s -o /tmp/avatar.jpg -D - localhost:8080/users/7/avatar | grep -i -e '^HTTP' -e content-type -e nosniff
curl -s -X PUT --data-binary @../../README.md localhost:8080/users/7/avatar
head -c 6000000 /dev/zero | curl -s -o /dev/null -w '%{http_code}\n' -X PUT --data-binary @- localhost:8080/users/7/avatar
```

Expected: `200`; then `HTTP/1.1 200`, `Content-Type: image/jpeg`, `X-Content-Type-Options: nosniff`
and `/tmp/avatar.jpg` is the 384 by 512 picture; then a 415 problem saying the bytes are not an
image; then `413`.

## 5. Nothing else moved

```sh
make test
ls -l build/vo        # under 250 KB more than before the change
```

Expected: every existing `web`, `http` and `serve` case unchanged; `ref_examples.py` passes (the
reference is within its budget).
