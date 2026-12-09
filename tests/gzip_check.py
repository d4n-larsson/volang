#!/usr/bin/env python3
"""Spec 085: std.bytes' from_gzip against Python's gzip.

  gzip_check.py                 every group (10,000 fuzz inputs)
  gzip_check.py --quick         every group, 1,000 fuzz inputs (part of `make test`)
  gzip_check.py --group NAME    one group: corpus, fuzz, bomb, speed

corpus  empty, 1 byte, text, 64 KiB lorem, 1 MiB JSON, 1 MiB random, at levels 1, 6, 9, with and
        without a stored name: each gives the original (SC-001)
fuzz    corpus members with bit flips, truncations, inserted and deleted bytes: every answer is the
        original's hash or `invalid gzip: ...`, and an `ok` is never wrong; a refusal of what Python
        reads only for the empty input (Python gives b"") or reserved header flags (SC-002)
bomb    1 GiB of zeros gzipped (about 1 MiB) with a maximum of 1 MiB: err within 1 s (SC-003)
speed   10 MB of JSON (level 6) within 1 s, start-up included (SC-004)
VO_BIN picks the binary (bin/vo), e.g. build-instrumented/vo.
"""
import base64
import gzip
import hashlib
import io
import json
import os
import random
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
SLOW = 20 if any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64", "instrumented")) else 1

PROGRAM = """import std.bytes;
import std.crypto;
import std.fs;

fn answer(line: str) -> str {
    let space = find(line, " ");
    match parse_int(slice(line, 0, space)) {
        case ok(max_bytes) {
            match bytes.from_base64(slice(line, space + 1, len(line))) {
                case ok(b) {
                    match bytes.from_gzip(b, max_bytes) {
                        case ok(out) {
                            return "ok " + bytes.to_hex(crypto.sha256(out));
                        }
                        case err(e) {
                            return e;
                        }
                    }
                }
                case err(e) {
                    return "test input: " + e;
                }
            }
        }
        case err(e) {
            return "test input: " + e;
        }
    }
}

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("inputs.txt", fn(line) {
        print(answer(line));
        return ok(true);
    });
    return ok();
}
"""

failures = []
cases = 0


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(f"{name}: {detail}")
        print(f"FAIL {name}: {detail}"[:400])


def gz(data, level=6, name=None):
    out = io.BytesIO()
    with gzip.GzipFile(filename=name or "", mode="wb", compresslevel=level, fileobj=out, mtime=0) as f:
        f.write(data)
    return out.getvalue()


def corpus_data():
    rnd = random.Random(85)
    lorem = (b"Lorem ipsum dolor sit amet, consectetur adipiscing elit. " * 1200)[:65536]
    rows = [{"id": i, "createdDateTime": "2026-12-09T08:%02d:00Z" % (i % 60), "content": "message %d" % i,
             "from": {"displayName": rnd.choice(["Ada", "Bo", "Cy"])}} for i in range(12000)]
    js = json.dumps(rows).encode()[:1 << 20]
    return {"empty": b"", "one byte": b"x", "hello": b"hello", "lorem 64 KiB": lorem, "json 1 MiB": js,
            "random 1 MiB": rnd.randbytes(1 << 20)}


def decode(d, inputs, timeout=600):
    """inputs: [(max_bytes, data)]. The program's answer lines, the exit code, stderr, the seconds taken."""
    with open(os.path.join(d, "inputs.txt"), "w") as f:
        for m, data in inputs:
            f.write(f"{m} {base64.b64encode(data).decode()}\n")
    t = time.monotonic()
    r = subprocess.run([VO, "run", "--timeout", str(300 * SLOW), "g.vo"], cwd=d, capture_output=True, text=True,
                       timeout=timeout * SLOW)
    return r.stdout.splitlines(), r.returncode, r.stderr, time.monotonic() - t


def sha(b):
    return "ok " + hashlib.sha256(b).hexdigest()


def group_corpus(d, quick):
    inputs, want, names = [], [], []
    for what, data in corpus_data().items():
        for level in (1, 6, 9):
            for name in (None, "f.txt"):
                inputs.append((len(data), gz(data, level, name)))
                want.append(sha(data))
                names.append(f"{what}, level {level}{', named' if name else ''}")
    out, code, err, _ = decode(d, inputs)
    case("corpus/exit", code == 0 and len(out) == len(inputs), f"{code} {len(out)} lines {err[:300]}")
    for n, w, o in zip(names, want, out):
        case(f"corpus/{n}", o == w, o[:120])


def mutate(rnd, b):
    b = bytearray(b)
    k = rnd.randrange(4)
    if k == 0 and b:
        for _ in range(rnd.randint(1, 4)):
            i = rnd.randrange(len(b))
            b[i] ^= 1 << rnd.randrange(8)
    elif k == 1:
        del b[rnd.randrange(len(b) + 1):]
    elif k == 2:
        b.insert(rnd.randrange(len(b) + 1), rnd.randrange(256))
    elif b:
        del b[rnd.randrange(len(b))]
    return bytes(b)


def group_fuzz(d, quick):
    rnd = random.Random(1)
    data = corpus_data()
    small = [gz(v[:4096], lv) for v in data.values() for lv in (1, 9)] + [gz(b"ab") + gz(b"cd")]
    count = 1000 if quick else 10000
    inputs = [(2 << 20, mutate(rnd, rnd.choice(small))) for _ in range(count)]
    out, code, err, _ = decode(d, inputs)
    case("fuzz/exit", code == 0 and len(out) == count, f"{code} {len(out)} lines {err[:300]}")
    stricter = 0
    for n, ((m, b), o) in enumerate(zip(inputs, out)):
        try:
            py = gzip.decompress(b)
        except Exception:
            py = None
        if o.startswith("ok "):
            case(f"fuzz/{n} ok is right", py is not None and len(py) <= m and o == sha(py), f"{o[:80]} input {b[:40].hex()}")
        else:
            case(f"fuzz/{n} answer is ok or invalid gzip", o.startswith("invalid gzip: "), o[:120])
            if py is not None:  # Python is laxer only for the empty input and reserved header flags
                stricter += 1
                lax = not b or o == "invalid gzip: the gzip file uses a method vo does not read"  # (flags, any member)
                case(f"fuzz/{n} refused only where Python is lax", lax, f"{o} input {b[:40].hex()}")
    print(f"  fuzz: {count} inputs, {stricter} refused that Python read (empty, or reserved header flags)")


def group_bomb(d, quick):
    cache = os.path.join(ROOT, "build", "gzip_bomb.gz")
    if not os.path.exists(cache):
        c = gzip.GzipFile(filename="", mode="wb", compresslevel=9, fileobj=open(cache, "wb"), mtime=0)
        zero = b"\0" * (1 << 24)
        for _ in range(64):
            c.write(zero)
        c.close()
    bomb = open(cache, "rb").read()
    out, code, err, took = decode(d, [(1 << 20, bomb)])
    case("bomb/refused", out == ["invalid gzip: more than 1048576 bytes"], f"{out[:1]} {err[:200]}")
    case("bomb/within 1 s", took < 1.0 * SLOW, f"{took:.2f} s ({len(bomb)} bytes in)")
    print(f"  bomb: {len(bomb)} bytes in, refused in {took:.2f} s")


def group_speed(d, quick):
    rnd = random.Random(2)
    rows = [{"id": i, "createdDateTime": "2026-12-09T08:%02d:00Z" % (i % 60), "content": "message number %d " % i * 3,
             "from": {"displayName": rnd.choice(["Ada", "Bo", "Cy"])}} for i in range(60000)]
    data = json.dumps(rows).encode()
    out, code, err, took = decode(d, [(16 << 20, gz(data))])
    limit = (2.0 if quick else 1.0) * SLOW
    case("speed/right", out == [sha(data)], f"{out[:1]} {err[:200]}")
    case(f"speed/within {limit:.0f} s", took < limit, f"{took:.2f} s for {len(data)} bytes")
    print(f"  speed: {len(data)} bytes of JSON in {took:.2f} s, start-up included")


GROUPS = {"corpus": group_corpus, "fuzz": group_fuzz, "bomb": group_bomb, "speed": group_speed}


def main():
    args = sys.argv[1:]
    quick = "--quick" in args
    groups = [args[args.index("--group") + 1]] if "--group" in args else list(GROUPS)
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, "g.vo"), "w") as f:
            f.write(PROGRAM)
        for g in groups:
            GROUPS[g](d, quick)
    print(f"gzip_check: {len(groups)} groups, {cases} cases, {len(failures)} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
