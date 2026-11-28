# Contract: `vo.spec` and the language (spec 064)

## The file

Found from the entry file: its directory, then each directory above (as `vo.effects`). One per
program. Written by hand; no command rewrites it. A package's `vo.spec` is not read when the package
is imported.

```text
file    = { line "\n" }
line    = "" | comment | entry | budget
comment = "#" any-text
entry   = ID " " sentence
budget  = "    " ( "pure" | "uses " effects )
```

- `ID`: parts of letters, digits, `-` and `_`, separated by `/` (spec 012). Not `uses`, not `pure`.
  Each ID once.
- `sentence`: to the end of the line; not empty; no control character; no space at either end.
- `budget`: only on the line right after an entry, at most one. `effects` is what follows `uses` in a
  function of the entry file: effects, scopes (string literals or the entry file's constants), effect
  sets. No effect parameters.
- A line is at most 1,024 bytes; the file at most 1 MiB.

Every malformed line is reported, in one pass, with the program's own diagnostics.

## Annotations

`@spec("ID", ...)` goes on the line right above a `fn`, `test` or `prop`. On a function it changes
nothing about how the function checks or runs, except the budget check. On anything else: E0117.

## Holes

```vo
return todo("FR-001", "append the note, return its id");
```

`todo(what)` is unchanged. `todo(id, what)`: `id` is a string literal with the shape of an ID (E0118).

- W0601: `Hole for `FR-001`: `"append the note, return its id"` needs a value of type `result[int]`.`
  and the diagnostic record has `"spec":"FR-001"`.
- R0011: `Hole reached (FR-001): append the note, return its id.` and the runtime error record has
  `"spec":"FR-001"`.

## With and without `vo.spec`

| | no `vo.spec` | with `vo.spec` |
|---|---|---|
| ID in `@spec` or `todo` | shape only (E0118) | must be defined (E0125) |
| `@spec` on `fn`, `todo(id, what)` | accepted | accepted |
| budgets | none | E0514 in `vo check`, `vo build`, `vo spec status` |
| `vo query specs` | IDs that something names, sorted | every defined ID, in file order |
| `vo impact` | as before this spec | also lists requirements |
| `vo spec status` | T0015 | the report |

Everything else a program without `vo.spec` prints is byte-identical to the previous release.
