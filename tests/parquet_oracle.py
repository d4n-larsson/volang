#!/usr/bin/env python3
"""Spec 155: std.parquet against pyarrow and DuckDB. By hand, not in `make test` (which has tests/cases/parquet).

  parquet_oracle.py files DIR   every flat column of the files in DIR (apache/parquet-testing's data) as pyarrow gives it
                                (SC-001), with what is refused and why
  parquet_oracle.py read [N]    N random tables written by pyarrow and by DuckDB, over the encodings, page versions,
                                compressions and page sizes, read by std.parquet (SC-002)
  parquet_oracle.py write [N]   N random tables written by std.parquet, read by pyarrow and by DuckDB (SC-002)
  parquet_oracle.py fuzz [N] [DIR]  N damaged copies of small files (and of those in DIR): rows or an err, never a stop,
                                within 10 s and the memory limit (SC-003)

Needs pyarrow and duckdb (`python3 -m venv V; V/bin/pip install pyarrow duckdb; V/bin/python tests/parquet_oracle.py ...`).
VO_BIN names another build; SEED=N another seed.
"""
import base64
import collections
import datetime
import decimal
import glob
import json
import os
import random
import resource
import struct
import subprocess
import sys
import tempfile

import pyarrow as pa
import pyarrow.parquet as pq

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VO = os.environ.get("VO_BIN") or os.path.join(ROOT, "build", "vo")
SEED = int(os.environ.get("SEED", "1"))
BIG = decimal.Context(prec=80)

DUMP = '''import std.bytes;
import std.parquet;

fn main() -> result[void] uses console, file.read {
    for path in split(try read_file("files.txt"), "\\n") {
        print("F " + path);
        match parquet.open_table(path, 1073741824) {
            case err(m) {
                print("E " + m);
            }
            case ok(f) {
                for col in f.columns {
                    print("C " + col.name);
                    match parquet.read_column(f, col.name) {
                        case err(m) {
                            print("E " + m);
                        }
                        case ok(values) {
                            print("V " + join(map(values, shown), " "));
                        }
                    }
                }
            }
        }
    }
    return ok();
}

fn shown(v: parquet.Cell) -> str {
    match v {
        case integer(n) {
            return str(n);
        }
        case number(x) {
            return "f" + bytes.to_hex(bytes.from_uint_be(bytes.float_to_bits(x, 8), 8));
        }
        case text(t) {
            return "t" + bytes.to_hex(bytes.from_text(t));
        }
        case binary(b) {
            return "b" + bytes.to_hex(b);
        }
        case null {
            return "null";
        }
        case boolean(b) {
            return str(b);
        }
        case decimal(d) {
            return "d" + str(d.units) + "/" + str(d.places);
        }
    }
}
'''


def cells(col):
    """A pyarrow column's values as DUMP shows them."""
    t = col.type
    if isinstance(t, pa.BaseExtensionType):
        col = pa.chunked_array([c.storage for c in col.chunks], t.storage_type)
        t = col.type
    if pa.types.is_dictionary(t):
        col = col.cast(t.value_type)
        t = col.type
    if pa.types.is_date32(t) or pa.types.is_time32(t):
        col = col.cast(pa.int32())
    elif pa.types.is_timestamp(t) or pa.types.is_time64(t):
        col = col.cast(pa.int64())
    out = []
    for v in col.to_pylist():
        if v is None:
            out.append("null")
        elif isinstance(v, bool):
            out.append("true" if v else "false")
        elif isinstance(v, int):
            out.append(str(v))
        elif pa.types.is_float16(t):
            out.append("b" + (struct.pack("<e", v).hex() if v == v else "nan"))
        elif isinstance(v, float):
            out.append("f7ff8000000000000" if v != v else "f" + struct.pack(">d", v).hex())
        elif isinstance(v, str):
            out.append("t" + v.encode().hex())
        elif isinstance(v, bytes):
            out.append("b" + v.hex())
        elif isinstance(v, decimal.Decimal):
            out.append(f"d{int(v.scaleb(t.scale, BIG))}/{t.scale}")
        else:
            out.append("?" + type(v).__name__)
    return out


def same(want, got):
    if len(want) != len(got):
        return False
    for a, b in zip(want, got):
        if a == "bnan":  # (a half-precision NaN: pyarrow gives the number, std.parquet the 2 bytes)
            a = b if len(b) == 5 and struct.unpack("<e", bytes.fromhex(b[1:]))[0] != struct.unpack("<e", bytes.fromhex(b[1:]))[0] else a
        if a != b:
            return False
    return True


def dump(d, files):
    """{file: {"error": ..., "columns": [{"name", "error", "values"}]}} as std.parquet reads them."""
    open(os.path.join(d, "dump.vo"), "w").write(DUMP)
    open(os.path.join(d, "files.txt"), "w").write("\n".join(files))
    r = subprocess.run([VO, "run", "--timeout", "0", "dump.vo"], cwd=d, capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"the program stopped: {r.stderr[:3000]}")
    out, f, c = {}, None, None
    for line in r.stdout.split("\n"):
        k, x = line[:1], line[2:]
        if k == "F":
            f, c = {"error": None, "columns": []}, None
            out[x] = f
        elif k == "C":
            c = {"name": x, "error": None, "values": []}
            f["columns"].append(c)
        elif k == "E":
            (c or f)["error"] = x
        elif k == "V":
            c["values"] = x.split(" ") if x else []
    return out


def group_files(d, folder):
    files = [os.path.abspath(f) for f in sorted(glob.glob(os.path.join(folder, "*.parquet")))]
    total = collections.Counter()
    for f, got in dump(d, files).items():
        notes = []
        n = 0
        if got["error"]:
            notes.append("refused: " + got["error"])
        else:
            try:
                names = pq.ParquetFile(f).schema_arrow.names
            except Exception as e:
                names = None
                notes.append(f"pyarrow cannot open it: {str(e).splitlines()[0][:80]}; std.parquet reads "
                             f"{sum(not c['error'] for c in got['columns'])} of {len(got['columns'])} columns")
            for i, c in enumerate(got["columns"] if names else []):
                if c["error"]:
                    notes.append("refused: " + c["error"].split("`: ")[-1])
                    continue
                try:
                    want = cells(pq.ParquetFile(f).read(columns=[names[i]]).column(0))
                except Exception as e:
                    notes.append("pyarrow cannot read it: " + str(e).splitlines()[0][:80])
                    continue
                if same(want, c["values"]):
                    n += 1
                else:
                    notes.append(f"DIFFERENT: {c['name']}, {len(want)} values and {len(c['values'])}")
        total["columns the same"] += n
        for m in notes:
            total[m.split(":")[0]] += 1
        print(f"{os.path.basename(f)}: {n} the same" + "".join(f"; {k} x {m}" if k > 1 else f"; {m}" for m, k in collections.Counter(notes).items()))
    print("files:", dict(total))


# --- random tables ---

WORDS = ["", "a", "Lund", "Göteborg", "x" * 300, "日本", "\n\t\"", "prefix-one", "prefix-two", "prefix-two-more"]


def random_int(r, bits, signed=True):
    k = r.random()
    top = 1 << (bits - 1 if signed else bits)
    low = -top if signed else 0
    if k < 0.1:
        return r.choice([low, top - 1, 0])
    if k < 0.5:
        return r.randrange(max(low, -20), min(top, 100))
    return r.randrange(low, top)


def random_float(r):
    k = r.random()
    if k < 0.1:
        return r.choice([0.0, -0.0, float("inf"), float("-inf"), float("nan"), 5e-324, 1.7976931348623157e308])
    return r.gauss(0, 1000)


def random_text(r):
    return r.choice(WORDS) if r.random() < 0.5 else "".join(chr(r.randrange(32, 1000)) for _ in range(r.randrange(20)))


def random_values(r, n, nulls, make):
    """n values: sometimes few different ones, or runs of one, which the encodings treat in their own ways."""
    k = r.random()
    if k < 0.3:
        some = [make(r) for _ in range(r.randrange(1, 40))]
        vs = [r.choice(some) for _ in range(n)]
    elif k < 0.5:
        vs = []
        while len(vs) < n:
            vs += [make(r)] * r.randrange(1, 200)
        vs = vs[:n]
    else:
        vs = [make(r) for _ in range(n)]
    return [None if r.random() < nulls else v for v in vs]


def arrow_types():
    out = {}
    for b in (8, 16, 32, 64):
        out[f"int{b}"] = (getattr(pa, f"int{b}")(), lambda r, b=b: random_int(r, b))
        # (above 2^63 - 1 std.parquet refuses the column, which is its own case)
        out[f"uint{b}"] = (getattr(pa, f"uint{b}")(), lambda r, b=b: random_int(r, min(b, 63), False))
    out["float32"] = (pa.float32(), lambda r: struct.unpack("<f", struct.pack("<I", r.choice([r.getrandbits(32), 0x3F800000])))[0])
    out["float64"] = (pa.float64(), random_float)
    out["bool"] = (pa.bool_(), lambda r: r.random() < 0.5)
    out["string"] = (pa.string(), random_text)
    out["binary"] = (pa.binary(), lambda r: r.randbytes(r.randrange(12)))
    out["fixed"] = (pa.binary(5), lambda r: r.randbytes(5))
    for p, s in ((5, 2), (9, 0), (18, 18), (18, 4), (30, 3)):
        top = 10 ** min(p, 18)
        out[f"decimal{p}_{s}"] = (pa.decimal128(p, s), lambda r, s=s, top=top: decimal.Decimal(r.randrange(1 - top, top)).scaleb(-s, BIG))
    out["date"] = (pa.date32(), lambda r: r.randrange(-700000, 2900000))
    for u in ("ms", "us", "ns"):
        out[f"ts_{u}"] = (pa.timestamp(u, tz="UTC"), lambda r: random_int(r, 50))
        out[f"local_{u}"] = (pa.timestamp(u), lambda r: random_int(r, 50))
    out["time_ms"] = (pa.time32("ms"), lambda r: r.randrange(86400000))
    out["time_us"] = (pa.time64("us"), lambda r: r.randrange(86400000000))
    return out


ENCODINGS = {
    "int": ["PLAIN", "DELTA_BINARY_PACKED", "BYTE_STREAM_SPLIT"],
    "float": ["PLAIN", "BYTE_STREAM_SPLIT"],
    "string": ["PLAIN", "DELTA_LENGTH_BYTE_ARRAY", "DELTA_BYTE_ARRAY"],
    "fixed": ["PLAIN", "DELTA_BYTE_ARRAY", "BYTE_STREAM_SPLIT"],
}


def encoding_for(r, t):
    if pa.types.is_boolean(t):
        return r.choice(["PLAIN", "RLE"])
    if pa.types.is_floating(t):
        return r.choice(ENCODINGS["float"])
    if pa.types.is_string(t) or pa.types.is_binary(t):
        return r.choice(ENCODINGS["string"])
    if pa.types.is_fixed_size_binary(t) or pa.types.is_decimal(t):
        return r.choice(ENCODINGS["fixed"])
    return r.choice(ENCODINGS["int"])


def write_arrow(r, path, types):
    n = r.choice([0, 1, 2, 7, 8, 9, 63, 100, 1000, 3000])
    names = [f"c{i}" for i in range(r.randrange(1, 7))]
    kinds = [r.choice(list(types)) for _ in names]
    cols, fields = [], []
    for name, k in zip(names, kinds):
        t, make = types[k]
        nulls = r.choice([0, 0, 0.1, 0.5, 1])
        cols.append(pa.array(random_values(r, n, nulls, make), t))
        fields.append(pa.field(name, t, nullable=nulls > 0 or r.random() < 0.5))
    table = pa.table(cols, schema=pa.schema(fields))
    options = {"compression": r.choice(["none", "snappy", "gzip"]), "data_page_version": r.choice(["1.0", "2.0"]),
               "version": r.choice(["1.0", "2.4", "2.6"]), "data_page_size": r.choice([1, 100, 5000, 1 << 20]),
               "write_page_checksum": r.random() < 0.3, "write_batch_size": r.choice([1, 50, 1024]),
               "row_group_size": r.choice([1 << 20, max(1, n // 3)]), "write_statistics": r.random() < 0.8,
               "coerce_timestamps": None, "store_schema": False}
    if options["version"] != "2.6" and any("_ns" in k for k in kinds):
        options["version"] = "2.6"
    options["use_dictionary"] = r.random() < 0.4
    if not options["use_dictionary"]:
        options["column_encoding"] = {c: encoding_for(r, types[k][0]) for c, k in zip(names, kinds)}
        if options["version"] == "1.0":
            options["version"] = "2.4"
    if options["use_dictionary"] and r.random() < 0.3:
        options["dictionary_pagesize_limit"] = 200  # falls back to PLAIN halfway
    try:
        pq.write_table(table, path, **options)
    except (pa.ArrowNotImplementedError, OSError, pa.ArrowInvalid) as e:
        if "column_encoding" not in options:
            raise
        # (an encoding this pyarrow doesn't write for the type)
        del options["column_encoding"]
        pq.write_table(table, path, **options)
    return options


def write_duck(r, path, con):
    n = r.choice([0, 1, 9, 100, 3000])
    exprs = {"i": "(random()*1e6)::int", "b": "(random()*1e15)::bigint", "s": "md5((random()*50)::int::varchar)", "d": "random()",
             "f": "random()::float", "t": "random() < 0.5", "m": "(random()*1000)::decimal(9,2)", "h": "(random()*1e12)::decimal(18,5)",
             "day": "date '2020-01-01' + (random()*1000)::int", "ts": "to_timestamp((random()*1e9)::bigint)",
             "u": "(random()*200)::utinyint", "x": "encode(md5(random()::varchar))", "w": "'same'", "r": "range"}
    names = r.sample(list(exprs), r.randrange(1, 7))
    cols = ", ".join(f"case when random() < {r.choice([0, 0.2, 1])} then null else {exprs[k]} end as {k}" for k in names)
    codec, version = r.choice(["uncompressed", "snappy", "gzip"]), r.choice(["V1", "V2"])
    con.execute(f"copy (select {cols} from range({n})) to '{path}' (format parquet, compression {codec}, parquet_version {version})")
    return {"duckdb": version, "compression": codec}


def group_read(d, count):
    import duckdb
    con = duckdb.connect()
    con.execute(f"select setseed({SEED % 100 / 100})")
    r = random.Random(SEED)
    types = arrow_types()
    failures, columns, seen = 0, 0, collections.Counter()
    for start in range(0, count, 200):
        made = {}
        for i in range(start, min(count, start + 200)):
            path = os.path.join(d, f"t{i}.parquet")
            made[path] = write_duck(r, path, con) if i % 4 == 3 else write_arrow(r, path, types)
        got = dump(d, list(made))
        for path, options in made.items():
            table = pq.ParquetFile(path)
            meta = table.metadata
            for g in range(meta.num_row_groups):
                for c in range(meta.num_columns):
                    seen.update(meta.row_group(g).column(c).encodings)
            table = table.read()
            g = got[path]
            if g["error"] or [c["name"] for c in g["columns"]] != table.column_names:
                failures += 1
                print(f"FAIL {path} {options}: {g['error']} {[c['name'] for c in g['columns']]}")
                continue
            for i, c in enumerate(g["columns"]):
                columns += 1
                want = cells(table.column(i))
                if c["error"] or not same(want, c["values"]):
                    failures += 1
                    print(f"FAIL {path} {options} {c['name']} {table.schema.field(i).type}: {c['error']} {want[:5]} {c['values'][:5]}")
            if not failures:
                os.unlink(path)
        if failures > 20:
            break
    print(f"read: {count} tables, {columns} columns, encodings {dict(seen)}, {failures} failures")
    return failures


KINDS = {  # kind: (the field's type, the column's Kind, a random value as JSON, the vo expression of it from `x`, pyarrow type)
    "integer": ("int", "parquet.Kind.integer", lambda r: random_int(r, 64), "int", "x"),
    "number": ("float", "parquet.Kind.number", lambda r: struct.unpack(">q", struct.pack(">d", random_float(r)))[0], "int", "bytes.float_from_bits(x, 8)"),
    "text": ("str", "parquet.Kind.text", random_text, "str", "x"),
    "boolean": ("bool", "parquet.Kind.boolean", lambda r: r.random() < 0.5, "bool", "x"),
    "binary": ("bytes", "parquet.Kind.binary", lambda r: base64.b64encode(r.randbytes(r.randrange(12))).decode(), "bytes", "x"),
    "money": ("decimal.Decimal", "parquet.Kind.decimal(new parquet.Digits { precision: 9, scale: 2 })",
              lambda r: r.randrange(-999999999, 1000000000), "int", "decimal.decimal(x, 2)"),
    "exact": ("decimal.Decimal", "parquet.Kind.decimal(new parquet.Digits { precision: 18, scale: 18 })",
              lambda r: r.randrange(1 - 10 ** 18, 10 ** 18), "int", "decimal.decimal(x, 18)"),
    "date": ("int", "parquet.Kind.date", lambda r: random_int(r, 20), "int", "x"),
}
for _u in ("ms", "us", "ns"):
    for _utc in ("true", "false"):
        KINDS[f"ts_{_u}_{_utc}"] = ("int", f'parquet.Kind.timestamp(new parquet.Clock {{ unit: "{_u}", utc: {_utc} }})',
                                    lambda r: random_int(r, 50), "int", "x")


def wanted(kind, v):
    """The value as cells() shows it."""
    if v is None:
        return "null"
    if kind == "number":
        x = struct.unpack(">d", struct.pack(">q", v))[0]
        return "f7ff8000000000000" if x != x else "f" + struct.pack(">d", x).hex()
    if kind == "text":
        return "t" + v.encode().hex()
    if kind == "boolean":
        return "true" if v else "false"
    if kind == "binary":
        return "b" + base64.b64decode(v).hex()
    if kind in ("money", "exact"):
        return f"d{v}/{2 if kind == 'money' else 18}"
    return str(v)


def group_write(d, count):
    import duckdb
    con = duckdb.connect()
    con.execute("set timezone = 'UTC'")
    r = random.Random(SEED)
    failures = 0
    for start in range(0, count, 25):
        parts, main, tables = [], [], {}
        for i in range(start, min(count, start + 25)):
            kinds = [r.choice(list(KINDS)) for _ in range(r.randrange(1, 8))]
            optional = [r.random() < 0.5 for _ in kinds]
            n = r.choice([0, 1, 2, 7, 8, 9, 100, 1000])
            cols = [random_values(r, n, r.choice([0, 0.2, 1]) if o else 0, KINDS[k][2]) for k, o in zip(kinds, optional)]
            tables[i] = (kinds, optional, cols)
            with open(os.path.join(d, f"w{i}.jsonl"), "w") as f:
                f.writelines(json.dumps({f"c{k}": c[row] for k, c in enumerate(cols)}) + "\n" for row in range(n))

            def field(k, of):
                return f"    c{k}: " + (f"option.Option[{of}];" if optional[k] else f"{of};")
            parts.append(f"record In{i} {{\n" + "\n".join(field(k, KINDS[x][3]) for k, x in enumerate(kinds)) + "\n}\n")
            parts.append(f"record Out{i} {{\n" + "\n".join(field(k, KINDS[x][0]) for k, x in enumerate(kinds)) + "\n}\n")
            columns = ",\n".join(f'        with_codec(parquet.{"optional_column" if o else "column"}("c{k}", {KINDS[x][1]}), "{r.choice(["gzip", "none"])}")'
                                 for k, (x, o) in enumerate(zip(kinds, optional)))
            values = ", ".join(f"c{k}: " + (f"mapped(a.c{k}, fn(x) => {KINDS[x][4]})" if o else KINDS[x][4].replace("x", f"a.c{k}", 1) if KINDS[x][4] == "x"
                                                 else KINDS[x][4].replace("(x", f"(a.c{k}")) for k, (x, o) in enumerate(zip(kinds, optional)))
            parts.append(f'''fn table{i}() -> result[void] uses file.read, file.write, file.delete {{
    let columns = [
{columns}
    ];
    let w: parquet.Writer[Out{i}] = try parquet.create("w{i}.parquet", columns);
    for line in split(try read_file("w{i}.jsonl"), "\\n") {{
        if line != "" {{
            let a: In{i} = try json.from_json(try json.parse_json(line));
            try parquet.add_row(w, new Out{i} {{ {values} }});
        }}
    }}
    return parquet.finish(w);
}}
''')
            main.append(f"    try table{i}();")
        source = "import std.bytes;\nimport std.decimal;\nimport std.json;\nimport std.option;\nimport std.parquet;\n\n" + "\n".join(parts) + '''
fn with_codec(col: parquet.Column, codec: str) -> parquet.Column {
    set col.codec = codec;
    return col;
}

fn mapped[A, B](o: option.Option[A], f: fn(A) -> B) -> option.Option[B] {
    match o {
        case some(a) {
            return option.Option.some(f(a));
        }
        case none {
            return option.Option.none;
        }
    }
}

fn main() -> result[void] uses file.read, file.write, file.delete {
''' + "\n".join(main) + "\n    return ok();\n}\n"
        for m in ("bytes", "decimal"):
            if m + "." not in source.replace(f"import std.{m};", ""):
                source = source.replace(f"import std.{m};\n", "")
        open(os.path.join(d, "write.vo"), "w").write(source)
        p = subprocess.run([VO, "run", "--timeout", "0", "write.vo"], cwd=d, capture_output=True, text=True)
        if p.returncode:
            sys.exit(f"the program stopped: {(p.stdout + p.stderr)[:3000]}")
        for i, (kinds, optional, cols) in tables.items():
            path = os.path.join(d, f"w{i}.parquet")
            want = [[wanted(k, v) for v in c] for k, c in zip(kinds, cols)]
            table = pq.read_table(path)
            arrow = [cells(table.column(k)) for k in range(len(kinds))]
            null = [not table.schema.field(k).nullable for k in range(len(kinds))]
            duck_table = con.sql(f"select * from read_parquet('{path}')").to_arrow_table()
            duck = [cells(duck_table.column(k)) for k in range(len(kinds))]
            # (DuckDB has its timestamps in microseconds, whatever the file's unit)
            duck = [[v if v == "null" else str(int(v) // 1000) for v in c] if k.startswith("ts_ms") else c for k, c in zip(kinds, duck)]
            if want != arrow or null != [not o for o in optional] or want != duck:
                failures += 1
                which = "pyarrow" if want != arrow else "duckdb" if want != duck else "optional"
                k = next((k for k in range(len(kinds)) if want[k] != (arrow if which == "pyarrow" else duck)[k]), 0)
                print(f"FAIL {path} {which} column {k} {kinds[k]}: {want[k][:5]} {arrow[k][:5]} {duck[k][:5]}")
            else:
                os.unlink(path)
                os.unlink(os.path.join(d, f"w{i}.jsonl"))
        if failures > 20:
            break
    print(f"write: {count} tables, {failures} failures")
    return failures


FUZZ = '''import std.bits;
import std.bytes;
import std.fs;
import std.parquet;

# Reads FIRST to LAST: for each number a damaged copy of one of the files, described and read whole.
fn main() -> result[void] uses console, clock, file.read {
    let given = args();
    let first = try parse_int(given[0]);
    let last = try parse_int(given[1]);
    let files = new list[bytes];
    for path in split(try read_file("files.txt"), "\\n") {
        push(files, try fs.read_bytes(path));
    }
    var opened = 0;
    var read = 0;
    var refused = 0;
    var slowest = 0;
    for n in first..last {
        let state = [n * 7919 + 12345];
        let file = files[n % len(files)];
        let b = damaged(state, file);
        let start = now_ms();
        match parquet.open_table_bytes(b, 50000000) {
            case ok(f) {
                set opened = opened + 1;
                let _ = parquet.record_text(f.columns, "Row");
                for col in f.columns {
                    match parquet.read_column(f, col.name) {
                        case ok(_) {
                            set read = read + 1;
                        }
                        case err(_) {
                            set refused = refused + 1;
                        }
                    }
                }
            }
            case err(_) {
            }
        }
        let took = now_ms() - start;
        if took > slowest {
            set slowest = took;
        }
        if took > 10000 {
            print("SLOW " + str(n) + " " + str(took) + " ms");
        }
    }
    print(str(opened) + " " + str(read) + " " + str(refused) + " " + str(slowest));
    return ok();
}

fn below(state: list[int], n: int) -> int {
    # xorshift: the same damage for the same number, on every run
    var x = state[0];
    set x = bits.bit_xor(x, bits.shift_left(x, 13));
    set x = bits.bit_xor(x, bits.shift_right_logical(x, 7));
    set x = bits.bit_xor(x, bits.shift_left(x, 17));
    set state[0] = x;
    return bits.shift_right_logical(x, 1) % n;
}

fn damaged(state: list[int], b: bytes) -> bytes {
    # the footer is half of the targets: most of a file's numbers are there
    let size = len(b);
    let foot = min(bytes.to_uint_le(b, size - 8, 4), size - 12);
    if below(state, 20) == 0 {
        # cut short, with its end kept
        let cut = below(state, size - 8);
        return slice(b, 0, cut) + slice(b, size - 8, size);
    }
    var out = b;
    for _ in 0..1 + below(state, 4) {
        var at = 4 + below(state, size - 12);
        if below(state, 2) == 0 {
            set at = size - 8 - foot + below(state, max(foot, 1));
        }
        let kind = below(state, 5);
        var new_bytes = bytes.from_ints([below(state, 256)]);
        if kind == 1 {
            set new_bytes = bytes.from_ints([bits.bit_xor(b[at], bits.shift_left(1, below(state, 8)))]);
        } else if kind == 2 {
            # the largest numbers there are
            set new_bytes = bytes.from_ints([[254, 255][below(state, 2)], 255, 255, 255, 255, 255, 255, 255, 255, 1]);
        } else if kind == 3 {
            set new_bytes = bytes.from_ints([255, 255, 255, 255, [7, 15][below(state, 2)]]);
        }
        let end = min(at + len(new_bytes), size - 8);
        set out = slice(out, 0, at) + slice(new_bytes, 0, end - at) + slice(out, end, size);
    }
    return out;
}
'''


def group_fuzz(d, count, folder):
    r = random.Random(SEED)
    types = arrow_types()
    files = [os.path.abspath(f) for f in glob.glob(os.path.join(folder, "*.parquet")) if os.path.getsize(f) < 20000] if folder else []
    for i in range(200):
        path = os.path.join(d, f"f{i}.parquet")
        while True:
            write_arrow(r, path, types)
            if os.path.getsize(path) < 20000:
                break
        files.append(path)
    open(os.path.join(d, "files.txt"), "w").write("\n".join(files))
    open(os.path.join(d, "fuzz.vo"), "w").write(FUZZ)
    first = SEED * 10_000_000
    failures, total, slowest, most = 0, [0, 0, 0], 0, 0
    jobs = [(a, min(first + count, a + 2000)) for a in range(first, first + count, 2000)]
    running = []
    while jobs or running:
        while jobs and len(running) < (os.cpu_count() or 1) // 2:
            a, b = jobs.pop()
            running.append((a, b, subprocess.Popen(["/usr/bin/time", "-f", "%M", VO, "run", "--timeout", "0", "fuzz.vo", "--", str(a), str(b)], cwd=d,
                                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)))
        a, b, p = running.pop(0)
        out, err = p.communicate()
        if p.returncode or "SLOW" in out:
            failures += 1
            print(f"FAIL {a}..{b}: {out[:300]} {err[:1500]}")
            continue
        n = [int(x) for x in out.split()]
        total = [x + y for x, y in zip(total, n)]
        slowest = max(slowest, n[3])
        most = max(most, int(err.split()[-1]))
    print(f"fuzz: {count} damaged files of {len(files)}, {total[0]} opened, {total[1]} columns read, {total[2]} refused, "
          f"slowest {slowest} ms, most memory {most // 1024} MB, {failures} failures")
    return failures


if __name__ == "__main__":
    what = sys.argv[1] if len(sys.argv) > 1 else ""
    with tempfile.TemporaryDirectory(dir=os.environ.get("KEEP")) as d:
        if what == "files":
            group_files(d, sys.argv[2])
        elif what == "read":
            sys.exit(1 if group_read(d, int((sys.argv + ["1000"])[2])) else 0)
        elif what == "write":
            sys.exit(1 if group_write(d, int((sys.argv + ["1000"])[2])) else 0)
        elif what == "fuzz":
            sys.exit(1 if group_fuzz(d, int((sys.argv + ["100000"])[2]), sys.argv[3] if len(sys.argv) > 3 else "") else 0)
        else:
            sys.exit(__doc__)
