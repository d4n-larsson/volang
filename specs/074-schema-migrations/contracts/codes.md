# Contract: catalog codes (spec 074)

Each new code gets an entry in `docs/errors.md` with a broken and a fixed example, and at least one
golden case (`tests/cases/migrations/`). No existing code changes meaning.

| Code | Name | Exit | Fixable | Trigger |
|---|---|---|---|---|
| E0126 | `migration_name` | 65 | no | an entry of `migrations/` that is not a set directory named `[A-Za-z0-9_]+`, or an entry of a set that is not a file named `NUMBER_NAME.sql`; dot files are skipped. At the path. |
| E0127 | `migration_numbering` | 65 | no | a set whose numbers are not 1, 2, 3, ...: a repeat (at the later file, naming both), a gap (at the file after it, naming the missing number), a first number other than 1. |
| E0128 | `migration_content` | 65 | no | an empty file, a file over 1 MiB, not UTF-8, an unclosed quote, comment or `$tag$` body, a statement that begins or ends a transaction; more than 4,096 files or 64 MiB in all. At the bytes. |
| E0129 | `migration_set` | 65 | no | `migrations.named` given something other than a literal or constant, or a name that is not one of the program's sets. At the argument. |

## Changed triggers of existing codes

| Code | Change |
|---|---|
| E0323 | may point into a migration file: the first statement of a SQLite set (one a `std.sqlite` migration operation names as `migrations.named(LITERAL)`) that fails when the set is applied to an empty database, including schema errors, a `?` parameter and `'now'`. |
