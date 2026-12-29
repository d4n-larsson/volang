#!/usr/bin/env python3
"""Spec 144: checks of native code that a golden case can't make.

  native.py            all of them (part of `make test`)
  native.py --values   only: tests/cases/run/native_values.out is what Python computes too

  encoder   the bytes of every machine instruction vo can write, against the assembler's, for x86-64 and
            ARM64 (x86-64 hosts)
  maps      while a program runs, no memory of its process is both writable and executable, and the
            native code is there
  refused   the tests/cases/run programs do the same where the system refuses to make memory executable
            (prctl PR_SET_MDWE, which children inherit; as systemd's MemoryDenyWriteExecute), in the
            interpreter; so does a server with workers; and a recording made with native code replays
            without it, and the other way round

The two checks of the process need vo to run directly: they are skipped under qemu, and `refused` on a
kernel without PR_SET_MDWE (before Linux 6.3).
"""
import concurrent.futures as cf
import ctypes
import glob
import os
import re
import struct
import signal
import socket
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN") or os.path.join(ROOT, "build", "vo")
CASES = os.path.join(ROOT, "tests", "cases", "run")
MACHINES = {62: "x86_64", 183: "aarch64", 243: "riscv64"}  # ELF e_machine
PR_SET_MDWE, PR_MDWE_REFUSE_EXEC_GAIN = 65, 1
LIBC = ctypes.CDLL(None, use_errno=True)
INT_MIN = -2**63
# A build that makes native code: that of x86-64, or of `make NATIVE=1`, and not that of `make NATIVE=0`.
BUILD = os.path.basename(os.path.dirname(os.path.realpath(VO)))
NATIVE = not BUILD.endswith("-interp") and (os.uname().machine == "x86_64" or BUILD == "build-native")


def direct():
    with open(VO, "rb") as f:
        return MACHINES.get(struct.unpack("<H", f.read(20)[18:])[0]) == os.uname().machine


def refuse():
    """In the child: no memory becomes executable from now on."""
    if LIBC.prctl(PR_SET_MDWE, PR_MDWE_REFUSE_EXEC_GAIN, 0, 0, 0):
        os._exit(99)


# ---- values ----

def quot(x, d):
    q = abs(x) // abs(d)
    return q if (x < 0) == (d < 0) else -q


def rem(x, d):
    return x - quot(x, d) * d


def order(a, b):
    tests = [a < b, a <= b, a > b, a >= b, a == b, a != b]
    return str(sum(1 << i for i, t in enumerate(tests) if t)) + "".join("01"[t] for t in tests)


def values_text():
    src = open(os.path.join(CASES, "native_values.vo"), encoding="utf-8").read()
    listed = src[src.index("return ["):]
    values = [INT_MIN if v == "int_min()" else int(v)
              for v in re.findall(r"int_min\(\)|-?\d+", listed[:listed.index("]")])]
    divisors = [int(d) for d in re.findall(r"str\(x / (-?\d+)\)", src)]
    against = re.findall(r"if x (<=|>=|==|!=|<|>) (-?\d+) {", src)
    assert len(values) == 26 and len(divisors) == 17 and len(against) == 54, "native_values.vo has changed shape"
    compare = {"<": int.__lt__, "<=": int.__le__, ">": int.__gt__, ">=": int.__ge__, "==": int.__eq__, "!=": int.__ne__}
    out = []
    for x in values:
        out.append(f"{x}:" + "".join(f" {quot(x, d)},{rem(x, d)}" for d in divisors if not (d == -1 and x == INT_MIN)))
        bits = sum(1 << i for i, (op, k) in enumerate(against) if compare[op](x, int(k)))
        out.append(f"  {bits} {order(x, 7)} {order(7, x)} {order(x, x)}")
    for x in values:
        out.append("".join(" -" if d in (0, -1) else f" {quot(x, d)},{rem(x, d)}" for d in values))
    for a, b in ((3037000499, 3037000499), (-3037000499, 3037000499), (2**32, 2**31 - 1), (1, 2**63 - 1), (0, INT_MIN)):
        out.append(f"{a * b} {a * b - 1} {-(a * b)}")
    out.append("3.75 3.25 0.875")
    low, edge, wide, seven = -129, -128, -2**31, -7  # by_const
    for x in values:
        bits = sum(1 << i for i, t in enumerate(f(x, k) for k in (low, edge, wide) for f in compare.values()) if t)
        line = str(bits) + "".join(f" {quot(x, k)},{rem(x, k)}" for k in (low, wide, seven))
        if -4294967296 < x < 4294967296:
            line += "".join(f" {x + k},{x - k},{x * k}" for k in (low, wide))
        out.append(line)
    floats = [float("nan"), float("inf"), float("-inf"), 0.0, -0.0, 1.5, -1.5, 9007199254740993.0]
    for a in floats:
        line = ""
        for b in floats:
            tests = [a < b, a <= b, a > b, a >= b]
            line += f" {sum(1 << i for i, t in enumerate(tests) if t)}" + "".join("01"[t] for t in tests + [-a < b])
        out.append(line)
    return "\n".join(out) + "\n"


def check_values():
    with open(os.path.join(CASES, "native_values.out"), encoding="utf-8") as f:
        have = f.read().splitlines()
    want = values_text().splitlines()
    for i, (a, b) in enumerate(zip(want, have)):
        if a != b:
            return [f"values: line {i + 1} of native_values.out\n  Python: {a}\n  case:   {b}"]
    return [] if len(want) == len(have) else [f"values: {len(have)} lines, {len(want)} from Python"]


# ---- the encoder ----

def disassembled(raw, d):
    """The instructions of raw, one text per 64-byte block, without addresses and padding."""
    path = os.path.join(d, "code.bin")
    with open(path, "wb") as f:
        f.write(raw)
    text = subprocess.run(["objdump", "-D", "-b", "binary", "-m", "i386:x86-64", "-M", "intel", "--no-show-raw-insn", path],
                          capture_output=True, text=True, check=True).stdout
    blocks = {}
    for line in text.splitlines():
        m = re.match(r"\s*([0-9a-f]+):\s+(.*)", line)
        if not m or m[2].strip() in ("nop", "int3"):
            continue
        at, ins = int(m[1], 16), re.sub(r"\s+", " ", m[2]).strip().replace("+0x0]", "]")
        jump = re.match(r"(j\w+) (0x[0-9a-f]+)$", ins)
        if jump:  # as a distance from the block's start
            ins = f"{jump[1]} {(int(jump[2], 16) - at // 64 * 64) % 2**64:x}"
        blocks.setdefault(at // 64, []).append(ins)
    return blocks


def check_encoder_aarch64():
    """Each instruction has one encoding, so the bytes are compared."""
    cross = "aarch64-linux-gnu-"
    with tempfile.TemporaryDirectory() as d:
        exe, asm, obj = (os.path.join(d, n) for n in ("emit", "text.s", "text.o"))
        subprocess.run([cross + "gcc", "-std=gnu11", "-O1", "-w", "-static", "-I", os.path.join(ROOT, "src"), "-o", exe,
                        os.path.join(ROOT, "tests", "native", "encoder_aarch64.c")], check=True)
        out = subprocess.run(["qemu-aarch64", exe], capture_output=True, text=True, check=True).stdout
        forms = [line.split("\t") for line in out.splitlines()]
        with open(asm, "w", encoding="utf-8") as f:
            f.writelines(f".p2align 6, 0xCC\n{text}\n" for _, text in forms)
            f.write(".p2align 6, 0xCC\n")
        subprocess.run([cross + "as", "-o", obj, asm], check=True)
        subprocess.run([cross + "objcopy", "-O", "binary", "-j", ".text", obj, obj + ".bin"], check=True)
        with open(obj + ".bin", "rb") as f:
            want = f.read()
    blocks = [want[i:i + 64] for i in range(0, len(want), 64)]
    if len(blocks) != len(forms):
        return [f"encoder, ARM64: {len(blocks)} blocks for {len(forms)} forms"], len(forms)
    bad = [f"encoder, ARM64: `{text}` is {hexed}, not {block.hex()}" for (hexed, text), block in zip(forms, blocks)
           if bytes.fromhex(hexed).ljust(64, b"\xCC") != block]
    return bad[:20], len(forms)


def check_encoder():
    with tempfile.TemporaryDirectory() as d:
        exe, asm, obj = (os.path.join(d, n) for n in ("emit", "text.s", "text.o"))
        subprocess.run(["gcc", "-std=gnu11", "-O1", "-w", "-I", os.path.join(ROOT, "src"), "-o", exe,
                        os.path.join(ROOT, "tests", "native", "encoder_x86_64.c")], check=True)
        forms = [line.split("\t") for line in subprocess.run([exe], capture_output=True, text=True, check=True).stdout.splitlines()]
        with open(asm, "w", encoding="utf-8") as f:
            f.write(".intel_syntax noprefix\n.skip 0x1000, 0xCC\n")  # (room for jumps backwards)
            f.writelines(f".p2align 6, 0xCC\n{text}\n" for _, text in forms)
            f.write(".p2align 6, 0xCC\n.skip 0x1000, 0xCC\n")
        subprocess.run(["as", "--64", "-o", obj, asm], check=True)
        subprocess.run(["objcopy", "-O", "binary", "-j", ".text", obj, obj + ".bin"], check=True)
        with open(obj + ".bin", "rb") as f:
            want = disassembled(f.read(), d)
        have = disassembled(b"\xCC" * 0x1000 + b"".join(bytes.fromhex(h).ljust(64, b"\xCC") for h, _ in forms), d)
    bad = [f"encoder: `{text}` is {hexed}: {have.get(i + 64)}, not {want.get(i + 64)}"
           for i, (hexed, text) in enumerate(forms) if not want.get(i + 64) or have.get(i + 64) != want[i + 64]]
    return bad[:20], len(forms)


# ---- the process ----

LOOP = """fn main() uses console {
    var x = 1;
    while x > 0 {
        set x = x % 1000 + 1;
    }
    print(str(x));
}
"""


def maps_of(preexec=None):
    """The (address, permissions, name) of each mapping of a vo that has been running a loop."""
    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "loop.vo")
        with open(path, "w", encoding="utf-8") as f:
            f.write(LOOP)
        p = subprocess.Popen([VO, "run", "--timeout", "0", path], stdout=subprocess.DEVNULL, preexec_fn=preexec)
        try:
            cpu = 0
            while cpu < 5 and p.poll() is None:  # 50 ms of processor time: past the start on any machine
                time.sleep(0.02)
                with open(f"/proc/{p.pid}/stat", encoding="ascii") as f:
                    cpu = int(f.read().rsplit(")", 1)[1].split()[11])
            if p.poll() is not None:
                return []  # (it crashed)
            with open(f"/proc/{p.pid}/maps", encoding="utf-8") as f:
                return [(w[0], w[1], w[5] if len(w) > 5 else "") for w in (line.split() for line in f)]
        finally:
            p.kill()
            p.wait()


def generated(maps):
    """The executable mappings that aren't of a file or the kernel's: native code."""
    return [m for m in maps if "x" in m[1] and not m[2]]


def check_maps():
    maps = maps_of()
    if not any("x" in m[1] for m in maps):
        return ["maps: the process has no executable memory at all: the check looked at the wrong thing"]
    bad = [f"maps: {m[0]} {m[1]} {m[2]} is writable and executable" for m in maps if "w" in m[1] and "x" in m[1]]
    if len(generated(maps)) != NATIVE:
        bad.append(f"maps: {len(generated(maps))} mappings of native code, not {int(NATIVE)}")
    return bad


def outcome(cmd, preexec):
    with tempfile.TemporaryDirectory() as d:
        p = subprocess.run(cmd, cwd=d, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           preexec_fn=preexec, timeout=120)
    times = re.compile(rb"([ (])\d+ms\)")
    return p.returncode, times.sub(rb"\1ms)", p.stdout), times.sub(rb"\1ms)", p.stderr)


def check_refused():
    def one(path):
        base = path[:-3]
        cmd = "run {}"
        if os.path.exists(base + ".cmd"):
            with open(base + ".cmd", encoding="utf-8") as f:
                cmd = f.read().strip()
        cmd = [VO] + cmd.replace("{dir}", CASES).replace("{}", path).split()
        plain, refused = outcome(cmd, None), outcome(cmd, refuse)
        if os.path.exists(base + ".skip-out"):  # (depends on the clock)
            plain, refused = plain[::2], refused[::2]
        if plain == refused:
            return None
        return f"refused: {os.path.basename(base)} differs: exit {refused[0]} for {plain[0]}\n" + \
            refused[-1].decode("utf-8", "replace")[:400]

    # (a time limit takes its whole time, twice; one case of it is enough)
    paths = [p for p in sorted(glob.glob(os.path.join(CASES, "*.vo")))
             if not os.path.basename(p).startswith("timeout") or p.endswith("timeout_in_tight_loop.vo")]
    with cf.ThreadPoolExecutor(max_workers=int(os.environ.get("VO_JOBS") or os.cpu_count() or 1)) as pool:
        return [f for f in pool.map(one, paths) if f], len(paths)


SERVER = """import std.http;

fn setup() -> result[int] {
    return ok(3);
}

fn handle(state: int, r: http.Request) -> http.Response {
    var sum = 0;
    for i in 0..1000 {
        set sum = sum + i % state;
    }
    return new http.Response { status: 200, headers: new list[http.Header], body: r.path + " " + str(sum) };
}

fn main() -> result[void] uses console, serve("PORT") {
    try http.serve_workers("PORT", 2, setup, handle);
    return ok();
}
"""


def check_refused_server():
    """A server with workers answers where executable memory is refused, from the interpreter."""
    with tempfile.TemporaryDirectory() as d, socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
        s.close()
        path = os.path.join(d, "main.vo")
        with open(path, "w", encoding="utf-8") as f:
            f.write(SERVER.replace("PORT", str(port)))
        with open(os.path.join(d, "log"), "w+b") as log:
            p = subprocess.Popen([VO, "run", path], stdout=log, stderr=log, preexec_fn=refuse)
            try:
                bad = []
                for i in range(8):
                    answer = b""
                    for _ in range(500):  # (until it listens)
                        try:
                            with socket.create_connection(("127.0.0.1", port), timeout=10) as c:
                                c.sendall(b"GET /%d HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n" % i)
                                while more := c.recv(65536):
                                    answer += more
                            break
                        except ConnectionRefusedError:
                            if p.poll() is not None:
                                break
                            time.sleep(0.02)
                    if not answer.endswith(b"\r\n\r\n/%d 999" % i):
                        bad.append(f"refused server: /{i} answered {answer[-200:]!r}")
                        break
                p.send_signal(signal.SIGTERM)
                if p.wait(30) != 0:
                    bad.append(f"refused server: exit {p.returncode}")
                if bad:
                    log.seek(0)
                    bad.append(log.read().decode("utf-8", "replace")[-400:])
                return bad
            finally:
                p.kill()
                p.wait()


RECORDED = """fn main() uses console, input, random, clock {
    var sum = 0;
    for i in 0..1000 {
        set sum = sum * 31 % 1009 + random_int(1, 6);
    }
    print(str(sum) + " " + str(now_ms()) + " " + read_all());
    print(str(sum / (sum - sum)));
}
"""


def check_recordings():
    """A recording made with native code replays without it, and the other way round."""
    bad = []
    with tempfile.TemporaryDirectory() as d:
        def vo(args, preexec):
            p = subprocess.run([VO, *args], cwd=d, input=b"some text", capture_output=True, preexec_fn=preexec, timeout=60)
            return p.returncode, p.stdout, p.stderr
        with open(os.path.join(d, "main.vo"), "w", encoding="utf-8") as f:
            f.write(RECORDED)
        for name, first, then in (("native", None, refuse), ("refused", refuse, None)):
            made = vo(["run", "--record", name + ".jsonl", "main.vo"], first)
            again = vo(["replay", name + ".jsonl"], then)
            if made[0] != 70 or b"R0002" not in made[2] or b"some text" not in made[1]:
                bad.append(f"recordings: the program ended otherwise than it should: {made}")
            elif made[:2] != again[:2] or b"R0002" not in again[2]:
                bad.append(f"recordings: made {name}: {made}, replayed: {again}")
    return bad


def main():
    failures = check_values()
    said = ["values"]
    if "--values" not in sys.argv[1:]:
        if os.uname().machine == "x86_64":
            more, n = check_encoder()
            failures += more
            arm, m = check_encoder_aarch64()
            failures += arm
            said.append(f"encoder, {n} forms and {m} for ARM64")
        if not direct():
            said.append("maps and refused skipped (vo runs under qemu)")
        else:
            failures += check_maps()
            said.append("maps")
            if subprocess.run(["true"], preexec_fn=refuse).returncode == 99:
                said.append("refused skipped (no PR_SET_MDWE: Linux 6.3)")
            else:
                if generated(maps_of(refuse)):
                    failures.append("refused: there is native code all the same")
                more, n = check_refused()
                failures += more + check_refused_server() + check_recordings()
                said.append(f"refused, {n} programs, a server and recordings")
    for f in failures:
        print(f)
    print(f"native: {len(failures)} failures ({'; '.join(said)})")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
