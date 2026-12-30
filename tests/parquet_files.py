#!/usr/bin/env python3
"""Spec 155: makes the files that tests/cases/parquet_steps/read/data holds from pyarrow and DuckDB (the others there are
Apache's: see its README.md). By hand, and only to change them: V/bin/python tests/parquet_files.py, with pyarrow and duckdb.
"""
import datetime
import decimal
import os

import duckdb
import pyarrow as pa
import pyarrow.parquet as pq

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cases", "parquet_steps", "read", "data")
D = decimal.Decimal
n = 30
trips = pa.table({
    "id": pa.array(range(n), pa.int32()),
    "km": pa.array([i / 4 for i in range(n)]),
    "city": pa.array([["Lund", "Malmö", "Göteborg"][i % 3] for i in range(n)]),
    "note": pa.array([None if i % 4 else f"note {i}" for i in range(n)]),
    "paid": pa.array([i % 5 == 0 for i in range(n)]),
    "raw": pa.array([bytes([i, 255 - i]) for i in range(n)]),
    "fee": pa.array([D(i * 125 - 1000).scaleb(-2) for i in range(n)], pa.decimal128(9, 2)),
    "day": pa.array([datetime.date(2026, 1, 1) + datetime.timedelta(i * 40 - 60000) for i in range(n)]),
    "at": pa.array([1767225600000000 + i * 1500 for i in range(n)], pa.timestamp("us", tz="UTC")),
    "local": pa.array([i * 1000000007 for i in range(n)], pa.timestamp("ns")),
    "clock": pa.array([i * 60000 for i in range(n)], pa.time32("ms")),
    "small": pa.array([(i * 9) % 256 for i in range(n)], pa.uint8()),
    "tags": pa.array([["a"] * (i % 3) for i in range(n)], pa.list_(pa.string())),
}, schema=pa.schema([
    pa.field("id", pa.int32(), nullable=False), pa.field("km", pa.float64(), nullable=False), pa.field("city", pa.string(), nullable=False),
    pa.field("note", pa.string()), pa.field("paid", pa.bool_(), nullable=False), pa.field("raw", pa.binary(), nullable=False),
    pa.field("fee", pa.decimal128(9, 2)), pa.field("day", pa.date32(), nullable=False), pa.field("at", pa.timestamp("us", tz="UTC"), nullable=False),
    pa.field("local", pa.timestamp("ns")), pa.field("clock", pa.time32("ms")), pa.field("small", pa.uint8()), pa.field("tags", pa.list_(pa.string()))]))
common = {"store_schema": False, "write_statistics": False}
pq.write_table(trips, os.path.join(OUT, "trips_snappy.parquet"), compression="snappy", row_group_size=12, write_page_checksum=True, **common)
# every encoding that isn't PLAIN or a dictionary, in small v2 pages
deltas = {"id": "DELTA_BINARY_PACKED", "km": "BYTE_STREAM_SPLIT", "city": "DELTA_BYTE_ARRAY", "note": "DELTA_LENGTH_BYTE_ARRAY", "paid": "RLE",
          "raw": "DELTA_BYTE_ARRAY", "fee": "BYTE_STREAM_SPLIT", "at": "DELTA_BINARY_PACKED", "local": "DELTA_BINARY_PACKED"}
pq.write_table(trips, os.path.join(OUT, "trips_deltas.parquet"), compression="gzip", use_dictionary=False, column_encoding=deltas,
               data_page_version="2.0", data_page_size=60, write_batch_size=7, **common)
pq.write_table(trips.select(["id", "city"]), os.path.join(OUT, "zstd.parquet"), compression="zstd", **common)
pq.write_table(trips.slice(0, 0), os.path.join(OUT, "no_rows.parquet"), **common)
pq.write_table(pa.table({"u": pa.array([1, 2 ** 64 - 1], pa.uint64()), "wide": pa.array([D(1), D(10 ** 20)], pa.decimal128(30, 0))}), os.path.join(OUT, "too_large.parquet"), **common)
# little on the disk, much in memory
pq.write_table(pa.table({"same": pa.array([7] * 1000000)}), os.path.join(OUT, "million.parquet"), compression="gzip", **common)
# the same trips from DuckDB; and a UUID
duckdb.sql("set timezone = 'UTC'")
t = trips.drop(["tags"])
duckdb.sql(f"copy (select *, ('00000000-0000-4000-8000-0000000000' || (10 + id)::varchar)::uuid as key from t) "
           f"to '{OUT}/trips_duckdb.parquet' (format parquet, compression snappy)")
