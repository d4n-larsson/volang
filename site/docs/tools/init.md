# vo init

`vo init` starts a project in the current directory from a template, and prints the commands to run next.

## Synopsis

```text
vo init [--json] [TEMPLATE]
vo init --list [--json]
```

`TEMPLATE` defaults to `hello`. The templates are built into `vo`, so `vo init` needs no network, and a
template always matches the toolchain that writes it. A project made from `hello` or `web` passes `vo check`,
`vo test` and `vo fmt --check` as written, and its `vo.effects` is up to date.

| Template | Writes |
|---|---|
| `hello` | `src/main.vo`: a pure function, its test, and a `main` that prints; `src/vo.effects` |
| `web` | a JSON service on SQLite: `src/main.vo` serves it on port 8080 with 4 workers; `src/app.vo` holds the routes (`GET` and `POST /items`, `GET` and `DELETE /items/ID`, `GET /health`) and a test for each, run on a database in memory; `src/vo.spec` lists the requirements the tests name; `src/vo.effects`; `data/.gitignore` (the database, `data/app.db`, is not committed) |
| `skill` | `.claude/skills/vo-spec/SKILL.md`: instructions for an AI agent, in the format Claude Code reads (see below) |

`vo init` never overwrites. It first checks every file it would write. If any of them already exists (a
link counts, even a broken one), it names them all and writes nothing
([T0016](../errors/T0016.md)). Other files in the directory, such as a `README.md` or `.git/`, don't
matter, and `src/` may already exist. If a write fails, `vo init` removes the files and directories it
made and reports [T0009](../errors/T0009.md), so the directory is left as it was.

## The agent skill

`vo init skill` adds to a project, new or old, what an AI agent needs to know to build from
[requirements](../guide/requirements.md). Claude Code finds the file by itself and uses it when you ask for a new program or a
change in what one does. The agent then writes the requirements in `vo.spec` and shows them to you before it writes code,
gives each a test, and tells you what `vo spec status` says is proven. It is not used for a bug fix or a rename.

It is an ordinary file in your project: read it, change it and commit it. `vo init` does not update a copy that is there.
To get the one of a newer `vo`, move yours away first.

## Options

| Option | Meaning |
|---|---|
| `--list` | List the templates, one per line: the name, then what it holds. Writes nothing. |
| `--json` | One `init` record (the template and the files written), or with `--list` one `template` record per template (see [JSON output](json-output.md)). |

## Output

One `wrote PATH` line per file, then the commands to run next. These are taken from the header comment
of the template's `src/main.vo`, so they are also in the file.

## Exit statuses

| Status | When |
|---|---|
| 0 | The project was written, or the templates listed. |
| 64 | An unknown template, more than one template name, or a template name with `--list` ([T0001](../errors/T0001.md)). |
| 65 | A file it would write already exists ([T0016](../errors/T0016.md)). Nothing was written. |
| 74 | A file could not be written ([T0009](../errors/T0009.md)). What was written is removed. |

## Example

```console
$ mkdir items && cd items && vo init web
wrote data/.gitignore
wrote src/app.vo
wrote src/main.vo
wrote src/vo.effects
wrote src/vo.spec
next: vo run src/main.vo
      vo test src/main.vo
      http://localhost:8080/items
$ vo init web
error[T0016]: `vo init` would overwrite `data/.gitignore`, `src/app.vo`, `src/main.vo`, `src/vo.effects`, `src/vo.spec`: nothing was written. Run it in an empty directory, or move those files away.
```
