# Implementation Plan: vo init starts a project from a template

**Branch**: `096-vo-init` | **Date**: 2026-12-10 | **Spec**: [spec.md](spec.md)

## Summary

A new command, `init`, in a new `src/init.c` (`cmd_init`). The templates are trees under a top-level
`templates/`, embedded by `tools/embed.py` beside std. `cmd_init` takes the template's files from the
embedded table and checks every target path first, without following links. If any target exists it
stops with T0016 and writes nothing. Otherwise it creates the missing directories and writes each file
with `O_CREAT|O_EXCL|O_NOFOLLOW`. If anything fails, it removes what it wrote and the directories it
created, then reports T0009. One Python script, `tests/init_templates.py`, starts a project from every
template, checks, tests and format-checks it, confirms that its `vo.effects` is current, and runs the
`web` project on a free port. Golden step cases fix the command's output and refusals.

## Design decisions

- **The template layout.** `templates/list` has one line per template, `NAME  DESCRIPTION`, in the
  order that `--list` prints them (`hello` first). `templates/NAME/` is the tree exactly as it is
  written, with paths relative to the project. A template's files are the files under its directory,
  `data/.gitignore` included. Nothing is generated at init time: no names to substitute and no
  effects to compute. The template's `vo.effects` is committed, and the test confirms it is current.
- **Embedding.** `embed.py` treats arguments under `templates/` separately from std: `templates/list`
  becomes `template_list` (and its length), and every other file goes into
  `const StdFile template_files[]` (same struct, path relative to `templates/`, in sorted order, ending
  with a zero entry). The Makefile gets `TEMPLATE_FILES := $(shell find templates -type f | LC_ALL=C sort)`,
  which is added to `embedded.c`'s prerequisites and to the `embed.py` call. No new struct and no new
  table format.
- **Where the code goes.** `src/init.c` holds `cmd_init` (about 150 lines of C), and `main.c` only
  dispatches to it. `main.c` already holds two commands' worth of file writing. `init`'s checks,
  writes and rollback stand alone and touch nothing else.
- **Arguments.** At most one positional argument, the template name, defaulting to `hello`. Two or more
  is T0001. `--list` is now accepted with `init` as well as `test`, so the `only_with("--list", "test")`
  check becomes `test` or `init`. `--list` with a positional argument is T0001. `--json` works as
  usual. Every other option is refused by the existing `only_with` checks, and `init` is added to the
  places where a command's own options are allowed.
- **Checking before writing.** For each target, `statx` with `AT_SYMLINK_NOFOLLOW`. Anything there
  (a file, a directory, a link, even a broken one) counts as existing. Every existing path is
  collected, in template order, and named in one T0016 message, and the command exits 65. A
  directory the template only needs (`src/`, `data/`) may already exist: only file targets are
  checked.
- **Writing.** Missing directories are created one at a time (`mkdirat`, 0755), and the ones this run
  made are recorded. Files are opened with `O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW` (0644) and written
  with `write_checked`. `O_EXCL` also catches a file that appears between the check and the write.
  On any failure, the files written so far are unlinked, the directories made are removed in reverse
  order (`unlinkat` with `AT_REMOVEDIR`), and the command exits 74 with T0009 naming the path that
  failed. This is the same message shape as `fmt`'s: "Cannot write `$1`."
- **Output.** Text is one `wrote PATH` line per file in template order, then `next:` and the
  template's next lines. The next lines are the last lines of `templates/NAME/src/main.vo`'s header
  comment that start with `#   vo `, so the comment the reader sees and the hint `init` prints come
  from one place. `web`'s address line is a third such comment line. JSON is one `init` record
  `{"v":1,"kind":"init","template":NAME,"files":[...]}`; `--list --json` gives one `template` record
  per line of `templates/list`.
- **T0016 `init_would_overwrite`.** The message is "`vo init` would overwrite $1: nothing was written.
  Run it in an empty directory, or move those files away." $1 is the backquoted paths joined with ", ".
  It goes in the catalog `docs/errors.md`, with an example, and in the exit-status table under 65.
- **The `hello` template.** `src/main.vo` holds a pure function, `fn greeting(name: string) -> string`,
  a `main` that prints `greeting("vo")` and uses `console`, and one `test` block. Its header comment
  gives the run and test lines. `src/vo.effects` comes from `vo effects --update`.
- **The `web` template** is cut down from `examples/notes-api`, keeping its shape and dropping
  metrics, logging, readiness and the recording:
  - `src/main.vo` serves `app.items_app()` with `web.serve_app("8080", 4, app.open_items, ...)`.
  - `src/app.vo` holds the `Items` storage record (SQLite through `std.sqlite`, `data/app.db`, its
    table made on open), the five routes of the spec, 400 with a reason for a missing, empty or too
    long text, 404, a `memory()` storage on `sqlite.open_memory()` for tests, and one test per route
    through `web.handle_request`, each with `@spec`.
  - `src/vo.spec` holds FR-001 for listing and adding items, FR-002 for reading and deleting one item,
    FR-003 for refused bodies and unknown paths, and FR-004 for `/health`.
  - `data/.gitignore` holds `*` and `!.gitignore`.
  - The `.vo` files total at most 150 lines (SC-003, asserted by the test).
- **The run test.** `init_templates.py` replaces `8080` with a free port in the copy's `src/main.vo`
  and `src/vo.effects`. 8080 belongs to kvittra on the development machine. The script starts
  `vo run src/main.vo`, waits for the port, sends `GET /health` and expects 200, then sends SIGTERM
  and expects exit status 0.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One command with no prompts. Its output names the next commands. The result passes check and test as soon as it is written. | Pass |
| II. Machine-readable feedback | `init` and `template` JSON records. T0016 is in the catalog, with documented exit statuses. | Pass |
| III. Determinism | The embedded bytes are written in a fixed order, with no clock, randomness or network. | Pass |
| IV. Test-first | The step cases and `init_templates.py` are written first and fail before `cmd_init` exists. | Pass |
| V. Minimal surface | One command, one new option use (`--list`), two templates, and no names or variables in templates. | Pass |
| VI. Backend services | `web` is the shape of a service as `notes-api` does it, cut to what a start needs. | Pass |

## Project Structure

- New: `templates/list`, `templates/hello/src/{main.vo,vo.effects}`,
  `templates/web/src/{main.vo,app.vo,vo.effects,vo.spec}`, `templates/web/data/.gitignore`,
  `src/init.c`, `tests/init_templates.py`, `tests/cases/init/*/` (step cases), and
  `site/docs/tools/init.md`.
- Changed:
  - `tools/embed.py` and the `Makefile` (`TEMPLATE_FILES`, the embed rule, `init_templates.py` in the
    `make test` script list)
  - `src/vo.h` (`template_files`, `template_list`, `cmd_init`)
  - `src/main.c` (`CMD_INIT`, `cmd_names`, the two command lists in usage errors, `--list`, and
    dispatch)
  - `docs/errors.md` (T0016)
  - `docs/reference.md` (Command line)
  - `site/docs/tools/{exit-statuses,json-output}.md`
  - `tools/site.py` (`TOOLS`)
  - `site/docs/start/first-program.md`
  - `README.md` (the commands list)
  - `CHANGELOG.md`

## Complexity Tracking

- ponytail: the check and the write are separate steps. A file that appears between them hits `O_EXCL`
  and leads to a rollback, not an overwrite. A directory that is removed between them makes the run fail
  with T0009. Neither needs a lock.
- ponytail: the rollback removes only what this run made. If a file is removed by someone else
  during the run, the rollback ignores the error (`ENOENT`).
