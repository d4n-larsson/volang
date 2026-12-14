# vo fmt

`vo fmt` rewrites source files in the one canonical layout, or with `--check` only lists the files that are not in it.

## Synopsis

```text
vo fmt [--json] [--check] PATH...
```

`PATH` is a `.vo` file or a directory (every `*.vo` file under it, recursively, in sorted order). Only
the files given are formatted, not the files they import, unlike `vo check FILE`, which follows the
imports. So `vo fmt --check main.vo` can pass while a module it imports is not formatted. Check a whole
program by its directory: `vo fmt --check .` or `vo fmt --check src`.

The canonical form (summed up in the reference's [Command line](../reference/command-line.md) section):
4-space indent, `{` on the same line, one statement per line, no blank lines inside blocks, one blank line
between items (none after a comment unless the source has one, because a comment right above an item is its
documentation), single spaces around binary operators and after `,` and `:`, parentheses only where needed
(an `and` written in parentheses inside an `or` keeps them), and effects in canonical order. Comments are
kept. A line over 100 characters is broken inside the
outermost list, argument list or `new` record that ends it, one item per line; a call's last list or
record argument keeps its bracket on the call's line, and operands of operators are never broken:

```text
    return web_app([
        on_get("/notes", list_notes),
        on_post("/notes", create),
        on_get("/notes/{id}", show)
    ]);
```

A header (`fn`, `test`, `prop`) over 100 characters gets its `uses` clause on its own line, one level
deeper; if the line before it is still too long, its parameters go one per line, with `) -> Type` (and
the clause, when that line fits) after them. Function types are never broken; an anonymous function's
parameters go one per line like a call's arguments:

```text
fn open_notes() -> result[Notes[uses file.read, file.write]]
    uses file.read("data/"), file.write("data/") {

export fn on_get[C, I: json, E: effects](
    pattern: str,
    op: fn(C, I) -> result[Response] uses E
) -> Route[C, E] {
```

`fmt` needs the files to parse but not to check, so a file with a type error is still formatted. A syntax
error in any of the files stops the command before it writes anything.

## Options

| Option | Meaning |
|---|---|
| `--json` | Report one JSON object per line (see [JSON output](json-output.md)). |
| `--check` | Change nothing; list the files that are not canonical, and exit with status 1 if there is one. |

## Output

Text, on stdout: one line per file that changed (`formatted main.vo`), or with `--check` per file that
would change (`not formatted: main.vo`), then `1 of 2 files changed` (or `1 of 2 files need formatting`).

With `--json`, one `fmt` record per file, changed or not, then a `summary` with `changed`:

```json
{"v":1,"kind":"fmt","file":"main.vo","changed":true}
{"v":1,"kind":"summary","command":"fmt","errors":0,"warnings":0,"truncated":0,"files":1,"changed":1}
```

Syntax errors are reported as `diagnostic` records, as by [vo check](check.md).

Files are replaced safely. The new text is written to a temporary file next to the source, which then
takes its place.

## Exit statuses

| Status | When |
|---|---|
| 0 | Done (files formatted, or with `--check` all already canonical). |
| 1 | `--check`: at least one file is not canonical. |
| 64 | Usage error, such as no path ([T0001](../errors/T0001.md)). |
| 65 | A file has a syntax error; nothing was written. |
| 66 | A path cannot be read ([T0002](../errors/T0002.md)). |

## Example

A program written without care for layout:

```vo
fn main() uses console{
  let x=(1+2)*3;
    if (x>2){print("big");}
}
```

```console
$ vo fmt --check main.vo
not formatted: main.vo
1 of 1 files need formatting
$ vo fmt --check --json main.vo
{"v":1,"kind":"fmt","file":"main.vo","changed":true}
{"v":1,"kind":"summary","command":"fmt","errors":0,"warnings":0,"truncated":0,"files":1,"changed":1}
$ vo fmt main.vo
formatted main.vo
1 of 1 files changed
$ vo fmt --check main.vo
0 of 1 files need formatting
```

Before and after:

```vo-fmt
fn main() uses console{
  let x=(1+2)*3;
    if (x>2){print("big");}
}
```

```vo
fn main() uses console {
    let x = (1 + 2) * 3;
    if x > 2 {
        print("big");
    }
}
```

The parentheses around `1 + 2` are needed and stay; those around the `if` condition are not and go.
`vo fmt --check .` in a CI job fails the job when any file under the directory is not formatted.
