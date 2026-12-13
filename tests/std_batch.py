#!/usr/bin/env python3
"""Spec 114: the first batch of shared std functions against independent sources.

  std_batch.py [--quick] [--group NAME[,NAME]]

html   10,000 random texts (--quick 1,000): html_unescape(html_escape(t)) is t and escape equals Python's
       replacements; every HTML 4 name decodes as Python's html.unescape does (SC-002)
text   is_letter against unicodedata on code points assigned in both versions; truncate and wrap
       stay within their width for random texts and widths
http   form_encode equals urlencode(quote_via=quote) and parses back; resolve_url equals urljoin
paths  relative(r, join(r, q)) is normalize(q); normalize, base, dir against posixpath; glob_match
       against a matcher of the spec's rules
dates  start_of/end_of against zoneinfo in three zones; business_days_between against a brute force
crypto (spec 116) sha1 and hmac_sha1 against hashlib and hmac; to_base32 against base64.b32encode
       without padding, and from_base32 back from it and from its lower case
VO_BIN picks the binary (bin/vo).
"""
import json
import os
import random
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN") or os.path.join(ROOT, "bin", "vo")
SLOW = 20 if any(a in os.environ.get("VO_BIN", "") for a in ("aarch64", "riscv64", "instrumented")) else 1
QUICK = "--quick" in sys.argv
N = 1000 if QUICK else 10000

failures = []
cases = 0


def case(name, ok, detail=""):
    global cases
    cases += 1
    if not ok:
        failures.append(name)
        print(f"FAIL {name}: {detail}"[:500])


def run(d, source, lines):
    """Runs source as p.vo in d with lines in in.txt; returns (code, stdout lines, stderr)."""
    with open(os.path.join(d, "p.vo"), "w") as f:
        f.write(source)
    with open(os.path.join(d, "in.txt"), "w") as f:
        f.write("".join(line + "\n" for line in lines))
    r = subprocess.run([VO, "run", "--timeout", str(300 * SLOW), "p.vo"], cwd=d, capture_output=True, text=True,
                       timeout=600 * SLOW)
    return r.returncode, r.stdout.split("\n"), r.stderr


def text(rnd, extra=""):
    """A random text: ASCII, the characters of extra, BMP and astral code points (no surrogates)."""
    out = []
    for _ in range(rnd.randrange(0, 24)):
        k = rnd.random()
        if extra and k < 0.15:
            out.append(rnd.choice(extra))
        elif k < 0.5:
            out.append(chr(rnd.randrange(32, 127)))
        elif k < 0.85:
            cp = rnd.randrange(0, 0x10000)
            while 0xD800 <= cp <= 0xDFFF:
                cp = rnd.randrange(0, 0x10000)
            out.append(chr(cp))
        else:
            out.append(chr(rnd.randrange(0x10000, 0x110000)))
    return "".join(out)


def decoded(line):
    """A line of 'JSON rest...' as [the JSON value, rest...]."""
    value, end = json.JSONDecoder().raw_decode(line)
    return [value] + line[end:].split()


def compare(group, inputs, out, want):
    """Checks out line by line against want(input); one failure per group is reported."""
    for t, line in zip(inputs, out):
        w = want(t)
        if line != w:
            case(f"{group}/{t!r}", False, f"{line!r} != {w!r}")
            return
    case(f"{group}/all {len(inputs)}", len(out) >= len(inputs), f"{len(out)} lines")


HTML = """import std.fs;
import std.json;
import std.text;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let t = try json.as_text(try json.parse_json(line));
        let e = text.html_escape(t);
        print(try json.write_json(json.to_json(e)) + " " + str(text.html_unescape(e) == t));
        return ok(true);
    });
    return ok();
}
"""

NAMES = """import std.fs;
import std.json;
import std.text;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(name) {
        print(try json.write_json(json.to_json(text.html_unescape("&" + name + ";"))));
        return ok(true);
    });
    return ok();
}
"""


def html_names():
    """The entity names of the generated block in std/text.vo."""
    import re
    src = open(os.path.join(ROOT, "std", "text.vo"), encoding="utf-8").read()
    block = src[src.index("# BEGIN generated"):src.index("# END generated")]
    return re.findall(r'case "([A-Za-z0-9]+)"', block)


def group_html(d):
    import html
    rnd = random.Random(114)
    texts = [text(rnd, "&<>\"'#;") for _ in range(N)]
    code, out, err = run(d, HTML, [json.dumps(t) for t in texts])
    case("html/ran", code == 0, f"{code} {err[:300]}")
    esc = lambda t: (t.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")
                     .replace("'", "&#39;"))
    compare("html/escape and round trip", texts, [decoded(line) for line in out if line],
            lambda t: [esc(t), "true"])
    names = html_names()
    case("html/253 names", len(names) == 253, len(names))
    code, out, err = run(d, NAMES, names)
    case("html/names ran", code == 0, f"{code} {err[:300]}")
    compare("html/names as Python decodes them", names, [json.loads(x) for x in out if x],
            lambda n: html.unescape("&" + n + ";"))


LETTERS = """import std.fs;
import std.text;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let c = value_or(parse_int(line), 65);
        print(str(text.is_letter(chr(c))));
        return ok(true);
    });
    return ok();
}
"""

COLUMNS = """import std.fs;
import std.json;
import std.text;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let j = try json.parse_json(line);
        let t = try json.text_field(j, "t");
        let w = try json.int_field(j, "w");
        let cut = text.truncate(t, w, "…");
        var ok_cut = text.display_width(cut) <= w;
        var ok_wrap = true;
        for l in text.wrap(t, w) {
            if text.display_width(l) > w and len(text.wrap(l, 1)) > 1 {
                set ok_wrap = false;
            }
        }
        var ok_join = true;
        let words = filter(split(t, " "), fn(x) => x != "");
        let plain = join(words, " ");
        if find(t, "\\n") < 0 and plain == text.squish(t) and all(words, fn(x) => text.display_width(x) <= w) {
            set ok_join = join(text.wrap(t, w), " ") == plain;
        }
        print(str(ok_cut) + " " + str(ok_wrap) + " " + str(ok_join));
        return ok(true);
    });
    return ok();
}
"""


def group_text(d):
    import unicodedata
    # is_letter against Python's unicodedata, on code points assigned in both Python's version and
    # Unicode 16 whose category did not change between them.
    u16 = {}
    path = os.path.join(ROOT, "build", "unicode-16.0.0", "extracted_DerivedGeneralCategory.txt")
    if not os.path.exists(path):  # fetched (and checked against its pinned hashes) by the tool, as text_width.py does
        subprocess.run([sys.executable, os.path.join(ROOT, "tools", "unicode_width.py"), "--check"], timeout=600)
    if not os.path.exists(path):
        print("std_batch: text/is_letter skipped: no Unicode data in build/unicode-16.0.0 (offline?)")
        open_lines = []
    else:
        open_lines = open(path, encoding="utf-8").read().split("\n")
    for line in open_lines:
        line = line.split("#")[0].strip()
        if not line:
            continue
        cps, cat = [x.strip() for x in line.split(";")[:2]]
        a, _, b = cps.partition("..")
        for c in range(int(a, 16), int(b or a, 16) + 1):
            u16[c] = cat
    pts = [c for c in range(0x110000) if not 0xD800 <= c <= 0xDFFF and u16.get(c, "Cn") != "Cn"
           and unicodedata.category(chr(c)) == u16[c]]
    if QUICK and pts:
        pts = random.Random(114).sample(pts, 20000)
    code, out, err = run(d, LETTERS, [str(c) for c in pts])
    case("text/letters ran", code == 0, f"{code} {err[:300]}")
    compare(f"text/is_letter (Unicode {unicodedata.unidata_version} and 16)", pts, out,
            lambda c: str(unicodedata.category(chr(c)).startswith("L")).lower())
    # truncate and wrap stay within their width; wrap's lines joined are the text squished
    rnd = random.Random(1142)
    items = [{"t": text(rnd, "  \u00a0日🇸🇪e\u0301"), "w": rnd.randrange(1, 41)} for _ in range(N)]
    code, out, err = run(d, COLUMNS, [json.dumps(x) for x in items])
    case("text/columns ran", code == 0, f"{code} {err[:300]}")
    compare("text/truncate and wrap within width", items, out, lambda x: "true true true")


FORMS = """import std.fs;
import std.http;
import std.json;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let pairs = new list[http.Pair];
        for p in try json.as_array(try json.parse_json(line)) {
            let kv = try json.as_array(p);
            push(pairs, new http.Pair { name: try json.as_text(kv[0]), value: try json.as_text(kv[1]) });
        }
        print(http.form_encode(pairs));
        return ok(true);
    });
    return ok();
}
"""

RESOLVE = """import std.fs;
import std.http;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let tab = find(line, " ");
        match http.resolve_url(slice(line, 0, tab), slice(line, tab + 1, len(line))) {
            case ok(u) {
                print(u);
            }
            case err(e) {
                print("err " + e);
            }
        }
        return ok(true);
    });
    return ok();
}
"""


def group_http(d):
    import urllib.parse
    rnd = random.Random(1143)
    lists = [[[text(rnd, "&=+ %"), text(rnd, "&=+ %")] for _ in range(rnd.randrange(0, 4))] for _ in range(N)]
    code, out, err = run(d, FORMS, [json.dumps(x) for x in lists])
    case("http/forms ran", code == 0, f"{code} {err[:300]}")
    enc = lambda x: urllib.parse.urlencode([tuple(p) for p in x], quote_via=urllib.parse.quote, safe="-._~")
    compare("http/form_encode as urlencode(quote_via=quote)", lists, out, enc)
    back = [urllib.parse.parse_qsl(line, keep_blank_values=True) for line in out[:len(lists)]]
    bad = [(x, b) for x, b in zip(lists, back) if [tuple(p) for p in x] != b]
    case("http/form_encode parses back", not bad, bad[:1])
    # resolve_url against urljoin. Differences, left out: urljoin keeps the "." and ".." segments of a
    # network-path reference ("//host/a/../b") and treats an inner "//" differently; RFC 3986 removes
    # dot segments there too (golden case library/http_helpers covers both).
    bases = ["https://a.example/x/y?q", "http://b.example/", "https://c.example/a/b/c/d;p?q",
             "http://d.example:8080/dir/", "https://e.example"]
    parts = ["g", "./g", "g/", "/g", "//h.example/g", "?y", "g?y", "g#s", "g?y#s", "..", "../", "../g",
             "../..", "../../g", "./", ".", "g/./h", "g/../h", "g;x=1/../y", "a/b/../../c", "../.."]
    refs = []
    for _ in range(200):
        refs.append((rnd.choice(bases), "".join(rnd.choice(parts) if i == 0 else "/" + rnd.choice(parts).lstrip("/")
                                                 for i in range(rnd.randrange(1, 3)))))
    refs = [(b, r) for b, r in refs if "//" not in r[1:] and not (r.startswith("//") and "." in r[2:].split("/", 1)[-1])]
    code, out, err = run(d, RESOLVE, [f"{b} {r}" for b, r in refs])
    case("http/resolve ran", code == 0, f"{code} {err[:300]}")
    compare("http/resolve_url as urljoin", refs, out, lambda br: urllib.parse.urljoin(*br))


PATHS = """import std.fs;
import std.path;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let parts = split(line, " ");
        let r = parts[0];
        let q = parts[1];
        let back = value_or(path.relative(r, path.join_path(r, q)), "ERR");
        print(back + " " + path.clean(q) + " " + path.clean(parts[2]) + " [" + path.base(parts[2]) + "] "
            + path.dir(parts[2]) + " " + str(path.glob_match(parts[3], parts[4])));
        return ok(true);
    });
    return ok();
}
"""


def glob_ref(pattern, p):
    """The spec's glob rules in Python: * and ? within a segment, a segment ** for zero or more segments."""
    import re

    def seg(pat, s):
        rx = "".join(".*" if c == "*" else "." if c == "?" else re.escape(c) for c in pat)
        return re.fullmatch(rx, s, re.S) is not None

    def segs(ps, ss):
        if not ps:
            return not ss
        if ps[0] == "**":
            return any(segs(ps[1:], ss[k:]) for k in range(len(ss) + 1))
        return bool(ss) and seg(ps[0], ss[0]) and segs(ps[1:], ss[1:])
    return segs(pattern.split("/"), p.split("/"))


def group_paths(d):
    import posixpath
    rnd = random.Random(1144)
    names = ["a", "b", "src", ".", "..", "x.c", "y.tar.gz", ".hidden"]
    pnames = ["a", "b", "src", "*", "?", "**", "x.*", "*.c", "?.c", "s*c"]

    def rel_path(k):
        return "/".join(rnd.choice([n for n in names if n not in ("..", "")]) for _ in range(k))

    def any_path():
        return ("/" if rnd.random() < 0.3 else "") + "/".join(rnd.choice(names) for _ in range(rnd.randrange(1, 5)))
    items = []
    for _ in range(N):
        r = ("/" if rnd.random() < 0.5 else "") + rel_path(rnd.randrange(1, 4))
        q = rel_path(rnd.randrange(1, 4))
        pat = "/".join(rnd.choice(pnames) for _ in range(rnd.randrange(1, 4)))
        target = "/".join(rnd.choice(["a", "b", "src", "x.c", "y.c", "sc", "src"]) for _ in range(rnd.randrange(1, 4)))
        items.append((r, q, any_path(), pat, target))
    code, out, err = run(d, PATHS, [" ".join(x) if all(" " not in y and y for y in x) else "" for x in items])

    def want(x):
        r, q, p, pat, target = x
        # posixpath.normpath keeps a leading "//" and ".." above the root of a rooted path; the spec's
        # clean does neither.
        clean = posixpath.normpath(p)
        if clean.startswith("//"):
            clean = "/" + clean.lstrip("/")
        if clean.startswith("/"):
            clean = "/" + "/".join(s for s in clean.split("/") if s and s != "..")
        return (f"{posixpath.normpath(q)} {posixpath.normpath(q)} {clean} [{posixpath.basename(p)}] "
                f"{posixpath.dirname(p) or '.'} {str(glob_ref(pat, target)).lower()}")
    case("paths/ran", code == 0, f"{code} {err[:300]}")
    keep = [(x, line) for x, line in zip(items, out) if all(" " not in y and y for y in x)]
    compare("paths/relative, clean, base, dir, glob_match", [x for x, _ in keep], [line for _, line in keep], want)


DATES = """import std.fs;
import std.time;

fn main() -> result[void] uses console, file.read("./") {
    let periods = [time.Period.day, time.Period.week, time.Period.month, time.Period.year];
    try fs.each_line("in.txt", fn(line) {
        let parts = split(line, " ");
        let z = try time.load_zone(parts[0]);
        let ms = try parse_int(parts[1]);
        let out = new list[str];
        for p in periods {
            push(out, str(time.start_of(ms, p, z)) + "," + str(time.end_of(ms, p, z)));
        }
        print(join(out, " "));
        return ok(true);
    });
    return ok();
}
"""

BUSINESS = """import std.fs;
import std.time;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let nums = new list[int];
        for w in split(line, " ") {
            push(nums, try parse_int(w));
        }
        print(str(time.business_days_between(nums[0], nums[1], slice(nums, 2, len(nums)))));
        return ok(true);
    });
    return ok();
}
"""


HTTP_DATES = """import std.fs;
import std.time;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let p = split(line, "|");
        let t = try parse_int(p[0]);
        let z = time.offset_zone(time.minutes(try parse_int(p[1])));
        let back = new list[str];
        for form in [p[2], p[3], p[4]] {
            push(back, str(value_or(time.parse_http_date(form), -1)));
        }
        print(time.http_date(t) + "|" + join(back, " ") + "|" + time.mail_date(t, z));
        return ok(true);
    });
    return ok();
}
"""


def http_forms(t):
    import datetime
    dt = datetime.datetime.fromtimestamp(t, datetime.timezone.utc)
    days = ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"]
    mon = dt.strftime("%b")
    imf = f"{days[dt.weekday()][:3]}, {dt.day:02} {mon} {dt.year:04} {dt:%H:%M:%S} GMT"
    rfc850 = f"{days[dt.weekday()]}, {dt.day:02}-{mon}-{dt.year % 100:02} {dt:%H:%M:%S} GMT"
    asctime = f"{days[dt.weekday()][:3]} {mon} {dt.day:2} {dt:%H:%M:%S} {dt.year:04}"
    return imf, rfc850, asctime


def group_http_dates(d):
    import datetime
    import email.utils
    rnd = random.Random(1171)
    items = []
    for _ in range(N):
        t = rnd.randrange(-2208988800, 4102444800)  # 1900 to 2100, whole seconds
        items.append((t, rnd.randrange(-12 * 60, 14 * 60 + 1)))
    lines = []
    for t, m in items:
        imf, rfc850, asctime = http_forms(t)
        lines.append(f"{t * 1000}|{m}|{imf}|{rfc850}|{asctime}")
    code, out, err = run(d, HTTP_DATES, lines)
    case("dates/http ran", code == 0, f"{code} {err[:300]}")

    def want(x):
        t, m = x
        year = datetime.datetime.fromtimestamp(t, datetime.timezone.utc).year
        # RFC 850's two-digit year reads back only within the pivot (1970-2069)
        r850 = t * 1000 if 1970 <= year <= 2069 else "?"
        tz = datetime.timezone(datetime.timedelta(minutes=m))
        mail = email.utils.format_datetime(datetime.datetime.fromtimestamp(t, tz))
        return f"{email.utils.formatdate(t, usegmt=True)}|{t * 1000} {r850} {t * 1000}|{mail}"
    got = []
    for x, line in zip(items, out):
        if "?" in want(x):
            parts = line.split("|")
            mid = parts[1].split(" ")
            line = f"{parts[0]}|{mid[0]} ? {mid[2]}|{parts[2]}"
        got.append(line)
    compare("dates/http_date, parse_http_date, mail_date as Python's email.utils", items, got, want)


def group_dates(d):
    group_http_dates(d)
    import datetime
    import zoneinfo
    rnd = random.Random(1147)
    zones = ["Europe/Stockholm", "America/Sao_Paulo", "Australia/Lord_Howe"]
    items = [(z, rnd.randrange(-631152000000, 2524608000000)) for z in zones for _ in range(50 if QUICK else 500)]

    def local_ms(z, y, m, day):
        # 00:00 local, or the first instant after a skipped midnight (Python's fold=0 maps a gap forward
        # by the gap; the instant of the jump is the earliest valid time at or after it)
        naive = datetime.datetime(y, m, day)
        t = naive.replace(tzinfo=z)
        back = t.astimezone(datetime.timezone.utc).astimezone(z).replace(tzinfo=None)
        if back != naive:  # inside a gap: find the jump by searching minute steps
            lo = int(t.timestamp()) - 7200
            while datetime.datetime.fromtimestamp(lo, z).replace(tzinfo=None) < naive:
                lo += 60
            return lo * 1000
        return int(t.timestamp() * 1000)

    def want(item):
        name, ms = item
        z = zoneinfo.ZoneInfo(name)
        t = datetime.datetime.fromtimestamp(ms / 1000, z)
        day = t.date()
        monday = day - datetime.timedelta(days=day.weekday())
        out = []
        for first, nxt in [(day, day + datetime.timedelta(days=1)), (monday, monday + datetime.timedelta(days=7)),
                           (day.replace(day=1), (day.replace(day=28) + datetime.timedelta(days=4)).replace(day=1)),
                           (day.replace(month=1, day=1), day.replace(year=day.year + 1, month=1, day=1))]:
            out.append(f"{local_ms(z, first.year, first.month, first.day)},{local_ms(z, nxt.year, nxt.month, nxt.day)}")
        return " ".join(out)
    code, out, err = run(d, DATES, [f"{z} {ms}" for z, ms in items])
    case("dates/periods ran", code == 0, f"{code} {err[:300]}")
    compare("dates/start_of and end_of as zoneinfo", items, out, want)
    day_ms = 86400000
    pairs = []
    for _ in range(N // 20):
        a = rnd.randrange(-3000, 30000) * day_ms
        b = a + rnd.randrange(-400, 400) * day_ms
        hol = [a + rnd.randrange(-10, 400) * day_ms for _ in range(rnd.randrange(0, 5))]
        pairs.append((a, b, hol))

    def brute(x):
        a, b, hol = x
        lo, hi, sign = (a, b, 1) if a <= b else (b, a, -1)
        n = sum(1 for t in range(lo, hi, day_ms)
                if datetime.datetime.fromtimestamp(t / 1000, datetime.timezone.utc).weekday() < 5 and t not in hol)
        return str(sign * n)
    code, out, err = run(d, BUSINESS, [" ".join(map(str, [a, b] + hol)) for a, b, hol in pairs])
    case("dates/business ran", code == 0, f"{code} {err[:300]}")
    compare("dates/business_days_between as a brute force", pairs, out, brute)


CRYPTO = """import std.bytes;
import std.crypto;
import std.fs;

fn hex(h: str) -> result[bytes] {
    # "-" stands for no bytes (an empty field cannot be split out)
    if h == "-" {
        return ok(bytes.from_text(""));
    }
    return bytes.from_hex(h);
}

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let parts = split(line, " ");
        let b = try hex(parts[0]);
        let k = try hex(parts[1]);
        let t = bytes.to_base32(b);
        print(bytes.to_hex(crypto.sha1(b)) + " " + bytes.to_hex(crypto.hmac_sha1(k, b)) + " [" + t + "] "
            + str(bytes.from_base32(t) == ok(b)) + " " + str(bytes.from_base32(lower(t)) == ok(b)));
        return ok(true);
    });
    return ok();
}
"""


def group_crypto(d):
    import base64
    import hashlib
    import hmac
    rnd = random.Random(116)
    items = [(rnd.randbytes(rnd.randrange(0, 301)), rnd.randbytes(rnd.randrange(0, 201))) for _ in range(N)]
    code, out, err = run(d, CRYPTO, [f"{b.hex() or '-'} {k.hex() or '-'}" for b, k in items])
    case("crypto/ran", code == 0, f"{code} {err[:300]}")

    def want(x):
        b, k = x
        return (hashlib.sha1(b).hexdigest() + " " + hmac.new(k, b, hashlib.sha1).hexdigest() + " ["
                + base64.b32encode(b).rstrip(b"=").decode() + "] true true")
    compare("crypto/sha1, hmac_sha1, base32 as Python's", items, out, want)


HELPERS = """import std.bytes;
import std.fs;
import std.json;
import std.math;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let p = split(line, " ");
        let b = value_or(bytes.from_hex(p[0]), bytes.from_text(""));
        let x = try parse_int(p[1]);
        let y = try parse_int(p[2]);
        let t = try json.as_text(try json.parse_json(join(slice(p, 3, len(p)), " ")));
        print(json.quote(bytes.to_text_lossy(b)) + " " + str(math.floor_div(x, y)) + " " + str(math.floor_mod(x, y)) + " "
            + json.quote(t));
        return ok(true);
    });
    return ok();
}
"""


WEBHOOK = """import std.bytes;
import std.fs;
import std.json;
import std.security;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let p = split(line, " ");
        let secret = try json.as_text(try json.parse_json(p[0]));
        let body = value_or(bytes.from_hex(p[2]), bytes.from_text(""));
        print(security.sign_webhook(secret, try parse_int(p[1]), body));
        return ok(true);
    });
    return ok();
}
"""


def group_webhooks(d):
    import hashlib
    import hmac
    rnd = random.Random(1173)
    items = [(text(rnd).replace(" ", "_"), rnd.randrange(0, 4102444800), rnd.randbytes(rnd.randrange(0, 200)))
             for _ in range(N // 5)]
    code, out, err = run(d, WEBHOOK, [f"{json.dumps(s)} {t} {b.hex() or '-'}" for s, t, b in items])
    case("helpers/webhooks ran", code == 0, f"{code} {err[:300]}")
    compare("helpers/sign_webhook as Python's hmac", items, out,
            lambda x: "sha256=" + hmac.new(x[0].encode(), f"{x[1]}.".encode() + x[2], hashlib.sha256).hexdigest())


def group_helpers(d):
    group_webhooks(d)
    rnd = random.Random(1172)
    pool = [b"\xff", b"\xc0\xaf", b"\xe2\x82", b"\xed\xa0\x80", b"\xf4\x90\x80\x80", b"\xe2\x82\xac", b"a", b"\xc3\xa9",
            b"\xf0\x9f\x98\x80", b"\xf0\x9f\x98", b"\x80", b"\xbf", b"\xe0\x80\xaf", b"\xf8\x88\x80\x80\x80"]
    items = []
    for _ in range(N):
        b = b"".join(rnd.choice(pool) if rnd.random() < 0.6 else bytes([rnd.randrange(256)]) for _ in range(rnd.randrange(0, 12)))
        x = rnd.choice([rnd.randrange(-1000, 1000), rnd.randrange(-2**62, 2**62)])
        y = rnd.choice([rnd.randrange(1, 50), -rnd.randrange(1, 50), rnd.randrange(-2**40, 2**40) or 1])
        t = text(rnd, "\"\\\n\t\x01\x7f")
        items.append((b, x, y, t))
    lines = [f"{b.hex() or '-'} {x} {y} {json.dumps(t)}" for b, x, y, t in items]
    code, out, err = run(d, HELPERS, lines)
    case("helpers/ran", code == 0, f"{code} {err[:300]}")

    def want(it):
        b, x, y, t = it
        return [b.decode("utf-8", "replace"), str(x // y), str(x % y), t]

    def got_of(line):
        dec = json.JSONDecoder()
        first, end = dec.raw_decode(line)
        rest = line[end + 1:].split(" ", 2)
        last, _ = dec.raw_decode(rest[2])
        return [first, rest[0], rest[1], last]
    compare("helpers/to_text_lossy, floor_div, floor_mod, quote as Python's", items,
            [got_of(line) for line in out if line], want)


CSV = """import std.csv;
import std.fs;
import std.json;

fn main() -> result[void] uses console, file.read("./") {
    try fs.each_line("in.txt", fn(line) {
        let j = try json.parse_json(line);
        let sep = try json.text_field(j, "sep");
        let table = new list[list[str]];
        for row in try json.as_array(try json.member(j, "rows")) {
            let cells = new list[str];
            for c in try json.as_array(row) {
                push(cells, try json.as_text(c));
            }
            push(table, cells);
        }
        let written = csv.write_csv(table, sep);
        print(json.quote(written) + " " + str(csv.parse_csv(written, sep) == ok(table)));
        return ok(true);
    });
    return ok();
}
"""


def group_csv(d):
    import csv as pycsv
    import io
    rnd = random.Random(1174)
    pool = ["a", "b c", "x,y", "x;y", 'say "hi"', "line\nbreak", "cr\rhere", "crlf\r\nx", "", " ", "åäö", "日本", '"', ",", ";"]
    items = []
    for _ in range(N // 2):
        sep = rnd.choice([",", ";"])
        rows = [[rnd.choice(pool) + rnd.choice(["", "1", "z"]) for _ in range(rnd.randrange(1, 5))]
                for _ in range(rnd.randrange(0, 5))]
        items.append((sep, rows))
    code, out, err = run(d, CSV, [json.dumps({"sep": s, "rows": r}) for s, r in items])
    case("csv/ran", code == 0, f"{code} {err[:300]}")

    def want(x):
        sep, rows = x
        buf = io.StringIO()
        w = pycsv.writer(buf, delimiter=sep, lineterminator="\r\n", quoting=pycsv.QUOTE_MINIMAL)
        for r in rows:
            w.writerow(r)
        return [buf.getvalue(), "true"]
    compare("csv/write as Python's csv, and parse reads it back", items, [decoded(line) for line in out if line], want)


GROUPS = {"html": group_html, "text": group_text, "http": group_http, "paths": group_paths, "dates": group_dates, "crypto": group_crypto, "helpers": group_helpers, "csv": group_csv}


def main():
    args = sys.argv[1:]
    groups = args[args.index("--group") + 1].split(",") if "--group" in args else list(GROUPS)
    for g in groups:
        with tempfile.TemporaryDirectory() as d:
            GROUPS[g](d)
    print(f"std_batch: {len(groups)} groups, {cases} cases, {len(failures)} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
