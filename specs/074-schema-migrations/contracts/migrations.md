# Contract: schema migrations

## Files

```text
DIR/                      the entry file's directory (no ancestor is searched)
└── migrations/
    ├── store/            a set: [A-Za-z0-9_]+
    │   ├── 0001_initial.sql
    │   └── 0002_replies.sql      [0-9]+ _ [A-Za-z0-9_]+ .sql, numbers 1, 2, 3, ... (leading zeros ignored)
    └── cache/
        └── 1_entries.sql
```

A file: one or more statements, at most 1 MiB; no transaction statements, no `?` parameters, no
`'now'` (SQLite). Dot files are skipped; any other entry in a set is E0126.

## std.migrations

```text
import std.migrations;

# A migration file of the program: its number, its name (the file name), its text and its SHA-256 (hex).
export type File = record { number: int; name: str; text: str; sha256: str; }

# A named set of the program's migration files, in number order.
export type Set = record { name: str; files: list[File]; }

# The set of that name: name is a literal or a constant, checked by vo check (E0129). No effect.
export fn named(name: str) -> Set

# What the bookkeeping table says of one applied file (read by the engines' operations).
export type Applied = record { number: int; name: str; sha256: str; }

# The files of s not yet applied, in order, given the set's rows; err("changed: ...") or
# err("newer: ...") when the rows and the files disagree. Pure: both engines decide with it.
export fn missing(s: Set, applied: list[Applied]) -> result[list[File]]
```

## std.sqlite (and the postgres package's `client`, the same four)

```text
# Applies every file of s the database lacks, in order, each in its own transaction with its row in
# vo_migrations, holding the database's write lock (waiting at most 60 s); the names applied.
export fn migrate[E: effects](db: Database[uses E], s: migrations.Set) -> result[list[str]] uses E

# migrate, stopping after file number (for tests of one migration, and for steps).
export fn migrate_to[E: effects](db: Database[uses E], s: migrations.Set, number: int) -> result[list[str]] uses E

# The names of the files the database lacks ([] when up to date), or the err migrate would give. Changes
# nothing: no table, no lock.
export fn migration_status[E: effects](db: Database[uses E], s: migrations.Set) -> result[list[str]] uses E

# Notes files 1 to number of s as applied (taken over) without running them; err("refused: ...") when
# the set already has rows.
export fn take_over[E: effects](db: Database[uses E], s: migrations.Set, number: int) -> result[void] uses E
```

Use, once in `main` before serving, and in a test:

```text
let db = try sqlite.open("app.db");
let applied = try sqlite.migrate(db, migrations.named("store"));

test "a reply is saved" {
    let db = sqlite.open_memory();
    expect sqlite.migrate(db, migrations.named("store")) == ok(["0001_initial.sql", "0002_replies.sql"]);
    ...
}
```

## Errors (the first word is the kind)

| Text | When |
|---|---|
| `changed: NAME was edited after it was applied` | a row's hash differs from the file's |
| `newer: the database has NAME, which this program does not` | a row's number is past the set's last file (the highest such named) or names another file |
| `failed: NAME line N: KIND: MESSAGE` | a statement of the file failed; nothing of the file stays |
| `busy: another process held the migration lock for 60000 ms` | the lock was not had in time |
| `refused: SET already has applied migrations` | a takeover of a set with rows |
| `error: no file number N in SET` | `migrate_to` or `take_over` past the last file, or below 1 |
| the engine's own (`readonly: ...`, `connection: ...`) | as for any statement |

## Diagnostics

| Code | Name | Reported for |
|---|---|---|
| E0126 | `migration_name` | a set or file name not of the form; another entry in a set |
| E0127 | `migration_numbering` | a repeated number (both files), a missing number, a first number other than 1 |
| E0128 | `migration_content` | an empty file, a file over 1 MiB, an unclosed quote, comment or `$$` body, a transaction statement, a `?` parameter |
| E0129 | `migration_set` | `migrations.named` with a set that does not exist, or an argument that is not a literal or constant |
| E0323 | `sql_invalid` (existing) | in a SQLite set: the first statement that fails when the set is applied to an empty database, at its place in the file |

## Bookkeeping table

```sql
-- SQLite
create table vo_migrations (set_name text not null, number integer not null, name text not null,
    sha256 text not null, how text not null, primary key (set_name, number));
-- Postgres
create table vo_migrations (set_name text not null, number integer not null, name text not null,
    sha256 text not null, how text not null, applied_at timestamptz not null default now(),
    primary key (set_name, number));
```

`how` is `run` or `taken_over`. Postgres's lock is `pg_advisory_xact_lock(7623198501)` (documented).

## vo impact

```text
migration added    migrations/store/0003_tags.sql
migration edited   migrations/store/0001_initial.sql   (a database that applied it refuses this program)
migration removed  migrations/store/0002_replies.sql   (a database that applied it refuses this program)
```

`--json`: entries with `"role":"migration_added"|"migration_edited"|"migration_removed"` and the summary
counts `migrations_added`, `migrations_edited` (edited and removed).

## Built executables

Payload record kind 6: the path below `migrations/` (`store/0001_initial.sql`), then a kind-4 record with
its bytes. An executable with migrations reads them only from its payload.

## Recording

SQLite: `{"v":1,"kind":"sql","op":"script","db":N,"file":"NAME","sql":"TEXT", ...outcome}`. Postgres: the
TCP recording, unchanged.
