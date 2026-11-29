#!/usr/bin/env python3
"""Spec 068 (FR-006, FR-018, SC-004): no bytes make std.image crash, hang or answer outside its contract.

Seeded mutations of the good files of tests/cases/image/files (bit flips, changed bytes, cuts, a
stretch repeated or dropped, two files spliced, lengths and sizes overwritten) are written in batches;
one vo program per batch calls info and fit on every file and prints one line for each. Every line
must be a result or an err of one of the documented kinds, and the program must exit 0 with nothing
on stderr (which is where a sanitizer of the instrumented build reports).

  image_fuzz.py [--count N] [--seed S]     N inputs (default 1,000,000: the gate's run; make test
                                           runs 20,000). VO_BIN selects the build.
"""
import argparse, os, random, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN", os.path.join(ROOT, "build", "vo"))
GOOD = os.path.join(ROOT, "tests", "cases", "image", "files", "good")
BATCH = 1000

PROGRAM = r"""import std.fs;
import std.image;

fn main() -> result[void] uses console, file.read {
    let dir = args()[0];
    for e in try fs.list_dir(dir) {
        let b = try fs.read_bytes(dir + "/" + e.name);
        var line = e.name;
        match image.image_info(b) {
            case ok(i) {
                set line = line + " info " + i.format;
            }
            case err(why) {
                set line = line + " " + slice(why, 0, find(why, ":"));
            }
        }
        for output in ["jpeg", "png"] {
            match image.fit(b, 32, 32, output) {
                case ok(r) {
                    match image.image_info(r) {
                        case ok(i) {
                            if i.format != output or i.width > 32 or i.height > 32 {
                                set line = line + " WRONG-RESULT";
                            } else {
                                set line = line + " fit";
                            }
                        }
                        case err(why) {
                            set line = line + " UNREADABLE-RESULT " + why;
                        }
                    }
                }
                case err(why) {
                    set line = line + " " + slice(why, 0, find(why, ":"));
                }
            }
        }
        print(line);
    }
    return ok();
}
"""
WORDS = {"info", "jpeg", "png", "fit", "unsupported_media", "bad_image", "image_too_large"}


def mutate(rng, files):
    b = bytearray(rng.choice(files))
    for _ in range(rng.choice([1, 1, 1, 2, 3, 6])):
        k = rng.random()
        if not b:
            break
        i = rng.randrange(len(b))
        if k < 0.30:
            b[i] ^= 1 << rng.randrange(8)
        elif k < 0.50:
            b[i] = rng.choice([0, 1, 0x7f, 0x80, 0xff, rng.randrange(256)])
        elif k < 0.60:
            del b[i:]
        elif k < 0.70:
            j = min(len(b), i + rng.randrange(1, 64))
            b[i:i] = b[i:j] * rng.randrange(1, 4)
        elif k < 0.80:
            del b[i:i + rng.randrange(1, 64)]
        elif k < 0.90:
            other = rng.choice(files)
            b[i:] = other[rng.randrange(len(other) + 1):]
        else:  # a 2- or 4-byte field: a length, a size, a count
            v = rng.choice([0, 1, 2, 0xff, 0x100, 0x3fff, 0x4000, 0x4001, 0x7fff, 0xffff, 0x7fffffff, 0xffffffff])
            n = rng.choice([2, 4])
            b[i:i + n] = (v & (256 ** n - 1)).to_bytes(n, rng.choice(["big", "little"]))
    return bytes(b[:1 << 20])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--count", type=int, default=1000000)
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args()
    rng = random.Random(a.seed)
    files = [open(os.path.join(GOOD, f), "rb").read() for f in sorted(os.listdir(GOOD))
             if os.path.getsize(os.path.join(GOOD, f)) < 20000]
    done, tally, problems = 0, {}, []
    with tempfile.TemporaryDirectory() as d:
        prog = os.path.join(d, "main.vo")
        open(prog, "w").write(PROGRAM)
        batch = os.path.join(d, "in")
        while done < a.count and not problems:
            n = min(BATCH, a.count - done)
            os.makedirs(batch)
            for i in range(n):
                open(os.path.join(batch, "%04d" % i), "wb").write(mutate(rng, files))
            p = subprocess.run([VO, "run", "--timeout", "600", prog, "--", batch], capture_output=True, text=True,
                               errors="replace", timeout=900, cwd=d)
            lines = p.stdout.splitlines()
            if p.returncode != 0 or p.stderr or len(lines) != n:
                keep = os.path.join(tempfile.gettempdir(), "image_fuzz_failure_%d" % a.seed)
                subprocess.run(["rm", "-rf", keep])
                os.rename(batch, keep)
                problems.append("batch at input %d (seed %d): exit %d, %d of %d lines; inputs kept in %s\n%s" % (
                    done, a.seed, p.returncode, len(lines), n, keep, (p.stderr or p.stdout)[-2000:]))
                break
            for line in lines:
                words = line.split()[1:]
                if len(words) not in (3, 4) or not set(words) <= WORDS:
                    problems.append("input %d of the batch at %d (seed %d): %s" % (int(line.split()[0]), done, a.seed, line))
                tally[" ".join(words[-2:])] = tally.get(" ".join(words[-2:]), 0) + 1
            subprocess.run(["rm", "-rf", batch])
            done += n
    for p in problems[:20]:
        print("FAIL " + p)
    print("image_fuzz: %d inputs, %d problems; fit as jpeg and png: %s" % (
        done, len(problems), ", ".join("%s %d" % kv for kv in sorted(tally.items(), key=lambda kv: -kv[1])[:6])))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
