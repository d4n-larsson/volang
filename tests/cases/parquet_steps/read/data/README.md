# Parquet files for std.parquet's cases (spec 155)

`trips_*.parquet`, `zstd.parquet`, `no_rows.parquet` and `too_large.parquet` are made by `tests/parquet_files.py` with pyarrow and
DuckDB.

The others are unchanged from [apache/parquet-testing](https://github.com/apache/parquet-testing) (`data/`, read 2026-12-30),
copyright the Apache Software Foundation, under the Apache License 2.0 in `LICENSE.txt`. Two have new names:
`columns_encrypted.parquet` is `encrypt_columns_plaintext_footer.parquet.encrypted`, and `all_encrypted.parquet` is
`encrypt_columns_and_footer.parquet.encrypted`.
