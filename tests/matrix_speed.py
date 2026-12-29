#!/usr/bin/env python3
"""Spec 115 SC-001 to SC-003: std.matrix's kernels are fast enough for a service.

  matrix_speed.py [--quick]

SC-001  nearest over 10,000 x 1,536 rows, k = 10: at most 100 ms per call (5 calls averaged)
SC-002  matmul of two 500 x 500 matrices: at most 500 ms
SC-003  each kernel at least 30x faster than the same algorithm in plain vo: nearest at 1,000 x 256,
        matmul at 120 x 120, solve at 200 x 200 (the spec's size), both on the interpreter (build-interp/vo,
        `make NATIVE=0`): native code makes the plain vo faster, not the kernels slower (spec 144)
--quick runs SC-003 only, on build/vo and at half those sizes (a smoke check: the ratio must be at least 5x there).
Each figure is the median of 5 whole `vo run` processes; the program times only the calls (now_ms), not
building the inputs. Native build (VO_BIN picks another).
"""
import os
import statistics
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN", os.path.join(ROOT, "build", "vo"))
INTERP = os.path.join(ROOT, "build-interp", "vo")
QUICK = "--quick" in sys.argv

PROGRAM = """import std.matrix;

fn filled(rows: int, cols: int) -> matrix.Matrix {
    let m = matrix.zeros(rows, cols);
    for i in 0..rows * cols {
        set m.data[i] = float((i * 7) % 11) / 10.0 - 0.5;
    }
    return m;
}

fn system(n: int) -> matrix.Matrix {
    let m = matrix.identity(n);
    for i in 0..n * n {
        set m.data[i] = m.data[i] * float(n) + float((i * 7) % 11) / 100.0;
    }
    return m;
}

fn vo_dot(x: list[float], y: list[float]) -> float {
    var s = 0.0;
    for k in 0..len(x) {
        set s = s + x[k] * y[k];
    }
    return s;
}

fn vo_nearest(m: matrix.Matrix, q: list[float], k: int) -> list[int] {
    let nq = vo_dot(q, q);
    let scores = new list[float];
    for i in 0..m.rows {
        let r = slice(m.data, i * m.cols, (i + 1) * m.cols);
        push(scores, vo_dot(r, q) / (vo_dot(r, r) * nq));
    }
    let order = new list[int];
    for i in 0..len(scores) {
        push(order, i);
    }
    sort_by(order, fn(i) => 0.0 - scores[i]);
    return slice(order, 0, k);
}

fn vo_matmul(a: matrix.Matrix, b: matrix.Matrix) -> list[float] {
    let c = new list[float];
    for _ in 0..a.rows * b.cols {
        push(c, 0.0);
    }
    for i in 0..a.rows {
        for k in 0..a.cols {
            let aik = a.data[i * a.cols + k];
            for j in 0..b.cols {
                set c[i * b.cols + j] = c[i * b.cols + j] + aik * b.data[k * b.cols + j];
            }
        }
    }
    return c;
}

fn vo_solve(m: matrix.Matrix, rhs: list[float]) -> list[float] {
    let n = m.rows;
    let a = slice(m.data, 0, len(m.data));
    let b = slice(rhs, 0, len(rhs));
    for c in 0..n {
        var p = c;
        var big = abs(a[c * n + c]);
        for r in c + 1..n {
            if abs(a[r * n + c]) > big {
                set big = abs(a[r * n + c]);
                set p = r;
            }
        }
        if p != c {
            for j in 0..n {
                let t = a[p * n + j];
                set a[p * n + j] = a[c * n + j];
                set a[c * n + j] = t;
            }
            let t = b[p];
            set b[p] = b[c];
            set b[c] = t;
        }
        for r in c + 1..n {
            let f = a[r * n + c] / a[c * n + c];
            for j in c + 1..n {
                set a[r * n + j] = a[r * n + j] - f * a[c * n + j];
            }
            set b[r] = b[r] - f * b[c];
        }
    }
    let x = slice(b, 0, n);
    var i = n - 1;
    while i >= 0 {
        var s = b[i];
        for j in i + 1..n {
            set s = s - a[i * n + j] * x[j];
        }
        set x[i] = s / a[i * n + i];
        set i = i - 1;
    }
    return x;
}

fn main() uses console, clock {
    {body}
}
"""

BODIES = {
    "nearest": """let m = filled({rows}, {cols});
    let q = slice(filled(1, {cols}).data, 0, {cols});
    let t = now_ms();
    for _ in 0..{reps} {
        let r = matrix.nearest(m, q, 10);
        if len(r) != 10 {
            print("wrong");
        }
    }
    print(str(now_ms() - t));""",
    "vo_nearest": """let m = filled({rows}, {cols});
    let q = slice(filled(1, {cols}).data, 0, {cols});
    let t = now_ms();
    for _ in 0..{reps} {
        let r = vo_nearest(m, q, 10);
        if len(r) != 10 {
            print("wrong");
        }
    }
    print(str(now_ms() - t));""",
    "matmul": """let a = filled({n}, {n});
    let t = now_ms();
    for _ in 0..{reps} {
        let c = matrix.matmul(a, a);
        if c.rows != {n} {
            print("wrong");
        }
    }
    print(str(now_ms() - t));""",
    "vo_matmul": """let a = filled({n}, {n});
    let t = now_ms();
    for _ in 0..{reps} {
        let c = vo_matmul(a, a);
        if len(c) != {n} * {n} {
            print("wrong");
        }
    }
    print(str(now_ms() - t));""",
    "solve": """let a = system({n});
    let b = slice(filled(1, {n}).data, 0, {n});
    let t = now_ms();
    for _ in 0..{reps} {
        let x = value_or(matrix.solve(a, b), new list[float]);
        if len(x) != {n} {
            print("wrong");
        }
    }
    print(str(now_ms() - t));""",
    "vo_solve": """let a = system({n});
    let b = slice(filled(1, {n}).data, 0, {n});
    let t = now_ms();
    for _ in 0..{reps} {
        let x = vo_solve(a, b);
        if len(x) != {n} {
            print("wrong");
        }
    }
    print(str(now_ms() - t));""",
}


def median_ms(d, name, reps=1, vo=VO, **sizes):
    path = os.path.join(d, name + ".vo")
    with open(path, "w") as f:
        body = BODIES[name]
        for key, value in dict(sizes, reps=reps).items():
            body = body.replace("{" + key + "}", str(value))
        f.write(PROGRAM.replace("{body}", body))
    times = []
    for _ in range(5):
        p = subprocess.run([vo, "run", "--timeout", "600", path], capture_output=True, text=True)
        if p.returncode != 0 or not p.stdout.strip().isdigit():
            print(f"matrix_speed: {name} failed: {p.stdout[:200]} {p.stderr[:400]}")
            sys.exit(1)
        times.append(int(p.stdout.strip()) / reps)
    return statistics.median(times)


def main():
    failures = []
    scale = 2 if QUICK else 1
    need = 5 if QUICK else 30
    vo = VO if QUICK else INTERP
    with tempfile.TemporaryDirectory() as d:
        if not QUICK:
            n1 = median_ms(d, "nearest", rows=10000, cols=1536, reps=5)
            print(f"matrix_speed: SC-001 nearest 10,000 x 1,536, k = 10: {n1:.1f} ms per call (limit 100)")
            if n1 > 100:
                failures.append("SC-001")
            m2 = median_ms(d, "matmul", n=500, reps=1)
            print(f"matrix_speed: SC-002 matmul 500 x 500: {m2:.0f} ms (limit 500)")
            if m2 > 500:
                failures.append("SC-002")
        # spec 125: the C side repeats 200 times, so that its time (a few ms at 20, read from a millisecond
        # clock) is no longer rounded by up to half: the ratio jumped between 23x and 38x on the same build
        for name, sizes, c_sizes in [("nearest", {"rows": 1000 // scale, "cols": 256 // scale}, {"reps": 200}),
                                     ("matmul", {"n": 120 // scale}, {"reps": 200}),
                                     ("solve", {"n": 200 // scale}, {"reps": 200})]:
            fast = median_ms(d, name, vo=vo, **sizes, reps=c_sizes["reps"] * scale * scale)
            slow = median_ms(d, "vo_" + name, vo=vo, reps=4 * scale * scale, **sizes)
            ratio = slow / max(fast, 0.01)
            size = " x ".join(str(v) for v in sizes.values())
            print(f"matrix_speed: SC-003 {name} at {size}: C {fast:.2f} ms, plain vo {slow:.0f} ms, {ratio:.0f}x (need {need}x)")
            if ratio < need:
                failures.append(f"SC-003 {name}")
    print(f"matrix_speed: {len(failures)} failures {' '.join(failures)}".rstrip())
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
