# Feature Specification: std.parquet, reading and writing Parquet files

**Created**: 2026-12-30

**Status**: Implemented 2026-12-30 ([results](results.md)); D1, D2 and D4 decided by the user (2026-12-30)

**Input**: "vo should support other formats than json. Create a spec to handle
https://parquet.apache.org/docs/file-format/". std reads and writes JSON and CSV. Parquet is the format data tools
(DuckDB, Spark, pandas, warehouses) use for tables: typed, stored by column, and compressed.

How it serves Principle VI: a service can hand its data to an analyst or a warehouse with its types kept, and take in a
file made there, without a Python step beside it.

## Decisions for review

- **D1. A std module, `std.parquet`, written in vo** (decided 2026-12-30; a package was the other choice). There is
  nothing to install or pin. Speed doesn't call for C: on this machine vo 0.46.0 assembles 500,000 int32 values from
  `bytes` in 3 ms. A mistake in a parser written in vo also can't corrupt memory. The cost is a larger toolchain and one
  row in the reference; the results state the first (SC-007).
- **D2. Flat tables first** (decided 2026-12-30). A column is required or optional, never repeated or inside a group. A file with nested
  columns opens, its flat columns can be read, and selecting a nested one is an `err` that names it. Lists, maps and
  structs wait for a program that has them.
- **D3. Two ways to read**: rows as records of a type `T: json`, with the rules of `sqlite.row_as`, and single columns as
  lists. Only the selected columns are read from the disk; for records, those are the fields of `T`.
- **D4. Compression** (decided 2026-12-30: Zstandard waits). Read: none, Snappy and gzip. Write: gzip by default, since `bytes.to_gzip` exists, or none.
  Snappy is the one codec every implementation on Parquet's status page has, and the default of pyarrow and DuckDB.
  Zstandard is common too, but its decoder is as much work as the rest of the module, so it is an `err` that names the
  codec. **This is the limit most likely to be met in practice.**
- **D5. Read widely, write narrowly.**
  - Read: data pages v1 and v2, and the encodings PLAIN, RLE, dictionary (both numbers), the three DELTA ones and
    BYTE_STREAM_SPLIT.
  - Write: v1 pages, PLAIN values, RLE levels. The plan measures whether a dictionary for text is worth its code.
- **D6. Nothing is rounded or cut silently.** Times keep the file's unit, which the schema states, and `to_ms` converts
  them when the program asks. An unsigned 64-bit value above vo's largest `int`, or a decimal of more than 18 digits, is
  an `err`.
- **D7. The caller states a memory limit.** A few bytes of RLE can claim two billion values, and a page can decompress to
  gigabytes. `max_bytes` covers the decoded data held at one time, and has no default.
- **D8. Out of scope**: encryption, nested columns, Zstandard, Brotli, LZ4 and LZO, bloom filters, page indexes,
  skipping data by statistics, appending to a file, folders of files as one table, and queries. DuckDB is the tool for
  queries.

## Types

| Parquet | vo | Written from |
|---|---|---|
| BOOLEAN | `bool` | `bool` |
| INT32, INT64, INTEGER of any width | `int` | `int`, as INT64 |
| FLOAT, DOUBLE | `float` | `float`, as DOUBLE |
| BYTE_ARRAY with STRING, ENUM or JSON | `str`; not UTF-8 is an `err` | `str`, as STRING |
| BYTE_ARRAY and FIXED_LEN_BYTE_ARRAY otherwise | `bytes` | `bytes`, as BYTE_ARRAY |
| DECIMAL, up to 18 digits | `decimal.Decimal` | `Decimal`, with the precision and scale the column states |
| DATE | `int`, days since 1970-01-01 | `int`, when the column says date |
| TIME, TIMESTAMP | `int`, in the file's unit | `int`, when the column says timestamp: ms, UTC |
| INT96 (old Spark timestamps) | `int`, nanoseconds since 1970 | never |
| UUID | `str`, as `crypto.uuid4` writes it | never |
| an optional column | `option.Option` of the above | `Option` |

A logical type the module doesn't know is ignored, and the value is read as its physical type, as the format says.
Files without logical types are read by the older `ConvertedType`. The writer writes both.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A service reads a Parquet file (Priority: P1)

A service gets a table from a warehouse, as a file or an upload, and reads it into its own records.

**Independent test**: read files made by pyarrow and DuckDB, and compare with the same tables as JSON.

1. **Given** a file and a record with a field for some of its columns, **when** the rows are read, **then** each row
   arrives as that record, in order, and the other columns are not read from the disk.
2. **Given** a column with nulls, **then** an `Option` field gets `none`. A field that isn't an `Option` gives an `err`
   with the column and the row.
3. **Given** a field with no column, or a column of another type, **then** it is an `err` before any row is given, and
   it lists every such field.
4. **Given** a file larger than memory with ordinary row groups, **then** rows are given one at a time, and memory
   follows the row group, not the file.
5. **Given** the file as `bytes` instead of a path, **then** the result is the same, and no effect is needed.

### User Story 2 - A service writes a Parquet file (Priority: P1)

**Independent test**: write a table, and read it with pyarrow and DuckDB.

1. **Given** a list of columns and rows, **when** they are written, **then** pyarrow and DuckDB read the same values,
   names, types and nulls.
2. **Given** more rows than fit in memory, **when** they are added in turn, **then** one row group at a time is held.
3. **Given** a program that stops halfway, **then** no file has the final name: it is written beside it and moved when
   complete.
4. **Given** the same rows, **then** the file has the same bytes on every platform.

### User Story 3 - A person or agent looks at an unknown file (Priority: P2)

1. **Given** a file, **when** its description is read, **then** it gives the number of rows, and for each column the
   name, type, unit, whether it is optional, the codec, and whether the module can read it, with the reason if not.
   Only the footer is read.
2. **Given** a description, **then** the module gives the text of a vo record that fits it, ready to paste.

### User Story 4 - std can handle the numbers in binary formats (Priority: P1, needed first)

vo has no way to get the bits of a `float`, and std reads whole numbers only with the most significant byte first. Any
program that handles a binary format meets both, so these are public functions of `std.bytes`.

1. **Given** any `float`, **then** its 8 bytes (or 4, rounded to the nearest) and back give the same value, including
   -0.0, the infinities and the smallest subnormals. A NaN stays a NaN.
2. **Given** `bytes` and a position, **then** a number of 1 to 8 bytes, least significant first, is read as
   `to_uint_be` reads the other order, with the same errors.

### Edge Cases

- **Not Parquet, or cut short**: the `err` says which. A file must start and end with `PAR1`.
- **Encrypted**: `PARE` at the end is an `err` saying so. A file with a readable footer opens, and its encrypted columns
  are an `err` when selected.
- **No rows, no row groups, or a row group with no rows**: valid, and no rows are given.
- **A hostile file**: lengths and offsets outside the file, counts that disagree, a dictionary index past its end, a
  footer nested without end. Each is an `err`; none stops the program or goes past `max_bytes`.
- **A checksum in a page** is verified, and a wrong one is an `err` naming the column. The writer writes them.
- **Several gzip members in one page**: read, as the format asks.
- **Two columns with one name**: described, but an `err` when read into records.
- **A timestamp without a zone** (`isAdjustedToUTC` false): the description says so, and the number is given as it is.
- **The file changes while it is read**: the result may mix old and new data. Replace files by moving a new one into
  place, as the writer does.
- **Wrong use when writing**, such as a row with too few values or a null in a required column: an `err` naming the row
  and the column, and no file.

## Requirements *(mandatory)*

- **FR-001**: Story 4 in `std.bytes`, with golden cases on all three platforms. The plan chooses the names, beside
  `from_uint_be` and `to_uint_be`. Any tokens in the reference are paid for by shortening other text.
- **FR-002**: Reading per D2 to D7, the table of types and the edge cases, from a path or from `bytes`.
- **FR-003**: Writing per D4 to D6, with `created_by`, sizes and offsets filled in, and checked by two other
  implementations.
- **FR-004**: Reading a path needs only `file.read`. Reading `bytes` and describing them needs no effect.
- **FR-005**: An `err` names the file part it concerns: the footer, or the row group and column.
- **FR-006**: `make test` needs no network, Python packages or DuckDB for this. Small files from other tools are kept
  under `tests/` with the script that made them; the large runs of SC-001 to SC-003 are separate. Files from Apache's
  `parquet-testing` (Apache 2.0) keep their notice.
- **FR-007**: The site's guide has a complete example of reading and of writing, and a table of what isn't supported.
  `vo doc std.parquet` has an example for each function.
- **FR-008**: One row in the reference, paid for as in FR-001, and the CHANGELOG. `docs/security.md` says what
  `max_bytes` does for files from outside.

## Success Criteria *(mandatory)*

- **SC-001**: Every file in `parquet-testing/data` either gives the values pyarrow gives for its flat columns, or an
  `err` that names a limit in D8 or the damage. The results list each file.
- **SC-002**: 1,000 random tables written by the module are read identically by pyarrow and DuckDB, and 1,000 written by
  those two, across D5's encodings, are read identically by the module.
- **SC-003**: 100,000 mutated files, and all in `parquet-testing/bad_data`, give rows or an `err`. None stops the
  program, runs for over 10 seconds or goes past the memory limit.
- **SC-004**: A Snappy file of 1,000,000 rows and 10 columns of numbers and short text is read into records within 5
  seconds on x86-64. This is a target, not a measurement: D1's figure covers only assembling integers. If it is missed,
  the results show where the time goes before anything moves to C.
- **SC-005**: Reading a 2 GB file with row groups of 100,000 rows stays under 500 MB of memory.
- **SC-006**: `make test` passes, after Story 4 and at the end.
- **SC-007**: The results state how much `bin/vo` grows, and `vo check` of a program that doesn't import the module takes
  as long as before.

## Order

Story 4, then Story 1 with the description from Story 3 that it needs anyway, then Story 2, then the rest of Story 3.
Each is useful when the ones before it are done.

## Assumptions

- "Other formats than JSON" is answered here for Parquet only. CSV is in std since spec 117, and YAML is a separate
  decision.
- pyarrow and DuckDB are used only on a developer's machine, to make and check files.

## Sources

Read 2026-12-30: the [file format](https://parquet.apache.org/docs/file-format/) pages, the
[implementation status](https://parquet.apache.org/docs/file-format/implementationstatus/), and in
[apache/parquet-format](https://github.com/apache/parquet-format) `README.md`, `Encodings.md`, `Compression.md`,
`LogicalTypes.md`, `Encryption.md` and `src/main/thrift/parquet.thrift`. The plan works from `parquet.thrift` for field
numbers. The site and the repository's README disagree on the repetition level of a flat column (1 and 0); 0 is right.
