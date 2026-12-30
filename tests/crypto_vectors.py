#!/usr/bin/env python3
"""Spec 035 SC-001–SC-003: std.crypto against Python's hashlib and hmac.

- 200 random inputs (0 to 300 bytes, keys 0 to 200 bytes) hashed and signed by one vo program,
  compared with hashlib.sha256 and hmac;
- 5 stored passwords at costs 1 to 2,000 built with hashlib.pbkdf2_hmac: verify_password accepts the
  right password and refuses another;
- SC-002: 1,000 tokens of 16 bytes from one run are all different, and a second run shares none.
- Spec 126: Ed25519 against RFC 8032's own algorithm (section 6, below): 60 random secrets and
  messages give the same public key and signature; verify agrees on the signature, a changed message, a
  changed signature byte and random 32-byte keys (about half are not curve points).

- Spec 150: seal and unseal against XChaCha20-Poly1305 written here from its draft and checked against the draft's own
  vectors: 1,000 random values each way, and values changed at random, all refused (SC-001, SC-002)

  crypto_vectors.py            the checks (part of `make test`)
  crypto_vectors.py --time     SC-003: one hash_password between 50 ms and 1 s (timing-sensitive; the
                               figure is this machine's)
  crypto_vectors.py --changed N  only spec 150's checks, with N changed values (default 2,000)
"""
import base64
import hashlib
import hmac
import os
import random
import statistics
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from migrate_058 import module_form  # noqa: E402  spec 058: programs assembled from fragments

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.path.join(ROOT, "bin", "vo")  # runs $VO_BIN (default build/vo) natively or under qemu

IMPORTS = """import std.bytes;
import std.crypto;
"""


# RFC 8032 section 6, the specification's reference Ed25519, for comparison only.
P = 2**255 - 19
D = -121665 * pow(121666, P - 2, P) % P
Q = 2**252 + 27742317777372353535851937790883648493
SQRT_M1 = pow(2, (P - 1) // 4, P)


def _add(a, b):
    x = (a[1] - a[0]) * (b[1] - b[0]) % P
    y = (a[1] + a[0]) * (b[1] + b[0]) % P
    c = 2 * a[3] * b[3] * D % P
    z = 2 * a[2] * b[2] % P
    e, f, g, h = y - x, z - c, z + c, y + x
    return (e * f % P, g * h % P, f * g % P, e * h % P)


def _mul(s, pt):
    r = (0, 1, 1, 0)
    while s:
        if s & 1:
            r = _add(r, pt)
        pt = _add(pt, pt)
        s >>= 1
    return r


def _x(y, sign):
    if y >= P:
        return None
    x2 = (y * y - 1) * pow(D * y * y + 1, P - 2, P)
    if x2 == 0:
        return None if sign else 0
    x = pow(x2, (P + 3) // 8, P)
    if (x * x - x2) % P:
        x = x * SQRT_M1 % P
    if (x * x - x2) % P:
        return None
    return P - x if (x & 1) != sign else x


_GY = 4 * pow(5, P - 2, P) % P
_GX = _x(_GY, 0)
G = (_GX, _GY, 1, _GX * _GY % P)


def _enc(pt):
    zi = pow(pt[2], P - 2, P)
    x, y = pt[0] * zi % P, pt[1] * zi % P
    return int.to_bytes(y | (x & 1) << 255, 32, "little")


def _dec(b):
    y = int.from_bytes(b, "little")
    sign, y = y >> 255, y & (1 << 255) - 1
    x = _x(y, sign)
    return None if x is None else (x, y, 1, x * y % P)


def _expand(secret):
    h = hashlib.sha512(secret).digest()
    a = int.from_bytes(h[:32], "little") & (1 << 254) - 8 | 1 << 254
    return a, h[32:]


def ed_public(secret):
    return _enc(_mul(_expand(secret)[0], G))


def ed_sign(secret, msg):
    a, prefix = _expand(secret)
    pub = _enc(_mul(a, G))
    r = int.from_bytes(hashlib.sha512(prefix + msg).digest(), "little") % Q
    big_r = _enc(_mul(r, G))
    k = int.from_bytes(hashlib.sha512(big_r + pub + msg).digest(), "little") % Q
    return big_r + int.to_bytes((r + k * a) % Q, 32, "little")


def ed_verify(pub, msg, sig):
    pa, pr = _dec(pub), _dec(sig[:32])
    s = int.from_bytes(sig[32:], "little")
    if pa is None or pr is None or s >= Q:
        return False
    k = int.from_bytes(hashlib.sha512(sig[:32] + pub + msg).digest(), "little") % Q
    lhs, rhs = _mul(s, G), _add(pr, _mul(k, pa))
    return (lhs[0] * rhs[2] - rhs[0] * lhs[2]) % P == 0 and (lhs[1] * rhs[2] - rhs[1] * lhs[2]) % P == 0


def ed25519(rng, fails):
    cases = []
    for i in range(60):
        secret, msg = rng.randbytes(32), rng.randbytes(rng.randrange(0, 301))
        sig = ed_sign(secret, msg)
        bad = bytearray(sig)
        bad[rng.randrange(64)] ^= 1 << rng.randrange(8)
        other = msg + b"x" if i % 2 else bytes([msg[0] ^ 1]) + msg[1:] if msg else b"x"
        key = rng.randbytes(32)
        cases.append((secret, msg, sig, bytes(bad), other, key))
    lines = []
    for secret, msg, sig, bad, other, key in cases:
        h = lambda b: f'try from_hex("{b.hex()}")'  # noqa: E731
        pub = f"ed25519_public({h(secret)})"
        lines.append(f'    print(to_hex({pub}) + " " + to_hex(ed25519_sign({h(secret)}, {h(msg)})) + " " + '
                     f'str(ed25519_verify({pub}, {h(msg)}, {h(sig)})) + " " + '
                     f'str(ed25519_verify({pub}, {h(other)}, {h(sig)})) + " " + '
                     f'str(ed25519_verify({pub}, {h(msg)}, {h(bad)})) + " " + '
                     f'str(ed25519_verify({h(key)}, {h(msg)}, {h(sig)})));')
    out, _ = run("\n".join(lines))
    for (secret, msg, sig, bad, other, key), got in zip(cases, out):
        pub = ed_public(secret)
        want = " ".join([pub.hex(), sig.hex()] + [str(v).lower() for v in (
            ed_verify(pub, msg, sig), ed_verify(pub, other, sig), ed_verify(pub, msg, bad), ed_verify(key, msg, sig))])
        if got != want:
            fails.append(f"ed25519 of {len(msg)} bytes under {secret.hex()}: {got} != {want}")
    if len(out) != len(cases):
        fails.append(f"ed25519: {len(out)} lines for {len(cases)} cases")
    return len(cases)


# draft-irtf-cfrg-xchacha-03 and RFC 8439, for comparison only.
def _rounds(x):
    def quarter(a, b, c, d):
        for p, q, r, n in ((a, b, d, 16), (c, d, b, 12), (a, b, d, 8), (c, d, b, 7)):
            x[p] = (x[p] + x[q]) & 0xffffffff
            v = x[r] ^ x[p]
            x[r] = (v << n | v >> 32 - n) & 0xffffffff
    for _ in range(10):
        for i in range(4):
            quarter(i, 4 + i, 8 + i, 12 + i)
        for i in range(4):
            quarter(i, 4 + (i + 1) % 4, 8 + (i + 2) % 4, 12 + (i + 3) % 4)
    return x


def _state(key, last16):
    return list(struct.unpack("<16I", b"expand 32-byte k" + key + last16))


def hchacha20(key, nonce16):
    x = _rounds(_state(key, nonce16))
    return struct.pack("<8I", *x[:4], *x[12:])


def _stream(key, nonce12, block, n):
    out = b""
    while len(out) < n:
        s = _state(key, struct.pack("<I", block) + nonce12)
        out += struct.pack("<16I", *((a + b) & 0xffffffff for a, b in zip(s, _rounds(list(s)))))
        block += 1
    return out[:n]


def xchacha20_poly1305(key, nonce, data, aad, decrypting=False):
    """(the other text, the tag of the encrypted one)"""
    subkey, nonce12 = hchacha20(key, nonce[:16]), bytes(4) + nonce[16:]
    other = bytes(a ^ b for a, b in zip(data, _stream(subkey, nonce12, 1, len(data))))
    sealed = data if decrypting else other
    pad = lambda b: b + bytes(-len(b) % 16)  # noqa: E731
    text = pad(aad) + pad(sealed) + struct.pack("<QQ", len(aad), len(sealed))
    one = _stream(subkey, nonce12, 0, 32)
    r, acc = int.from_bytes(one[:16], "little") & 0x0ffffffc0ffffffc0ffffffc0fffffff, 0
    for i in range(0, len(text), 16):
        acc = (acc + int.from_bytes(text[i:i + 16] + b"\1", "little")) * r % (2**130 - 5)
    return other, ((acc + int.from_bytes(one[16:], "little")) % 2**128).to_bytes(16, "little")


def sealing(rng, fails, changed):
    # the draft's own values: section 2.2.1 and appendix A.3.1
    if hchacha20(bytes(range(32)), bytes.fromhex("000000090000004a0000000031415927")).hex() != \
            "82413b4227b27bfed30e42508a877d73a0f9e4d58a74a853c12ec41326d3ecdc":
        fails.append("this file's HChaCha20 against the draft")
    text = (b"Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, "
            b"sunscreen would be it.")
    got = xchacha20_poly1305(bytes(range(0x80, 0xa0)), bytes(range(0x40, 0x58)), text, bytes.fromhex("50515253c0c1c2c3c4c5c6c7"))
    if got[0].hex() != ("bd6d179d3e83d43b9576579493c0e939572a1700252bfaccbed2902c21396cbb"
                        "731c7f1b0b4aa6440bf3a82f4eda7e39ae64c6708c54c216cb96b72e1213b452"
                        "2f8c9ba40db5d945b11b69b982c1bb9e3f3fac2bc369488f76b2383565d3fff9"
                        "21f9664c97637da9768812f615c68b13b52e") or got[1].hex() != "c0875924c1c7987947deafd8780acf49":
        fails.append("this file's XChaCha20-Poly1305 against the draft")
    cases, lines = [], []
    for i in range(1000):
        key, nonce, plain = rng.randbytes(32), rng.randbytes(24), rng.randbytes(rng.randrange(0, 301))
        context = "".join(rng.choice("abc/åλ0 ") for _ in range(rng.randrange(0, 40)))
        ct, tag = xchacha20_poly1305(key, nonce, plain, context.encode())
        cases.append((key, plain, context))
        h = lambda b: f'try from_hex("{b.hex()}")'  # noqa: E731
        lines.append(f'    print(to_hex(try unseal({h(key)}, {h(bytes([1]) + nonce + tag + ct)}, "{context}")) + " " + '
                     f'to_hex(seal({h(key)}, {h(plain)}, "{context}")));')
    out, _ = run("\n".join(lines), "console, entropy")
    for (key, plain, context), got in zip(cases, out):
        opened, _, sealed = got.partition(" ")
        sealed = bytes.fromhex(sealed)
        back, tag = xchacha20_poly1305(key, sealed[1:25], sealed[41:], context.encode(), True)
        if opened != plain.hex() or sealed[0] != 1 or tag != sealed[25:41] or back != plain:
            fails.append(f"seal of {len(plain)} bytes, context {context!r}, key {key.hex()}: {got}")
    if len(out) != len(cases):
        fails.append(f"seal: {len(out)} lines for {len(cases)} cases")
    # one value in four is also cut short; a change never gives the same bytes back
    out, _ = run(f"""    let key = random_bytes(32);
    var refused = 0;
    for i in 0..{changed} {{
        let sealed = seal(key, random_bytes(i % 70), "c");
        let ints = to_ints(sealed);
        for _ in 0..random_int(1, 4) {{
            let at = random_int(0, len(ints) - 1);
            set ints[at] = (ints[at] + random_int(1, 63)) % 256;
        }}
        var bad = from_ints(ints);
        if i % 4 == 0 {{
            set bad = slice(bad, 0, random_int(0, len(bad) - 1));
        }}
        if unseal(key, bad, "c") == err("cannot unseal") {{
            set refused = refused + 1;
        }}
    }}
    print(str(refused));""", "console, entropy, random")
    if out != [str(changed)]:
        fails.append(f"changed sealed values: {out} of {changed} refused")
    return len(cases)


def run(body, uses="console", timeout=300):
    src = IMPORTS + f"\nfn main() -> result[void] uses {uses} {{\n{body}\n    return ok();\n}}\n"
    with tempfile.TemporaryDirectory() as d:
        open(os.path.join(d, "m.vo"), "w").write(module_form(src))
        t = time.perf_counter()
        r = subprocess.run([VO, "run", "--timeout", "0", "m.vo"], cwd=d, capture_output=True, text=True, timeout=timeout)
        took = time.perf_counter() - t
        if r.returncode:
            raise SystemExit(f"vo run fails:\n{r.stdout}{r.stderr}")
        return r.stdout.splitlines(), took


def timing():
    one = 'let s = hash_password("correct horse battery");\n    print(str(len(s)));'
    base = statistics.median(run('print("x");')[1] for _ in range(5))
    took = statistics.median(run(one, "console, entropy")[1] for _ in range(5)) - base
    ok = 0.05 <= took <= 1.0
    print(f"SC-003 one hash_password: {took * 1000:.0f} ms on this machine (limits 50 ms to 1 s)")
    return ok


def main():
    if "--time" in sys.argv:
        sys.exit(0 if timing() else 1)
    fails = []
    if "--changed" in sys.argv:
        n = int(sys.argv[sys.argv.index("--changed") + 1])
        done = sealing(random.Random(150), fails, n)
        for f in fails:
            print("FAIL", f)
        print(f"crypto_vectors: {done} sealed values each way, {n} changed ones, {len(fails)} failures")
        sys.exit(1 if fails else 0)
    rng = random.Random(35)
    cases = [(rng.randbytes(rng.randrange(0, 201)), rng.randbytes(rng.randrange(0, 301))) for _ in range(200)]
    cases += [(b"", b""), (b"k" * 64, b"m" * 64), (b"k" * 65, b"m" * 55), (b"k" * 63, b"m" * 56), (b"", b"m" * 119)]
    lines = []
    for key, msg in cases:
        lines.append(f'    print(to_hex(sha256(try from_hex("{msg.hex()}"))) + " " + '
                     f'to_hex(hmac_sha256(try from_hex("{key.hex()}"), try from_hex("{msg.hex()}"))));')
    out, _ = run("\n".join(lines))
    for (key, msg), got in zip(cases, out):
        want = hashlib.sha256(msg).hexdigest() + " " + hmac.new(key, msg, "sha256").hexdigest()
        if got != want:
            fails.append(f"sha256/hmac of {len(msg)} bytes under a {len(key)}-byte key: {got} != {want}")
    if len(out) != len(cases):
        fails.append(f"{len(out)} lines for {len(cases)} cases")

    pw = []
    for cost in (1, 2, 3, 1000, 2000):
        password = "pässword %d" % cost
        salt = rng.randbytes(rng.choice([0, 1, 16, 40]))
        key = hashlib.pbkdf2_hmac("sha256", password.encode(), salt, cost, 32)
        stored = f"pbkdf2-sha256${cost}${base64.b64encode(salt).decode()}${base64.b64encode(key).decode()}"
        pw.append(f'    print(str(verify_password("{password}", "{stored}")) + " " + '
                  f'str(verify_password("{password}x", "{stored}")));')
    out, _ = run("\n".join(pw))
    if out != ["true false"] * 5:
        fails.append(f"verify_password against hashlib.pbkdf2_hmac: {out}")

    eds = ed25519(rng, fails)
    sealed = sealing(random.Random(150), fails, 2000)

    tokens = "    for i in 0..1000 {\n        print(to_hex(random_bytes(16)));\n    }"
    a, _ = run(tokens, "console, entropy")
    b, _ = run(tokens, "console, entropy")
    if len(set(a)) != 1000 or any(len(t) != 32 for t in a):
        fails.append("SC-002: the 1,000 tokens of one run are not all different 16-byte values")
    if set(a) & set(b):
        fails.append("SC-002: two runs share a token")
    for f in fails:
        print("FAIL", f)
    print(f"crypto_vectors: {len(cases)} hashes and signatures, 5 stored passwords, {eds} Ed25519 keys, "
          f"{sealed} sealed values each way, 2 x 1000 tokens, "
          f"{len(fails)} failures")
    sys.exit(1 if fails else 0)


main()
