# Data model: schema migrations

## In the toolchain (`src/migrations.c`)

| Entity | Fields | Rules |
|---|---|---|
| Set | name; files (in number order); used_with_sqlite (set by the checker) | name `[A-Za-z0-9_]+`; found under `migrations/` (R1); at most 4,096 files and 64 MiB over all sets |
| Migration file | number; name (the file name); bytes; path (for diagnostics; registered with `file_add` only when one points into it) | name `[0-9]+_[A-Za-z0-9_]+\.sql`; numbers 1..n with no gap or repeat; 1 byte to 1 MiB; statements complete; no transaction statement, no `?` |

Sources: the disk (`vo check`, `run`, `test`, `build`, `impact`), or payload records of kind 6 in a built
executable (never both).

## In vo (`std.migrations`)

| Type | Fields | Notes |
|---|---|---|
| `File` | `number: int`, `name: str`, `text: str`, `sha256: str` | `sha256` is the lowercase hex of the file's bytes |
| `Set` | `name: str`, `files: list[File]` | from `named(LITERAL)` |
| `Applied` | `number: int`, `name: str`, `sha256: str` | one bookkeeping row of the set |

## In each database: `vo_migrations`

| Column | SQLite | Postgres | Meaning |
|---|---|---|---|
| `set_name` | text | text | the set |
| `number` | integer | integer | the file's number |
| `name` | text | text | the file's name when applied |
| `sha256` | text | text | the hash of what ran (or was taken over) |
| `how` | text | text | `run` or `taken_over` |
| `applied_at` | none (R9) | timestamptz, default `now()` | the server's time |

Key `(set_name, number)`.

## Comparing a set with its rows (`migrations.missing`)

For each row, in number order:
1. no file of that number in the set, or a file of that number with another name → `newer` (the
   highest such row is named);
2. a file with that number and name but another hash → `changed`;
3. else the file is applied.

The files without a row, in order, are missing. A row for number k with no row for some j < k cannot
arise from these operations (they apply in order); a database edited by hand that has one gets the
missing file j applied, which then fails or succeeds as SQL does.

## States of a set in one database

```text
no table / no rows ──migrate──▶ applied 1..k ──migrate──▶ applied 1..n (up to date)
        │                            ▲
        └──take_over(N)──────────────┘ (rows 1..N, how = taken_over)

any state ──a file edited or a newer row──▶ refused (changed / newer): nothing applies until the
program's files match the rows again
```

A failed file leaves the set at its previous state (its transaction rolled back).
