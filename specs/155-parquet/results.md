# Results

2026-12-30. `std.parquet` is built as D1 to D8 say, in vo, with five small builtins in C: the numbers of Story 4, and a record's
fields as column values.

## Success criteria

| | Result |
|---|---|
| SC-001 | Of the 77 files in `parquet-testing/data`, 246 columns are the same as pyarrow's and 91 are refused, each with a reason. None differs, apart from two files that pyarrow reads wrongly by column. The list is below |
| SC-002 | 1,000 random tables written by pyarrow and DuckDB (3,500 columns, every encoding of D5) and 1,000 written by the module: 0 differences |
| SC-003 | 100,000 damaged files, made from 207 whole ones, and all of `bad_data`: 28,499 opened, 21,052 columns refused, 0 stops. The slowest took 9 ms, the most memory was 19 MB. 3,000 more in the ASan and UBSan build: 0 failures |
| SC-004 | 1,000,000 rows of 10 columns, Snappy, into records: 2.7 s and 93 MB. It took 12 s while the machine was busy with other work (load 23) |
| SC-005 | A 2.1 GB file, 32,000,000 rows in groups of 100,000: 101 MB of memory, 89 s |
| SC-006 | `make test` passes: 1,809 golden cases and 350 more, 103 scripts, 0 failures. It ran at the end, for all of the spec, not also after Story 4. An earlier run had one failure, `stream.py`'s 10-second limit, while another project's build used six cores; line reading takes the same processor time as before the change (0.72 s and 0.73 s) |
| SC-007 | `bin/vo` grew by 94 kB, from 14,337 to 14,431 kB. `vo check` of a program without the module: a median of 0.637 ms, 0.635 ms before (3,000 runs each) |

Writing 1,000,000 rows of 5 columns took 2.2 s and 55 MB.

The cases also pass on aarch64 and riscv64 under qemu, with the written file the same byte for byte, and under GC stress at
interval 1. There the reading case needs 90 s, more than `vo run`'s time limit, so it was run by hand with `--timeout 0`.

`tests/parquet_oracle.py` does SC-001 to SC-003 and needs pyarrow and DuckDB; `tests/parquet_files.py` makes the small files that
`make test` reads.

## No dictionary when writing (D5)

100,000 values of each text column, as pyarrow writes them with gzip:

| Column | With a dictionary | Without |
|---|---|---|
| Few different values | 36,553 bytes | 61,701 |
| Codes | 711,435 | 549,412 |
| Notes, all different | 489,239 | 361,805 |

It helps the first kind and makes the others larger, so a writer would have to choose for each column. gzip already
finds most of the repetition. It can be added later without a change for programs.

## Choices the spec left open

- **`max_bytes` is given to `open_table`**, since the footer alone can be made to swell, and holds for all reading from it.
- **Rows go to a function** (`each_row`), as with `each_line`, and it can stop the reading.
- **The columns of a written file are stated**, not taken from the record: an `int` field may be an integer, a date or a
  timestamp, and only the program knows which.
- **An `int` column does not go into a `float` field**, though `sqlite.row_as` allows it. A Parquet column has one type, and a
  large integer would be rounded.
- **FLOAT16 columns are `binary`.** Nothing in vo reads those two bytes, but the column is not lost.
- **The names** `Table`, `Cell`, `open_table`, `add_row` and `as_ms`: `File`, `Value`, `open`, `add` and `to_ms` belong to other std
  modules, and no two export one name.
- **`finish` needs `file.delete`**, because moving `PATH.part` into place replaces what was there. Two programs that write the
  same path at once share that `.part` file.
- **`record_values` instead of `to_json`** inside the writer: JSON has no NaN or infinity, so they would have become null.
- **Files that others damaged in known ways are read**: up to 100 extra bytes after a column (PARQUET-816), v2 repetition levels in
  flat columns, and timestamps in 12 bytes.

## The files of `parquet-testing/data` (SC-001)

Every flat column the same as pyarrow's, with the number of columns: alltypes_dictionary (11), alltypes_plain (11), alltypes_plain.snappy (11), alltypes_tiny_pages (13), alltypes_tiny_pages_plain (13), binary (1), binary_truncated_min_max (6), bson (1), byte_array_decimal (1), byte_stream_split_extended.gzip (14), column_chunk_key_value_metadata (2), concatenated_gzip_members (1), data_index_bloom_encoding_stats (1), data_index_bloom_encoding_with_length (1), datapage_v1-snappy-compressed-checksum (2), datapage_v1-uncompressed-checksum (2), datapage_v2_empty_datapage.snappy (1), delta_binary_packed (66), delta_byte_array (9), delta_encoding_optional_column (17), delta_encoding_required_column (17), dict-page-offset-zero (1), fixed_length_byte_array (1), fixed_length_decimal (1), fixed_length_decimal_legacy (1), float16_nonzeros_and_nans (1), float16_zeros_and_nans (1), floating_orders_nan_count (6), int32_decimal (1), int32_with_null_pages (1), int32_with_uuid_logical_type (1), int64_decimal (1), int96_timestamp_order (1), json (1), nan_in_stats (1), nation.dict-malformed (4), overflow_i16_page_cnt (1), plain-dict-uncompressed-checksum (2), rle-dict-snappy-checksum (2), rle_boolean_encoding (1), single_nan (1), sort_columns (2), unknown-logical-type (2).

| File | |
|---|---|
| alp_extended.zstd.parquet | 2 x refused: its compression, zstd, is not supported (none, snappy and gzip are); 6 x refused: its encoding, number 10, is not one for its type, or not supported |
| byte_stream_split.zstd.parquet | 2 x refused: its compression, zstd, is not supported (none, snappy and gzip are) |
| datapage_v1-corrupt-checksum.parquet | 2 x refused: a page's checksum is wrong: its data is damaged |
| datapage_v2.snappy.parquet | 4 the same; refused: it is nested (a list, map or struct) |
| delta_length_byte_array.parquet | refused: its compression, zstd, is not supported (none, snappy and gzip are) |
| empty_data_pages_v1.parquet | 3 rows, as Apache's README says; pyarrow gives none when it reads the column alone |
| empty_data_pages_v2.parquet | 3 rows, as Apache's README says; pyarrow gives none when it reads the column alone |
| file_reference.parquet | pyarrow cannot open it: Logical type Undefined cannot be applied to group node; std.parquet reads 1 of 2 columns |
| file_reference_shapes.parquet | pyarrow cannot open it: Logical type Undefined cannot be applied to group node; std.parquet reads 1 of 7 columns |
| finite_vector_v1.parquet | pyarrow cannot open it: Logical type Undefined cannot be applied to group node; std.parquet reads 0 of 14 columns |
| finite_vector_v2.parquet | pyarrow cannot open it: Logical type Undefined cannot be applied to group node; std.parquet reads 0 of 14 columns |
| flba12_timestamp.parquet | 2 the same; refused: a timestamp is larger than an int holds |
| hadoop_lz4_compressed.parquet | 3 x refused: its compression, lz4, is not supported (none, snappy and gzip are) |
| hadoop_lz4_compressed_larger.parquet | refused: its compression, lz4, is not supported (none, snappy and gzip are) |
| incorrect_map_schema.parquet | pyarrow cannot open it: Map keys must be annotated as required.; std.parquet reads 0 of 1 columns |
| int96_from_spark.parquet | refused: a timestamp is outside the years 1677 to 2262, which nanoseconds in an int reach |
| large_string_map.brotli.parquet | refused: it is nested (a list, map or struct) |
| list_columns.parquet | 2 x refused: it is nested (a list, map or struct) |
| lz4_raw_compressed.parquet | 3 x refused: its compression, lz4_raw, is not supported (none, snappy and gzip are) |
| lz4_raw_compressed_larger.parquet | refused: its compression, lz4_raw, is not supported (none, snappy and gzip are) |
| map_no_value.parquet | 3 x refused: it is nested (a list, map or struct) |
| nested_lists.snappy.parquet | 1 the same; refused: it is nested (a list, map or struct) |
| nested_maps.snappy.parquet | 2 the same; refused: it is nested (a list, map or struct) |
| nested_structs.rust.parquet | 36 x refused: it is nested (a list, map or struct) |
| non_hadoop_lz4_compressed.parquet | 3 x refused: its compression, lz4, is not supported (none, snappy and gzip are) |
| nonnullable.impala.parquet | 1 the same; 5 x refused: it is nested (a list, map or struct) |
| null_list.parquet | refused: it is nested (a list, map or struct) |
| nullable.impala.parquet | 1 the same; 5 x refused: it is nested (a list, map or struct) |
| nulls.snappy.parquet | refused: it is nested (a list, map or struct) |
| old_list_structure.parquet | refused: it is nested (a list, map or struct) |
| page_v2_empty_compressed.parquet | refused: its compression, zstd, is not supported (none, snappy and gzip are) |
| repeated_no_annotation.parquet | refused: the footer: the rows of its row groups are not the file's (its damage, not a limit) |
| repeated_primitive_no_list.parquet | 2 x refused: it is repeated; refused: it is nested (a list, map or struct) |
| rle-dict-uncompressed-corrupt-checksum.parquet | 2 x refused: a page's checksum is wrong: its data is damaged |
