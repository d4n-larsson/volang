#!/usr/bin/env python3
"""Spec 088: the exported URL, base64url and UUID functions against Python.

  std_gaps.py [--quick] [--group NAME[,NAME]]

url        10,000 random texts (--quick 1,000): percent_encode and percent_encode_path equal
           urllib.parse.quote with safe "-._~" and "-._~:@", and percent_decode gives the text back (SC-002)
base64url  10,000 random byte strings: to_base64url equals urlsafe_b64encode without "=", and
           from_base64url gives the bytes back (SC-002)
uuid       1,000 uuid4() from one run: all distinct, version 4, variant 8-b
VO_BIN picks the binary (bin/vo).
"""
import base64
import json
import os
import random
import re
import subprocess
import sys
import tempfile
import urllib.parse

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")
SLOW = 20 if any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64", "instrumented")) else 1
QUICK = "--quick" in sys.argv

failures = []
cases = 0


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(name)
        print(f"FAIL {name}: {detail}"[:500])


def run(d, source, lines):
    with open(os.path.join(d, "p.vo"), "w") as f:
        f.write(source)
    with open(os.path.join(d, "in.txt"), "w") as f:
        f.write("".join(line + "\n" for line in lines))
    r = subprocess.run([VO, "run", "--timeout", str(300 * SLOW), "p.vo"], cwd=d, capture_output=True, text=True,
                       timeout=600 * SLOW)
    return r.returncode, r.stdout.split("\n"), r.stderr


def text(rnd):
    n = rnd.randrange(0, 24)
    out = []
    for _ in range(n):
        k = rnd.random()
        if k < 0.5:
            out.append(chr(rnd.randrange(32, 127)))
        elif k < 0.85:
            cp = rnd.randrange(0, 0x10000)
            while 0xD800 <= cp <= 0xDFFF:
                cp = rnd.randrange(0, 0x10000)
            out.append(chr(cp))
        else:
            out.append(chr(rnd.randrange(0x10000, 0x110000)))
    return "".join(out)


URL = """import std.fs;
import std.http;
import std.json;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let t = try json.as_text(try json.parse_json(line));
        let a = http.percent_encode(t);
        let b = http.percent_encode_path(t);
        print(a + " " + b + " " + str(http.percent_decode(a) == ok(t)) + " " + str(http.percent_decode(b) == ok(t)));
        return ok(true);
    });
    return ok();
}
"""


def group_url(d):
    rnd = random.Random(88)
    texts = [text(rnd) for _ in range(1000 if QUICK else 10000)]
    code, out, err = run(d, URL, [json.dumps(t) for t in texts])
    case("url/ran", code == 0, f"{code} {err[:300]}")
    for t, line in zip(texts, out):
        want = f"{urllib.parse.quote(t, safe='-._~')} {urllib.parse.quote(t, safe='-._~:@')} true true"
        if line != want:
            case(f"url/{t!r}", False, f"{line} != {want}")
            break
    else:
        case("url/all equal Python's and round-trip", len(out) >= len(texts), f"{len(out)} lines")


B64 = """import std.bytes;
import std.fs;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let b = try bytes.from_hex(line);
        let e = bytes.to_base64url(b);
        print(e + " " + str(bytes.from_base64url(e) == ok(b)));
        return ok(true);
    });
    return ok();
}
"""


def group_base64url(d):
    rnd = random.Random(89)
    data = [rnd.randbytes(rnd.randrange(0, 65)) for _ in range(1000 if QUICK else 10000)]
    code, out, err = run(d, B64, [b.hex() for b in data])
    case("base64url/ran", code == 0, f"{code} {err[:300]}")
    for b, line in zip(data, out):
        want = base64.urlsafe_b64encode(b).rstrip(b"=").decode() + " true"
        if line != want:
            case(f"base64url/{b.hex()}", False, f"{line} != {want}")
            break
    else:
        case("base64url/all equal Python's and round-trip", len(out) >= len(data), f"{len(out)} lines")


UUID = """import std.crypto;

fn main() uses console, entropy {
    for _ in 0..1000 {
        print(crypto.uuid4());
    }
}
"""


def group_uuid(d):
    code, out, err = run(d, UUID, [])
    ids = [x for x in out if x]
    case("uuid/ran", code == 0 and len(ids) == 1000, f"{code} {len(ids)} {err[:300]}")
    shape = re.compile(r"^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$")
    case("uuid/version 4 and variant", all(shape.match(x) for x in ids), [x for x in ids if not shape.match(x)][:3])
    case("uuid/all distinct", len(set(ids)) == len(ids))


GROUPS = {"url": group_url, "base64url": group_base64url, "uuid": group_uuid}


def main():
    args = sys.argv[1:]
    groups = args[args.index("--group") + 1].split(",") if "--group" in args else list(GROUPS)
    for g in groups:
        with tempfile.TemporaryDirectory() as d:
            GROUPS[g](d)
    print(f"std_gaps: {len(groups)} groups, {cases} cases, {len(failures)} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
