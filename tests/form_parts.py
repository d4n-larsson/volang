#!/usr/bin/env python3
"""Spec 152: http.multipart and web.form_parts against another implementation, and with damaged bodies.

trip    1,000 random lists of parts: written by vo and read by Node (undici's FormData), and the other way; left out when
        there is no node
fuzz    10,000 mutated bodies: each gives parts or an err that begins with bad_request or unsupported_media
speed   16 MiB is split within 100 ms: one file, near-boundaries, and lines of CR; with --quick, which `make test` runs beside
        other scripts, within 1 s: that still finds a time that grows faster than the body

Usage: tests/form_parts.py [--quick] [--group NAME]    (VO_BIN names another build; SLOW=N allows N times the time)
"""
import base64
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN", os.path.join(ROOT, "bin", "vo"))
SLOW = float(os.environ.get("SLOW", "1"))

PROGRAM = """import std.bytes;
import std.fs;
import std.http;
import std.json;
import std.option;
import std.web;

record Item {
    name: str;
    file: str;
    has_file: bool;
    kind: str;
    body: str;
}

record Line {
    write: list[Item];
    kind: str;
    body: str;
}

fn b64(s: str) -> bytes {
    return value_or(bytes.from_base64(s), bytes.from_text(""));
}

fn part_of(i: Item) -> http.Part {
    var file: option.Option[str] = option.Option.none;
    if i.has_file {
        set file = option.Option.some(i.file);
    }
    return new http.Part { name: i.name, filename: file, content_type: i.kind, body: b64(i.body) };
}

fn item_of(p: http.Part) -> Item {
    let body = bytes.to_base64(p.body);
    match p.filename {
        case some(f) {
            return new Item { name: p.name, file: f, has_file: true, kind: p.content_type, body: body };
        }
        case none {
            return new Item { name: p.name, file: "", has_file: false, kind: p.content_type, body: body };
        }
    }
}

fn read(kind: str, body: bytes) -> result[list[http.Part]] {
    let r = web.request("POST", "/", "");
    push(r.headers, new http.Header { name: "Content-Type", value: kind });
    return web.form_parts(web.bytes_request(r, body));
}

fn main() -> result[void] uses console, clock, file.read("./") {
    if len(args()) > 0 {
        let body = try fs.read_bytes("body");
        var best = 1000000;
        var said = "";
        for _ in 0..5 {
            let start = now_ms();
            match read(args()[0], body) {
                case ok(parts) {
                    set said = "[" + join(map(parts, fn(p) => str(len(p.body))), ", ") + "]";
                }
                case err(m) {
                    set said = m;
                }
            }
            set best = min(best, now_ms() - start);
        }
        print(str(best) + " " + said);
        return ok();
    }
    try fs.each_line("inputs.txt", fn(text) {
        let line: Line = try json.from_json(try json.parse_json(text));
        if line.kind == "" {
            let made = http.multipart(map(line.write, part_of));
            print(made.content_type + "\\t" + bytes.to_base64(made.body));
        } else {
            match read(line.kind, b64(line.body)) {
                case ok(parts) {
                    print("ok " + json.encode(map(parts, item_of)));
                }
                case err(m) {
                    print("err " + m);
                }
            }
        }
        return ok(true);
    });
    return ok();
}
"""

# Each line is {items} to write or {kind, body} to read, as for the program above.
NODE = """
const rl = require("readline").createInterface({ input: process.stdin });
const queue = [];
rl.on("line", (l) => queue.push(JSON.parse(l)));
rl.on("close", async () => {
  for (const line of queue) {
    if (line.kind === "") {
      const f = new FormData();
      for (const i of line.write) {
        const b = Buffer.from(i.body, "base64");
        if (i.has_file) f.append(i.name, new File([b], i.file, { type: i.kind }));
        else f.append(i.name, b.toString("utf8"));
      }
      const r = new Response(f);
      console.log(r.headers.get("content-type") + "\\t" + Buffer.from(await r.arrayBuffer()).toString("base64"));
    } else {
      const f = await new Response(Buffer.from(line.body, "base64"), { headers: { "Content-Type": line.kind } }).formData();
      const out = [];
      for (const [name, v] of f) {
        if (typeof v === "string") out.push({ name, file: "", has_file: false, kind: "text/plain", body: Buffer.from(v).toString("base64") });
        else out.push({ name, file: v.name, has_file: true, kind: v.type, body: Buffer.from(await v.arrayBuffer()).toString("base64") });
      }
      console.log("ok " + JSON.stringify(out));
    }
  }
});
"""

failures = 0
cases = 0


def case(name, ok, detail=""):
    global failures, cases
    cases += 1
    if not ok:
        failures += 1
        print(f"FAIL {name}: {detail}"[:600])


def lines(d, inputs):
    text = "".join(json.dumps({"write": [], "kind": "", "body": "", **i}) + "\n" for i in inputs)
    with open(os.path.join(d, "inputs.txt"), "w") as f:
        f.write(text)
    return text


def vo(d, inputs):
    lines(d, inputs)
    r = subprocess.run([VO, "run", "--timeout", str(int(300 * SLOW)), "f.vo"], cwd=d, capture_output=True, text=True)
    out = r.stdout.split("\n")[:-1]
    case("the program ran", r.returncode == 0 and len(out) == len(inputs), f"{r.returncode} {len(out)} lines {r.stderr[:300]}")
    return out


def node(d, inputs):
    r = subprocess.run(["node", "-e", NODE], input=lines(d, inputs), capture_output=True, text=True)
    out = r.stdout.split("\n")[:-1]
    case("node ran", r.returncode == 0 and len(out) == len(inputs), f"{r.returncode} {len(out)} lines {r.stderr[-600:]}")
    return out


def b64(b):
    return base64.b64encode(b).decode()


def random_form(rnd):
    texts = ["a", "å", "\"", "\r\n", "%", ";", "=", "\\", " ", "--", "form-data", "日", "😀", "'", "\t", "x: y"]
    bodies = [b"\r\n", b"--", b"\r\n--", b"\r", b"\n", b"\0", b"\xff", b"Content-Disposition: form-data; name=\"x\"\r\n\r\n", b"abc"]

    def text(least=0):
        return "".join(rnd.choice(texts) for _ in range(rnd.randint(least, 5)))
    out = []
    for _ in range(rnd.randint(0, 6)):
        body = b"".join(rnd.choice(bodies) for _ in range(rnd.randint(0, 12)))
        if rnd.random() < 0.5:
            kind = rnd.choice(["image/png", "text/plain", "application/octet-stream"])
            out.append({"name": text(), "file": text(), "has_file": True, "kind": kind, "body": b64(body)})
        else:
            body = body.replace(b"\xff", b"")
            out.append({"name": text(), "file": "", "has_file": False, "kind": "text/plain", "body": b64(body)})
    return out


def normal(items):
    # %22, %0D and %0A stand for a character in a name, so a name that holds one of them as text does not come back;
    # random_form makes none. Node also turns a line break in a name or a text field into CRLF when it writes, as browsers do.
    def crlf(s):
        return s.replace("\r\n", "\n").replace("\r", "\n").replace("\n", "\r\n")
    # It leaves out an empty filename, which browsers do not.
    return [{**i, "name": crlf(i["name"]), "has_file": i["file"] != "", "body": i["body"] if i["has_file"] else b64(crlf(base64.b64decode(i["body"]).decode()).encode())}
            for i in items]


def group_trip(d, quick):
    if not shutil.which("node"):
        print("  trip: left out, there is no node")
        return
    rnd = random.Random(152)
    forms = [random_form(rnd) for _ in range(100 if quick else 1000)]
    writes = [{"write": f} for f in forms]
    for writer, reader, name in ((vo, node, "vo to node"), (node, vo, "node to vo")):
        made = [x.split("\t") for x in writer(d, writes)]
        got = reader(d, [{"kind": k, "body": b} for k, b in made])
        for n, (form, back) in enumerate(zip(forms, got)):
            want = normal(form) if writer is node else form
            read = json.loads(back[3:]) if back.startswith("ok ") else back
            case(f"{name}/{n}", read == want, f"\n  sent {want}\n  got  {read}")
    print(f"  trip: {len(forms)} forms each way")


def group_fuzz(d, quick):
    rnd = random.Random(1520)
    count = 1000 if quick else 10000
    made = [x.split("\t") for x in vo(d, [{"write": random_form(rnd)} for _ in range(200)])]
    pieces = [b"\r\n", b"--", b"\"", b";", b"=", b":", b"\r\n\r\n", b"\0", b"\xff", b"name", b"%22"]
    inputs = []
    for _ in range(count):
        kind, body = rnd.choice(made)
        b = bytearray(base64.b64decode(body))
        pieces_now = pieces + [b"\r\n--" + kind.split("=")[1].encode()]
        for _ in range(rnd.randint(1, 4)):
            at = rnd.randrange(len(b) + 1)
            how = rnd.randrange(5)
            if how == 0:
                b[at:at] = rnd.choice(pieces_now)
            elif how == 1:
                del b[at:at + rnd.randint(1, 30)]
            elif how == 2:
                del b[at:]
            elif how == 3:
                b[at:at + 1] = rnd.randbytes(1)
            else:
                kind = kind[:rnd.randrange(len(kind) + 1)] + rnd.choice(["", ";", "\"", "=", " ", "; boundary=x"])
        inputs.append({"kind": kind or "x", "body": b64(bytes(b))})
    good = 0
    for n, o in enumerate(vo(d, inputs)):
        good += o.startswith("ok ")
        case(f"fuzz/{n}", o.startswith(("ok ", "err bad_request: ", "err unsupported_media: ")), o)
    print(f"  fuzz: {count} bodies, {good} still read")


def group_speed(d, quick):
    size = 16 << 20
    head = b"--bbbbbbbbbbbbbbbbbbbb\r\nContent-Disposition: form-data; name=a\r\n\r\n"
    end = b"\r\n--bbbbbbbbbbbbbbbbbbbb--"
    room = size - len(head) - len(end)
    for name, unit in (("a file", bytes(range(256))), ("near-boundaries", b"\r\n--bbbbbbbbbbbbbbbbbbb"), ("CR", b"\r"), ("CRLF", b"\r\n")):
        with open(os.path.join(d, "body"), "wb") as f:
            f.write(head + (unit * (room // len(unit) + 1))[:room] + end)
        r = subprocess.run([VO, "run", "--timeout", "100", "f.vo", "--", "multipart/form-data; boundary=" + "b" * 20], cwd=d, capture_output=True, text=True)
        said = r.stdout.split(" ", 1)
        case(f"speed/{name} is right", len(said) == 2 and said[1].strip() == f"[{room}]", r.stdout[:200] + r.stderr[:300])
        if len(said) == 2:
            limit = (1000 if quick else 100) * SLOW
            case(f"speed/{name} within {limit:.0f} ms", int(said[0]) <= limit, said[0] + " ms")
            print(f"  speed: 16 MiB of {name} in {said[0]} ms")


GROUPS = {"trip": group_trip, "fuzz": group_fuzz, "speed": group_speed}


def main():
    args = sys.argv[1:]
    groups = [args[args.index("--group") + 1]] if "--group" in args else list(GROUPS)
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, "f.vo"), "w") as f:
            f.write(PROGRAM)
        for g in groups:
            GROUPS[g](d, "--quick" in args)
    print(f"form_parts: {len(groups)} groups, {cases} cases, {failures} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
