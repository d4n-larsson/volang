# Feature Specification: vo init starts a project from a template

**Feature Branch**: `096-vo-init`

**Created**: 2026-12-10

**Status**: Implemented (2026-12-10; not released)

**Input**: a `vo init` that sets up a baseline project, with options later to start from templates for
particular kinds of program.

Review (2026-12-10):
- **A bare project is not worth a command by itself.** A vo project has no required manifest: `vo.effects`
  comes from `vo effects --update`, `vo.packages` from `vo package`, and `vo.spec` is optional. A
  baseline alone would write one `main.vo` that is shorter to type than to look up. So the baseline and
  templates ship together, and the baseline is just the smallest template (`hello`), not a separate path.
- **The value is in the templates.** What is hard to get right from nothing is a service: the grants
  (`serve("PORT")`, `file.read("data/")`, `file.write("data/")`), `web.serve_app` and its workers,
  routing as a pure function tested without a network, the database under `data/`, and a current
  `vo.effects`. `examples/notes-api` shows all of this, but it is 367 lines and teaches much more
  (metrics, readiness, logging, record/replay), so you can't just copy it as a place to start.
- **Templates are their own small programs, tested like the examples.** They are separate from
  `examples/` so the examples can keep teaching everything they teach and the templates can stay short.
  `make test` starts a project from each template and checks and tests it. That way a template cannot
  go stale against the language or std.
- **The templates ship inside `vo`**, as the standard library does. `vo init` needs no network, and a
  template always matches the toolchain that writes it.
- **It never overwrites.** It runs in the current directory and refuses before writing anything if any
  file it would write already exists.
- **Evidence:** the reports from the agent experiments (voledger, vositegen, vorelay, veamo) do not name
  project setup as a problem. Those agents start from kits. The case for this is a person or agent
  starting with nothing but the toolchain. So the scope stays small: two templates, and more templates
  get their own specs when a need shows up.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A first project (Priority: P1)

A developer with `vo` on their PATH, in an empty directory, runs `vo init` and gets a program that
runs and whose tests pass, and is told the commands to run next.

**Independent Test**: in an empty temporary directory, `vo init` exits 0. Then `vo check src/main.vo`,
`vo test src/main.vo` and `vo run src/main.vo` each exit 0, and `vo fmt --check src/main.vo` finds
nothing to change.

**Acceptance Scenarios**:

1. **Given** an empty directory, **When** `vo init` runs, **Then** it writes `src/main.vo` (a `main`
   that prints a greeting made by a pure function, one `test` block for that function, and a header
   comment with the `vo run` and `vo test` lines) and `src/vo.effects` (current for that file), and prints
   the files it wrote and then the next commands:
   ```text
   wrote src/main.vo
   wrote src/vo.effects
   next: vo run src/main.vo
         vo test src/main.vo
   ```
2. **Given** that project, **When** `vo check src/main.vo` runs, **Then** no diagnostics (the effects
   record is current).
3. **Given** `vo init hello`, **Then** the same as `vo init`.

### User Story 2 - A web service (Priority: P1)

A developer runs `vo init web` and gets a small JSON service on SQLite that runs and whose tests pass
without a network, and that shows the shape `examples/notes-api` uses.

**Independent Test**: in an empty temporary directory, `vo init web` exits 0, then `vo check`,
`vo test` and `vo fmt --check` pass on `src/main.vo`. A run started with `vo run src/main.vo` answers
`GET /health` and stops on SIGTERM with status 0 (the test uses its own port: see Assumptions).

**Acceptance Scenarios**:

1. **Given** an empty directory, **When** `vo init web` runs, **Then** it writes:
   - `src/main.vo`: `main` with its grant (`console`, `serve("8080")`, `file.read("data/")`,
     `file.write("data/")`, and whatever `web.serve_app` needs), serving the app with
     `web.serve_app` and a fixed number of workers. Its header comment gives the run and test lines.
   - `src/app.vo`: one resource (items with an id and a text) kept in `data/app.db`, the routes
     `GET /items`, `POST /items`, `GET /items/{id}`, `DELETE /items/{id}` and `GET /health`, a refused
     body answered 400 with the reason, unknown routes 404, routing as a function tested through
     `web.handle_request` on an in-memory database (`sqlite.open_memory`), and tests for each route.
   - `src/vo.effects` (current) and `src/vo.spec` (one requirement per route group, each linked to its tests with
     `@spec`, so that `vo spec status src/main.vo` shows them all covered).
   - `data/.gitignore` (ignores everything in `data/` but itself, so `data/` exists and the database
     is not committed).
2. **Given** that project, **When** `vo test src/main.vo` runs, **Then** every test passes and none
   opens a port or a file outside memory.
3. **Given** `vo init web`, **Then** the printed next commands are the run and test lines, and a third
   line names the address (`http://localhost:8080/items`).

### User Story 3 - Seeing the templates (Priority: P2)

A developer or agent asks which templates exist.

**Acceptance Scenarios**:

1. **Given** `vo init --list`, **Then** one line per template, name then a short description, in a
   fixed order (`hello` first), and nothing is written:
   ```text
   hello  a program with a pure function and its test (the default)
   web    a JSON service on SQLite under data/, its routes tested without a network
   ```
2. **Given** `vo init --list --json`, **Then** one `template` record per template:
   `{"v":1,"kind":"template","name":"web","description":"..."}`.

### User Story 4 - Never overwriting (Priority: P1)

A developer runs `vo init` where a project already is.

**Acceptance Scenarios**:

1. **Given** a directory where any file the template would write already exists, **When** `vo init`
   runs, **Then** it writes nothing, names every such file in one new toolchain error (T0016
   `init_would_overwrite`), and exits 65.
2. **Given** a directory with other files that the template would not write (a `README.md`, a `.git/`),
   **Then** `vo init` writes its files and leaves the others alone.
3. **Given** an unknown template name, **Then** T0001 (usage) names the known templates; exit 64.
4. **Given** a file that cannot be written (a read-only directory), **Then** T0009 (cannot be written)
   and exit 74. Files written before the failure are removed, so a failed init leaves the directory as
   it found it.

### Edge Cases

- `vo init` with extra arguments (two template names, a path): T0001, exit 64. The directory is always
  the current one, so `mkdir x && cd x && vo init` is how to start somewhere else.
- `src/` exists but is empty, or holds unrelated files: allowed. Only files the template writes count.
- `--json` without `--list`: one `init` record listing the files written,
  `{"v":1,"kind":"init","template":"hello","files":["src/main.vo","src/vo.effects"]}`, and no text.
- Line endings and permissions: files are written as in the template (LF), mode 0644, directories 0755.
- A symlink where a file would go counts as existing (refused, not followed).

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: `vo init [TEMPLATE]` writes the files of TEMPLATE (default `hello`) into the current
  directory, creating `src/` and `data/` as needed, then prints the files it wrote and the next
  commands.
- **FR-002**: Two templates: `hello` (User Story 1) and `web` (User Story 2).
- **FR-003**: A project made by any template passes `vo check`, `vo test` and `vo fmt --check` on
  `src/main.vo` with no diagnostics, without a network, and its `vo.effects` is current.
- **FR-004**: `vo init` refuses before writing if any file it would write exists (T0016, exit 65), and
  leaves no partial project after a write failure (T0009, exit 74).
- **FR-005**: `vo init --list` lists the templates, as text or JSON records, and writes nothing.
- **FR-006**: The templates are built into `vo`. `vo init` reads no file outside the current directory
  and opens no connection.
- **FR-007**: `make test` starts a project from every template in a temporary directory and checks,
  tests and format-checks it, in the same way it already does for `examples/`.
- **FR-008**: Documentation: a `site/docs/tools/init.md` page (synopsis, templates, options, output,
  exit statuses, example), the command in the reference's command-line section and in the
  exit-status tables, T0016 in the catalog, and a short "Starting a project" section in
  `site/docs/start/first-program.md` pointing to `vo init` and `vo init web`.

## Success Criteria *(mandatory)*

- **SC-001**: For each template, a project made in an empty directory passes check, test and
  format-check (FR-007, in `make test`).
- **SC-002**: The refusals of User Story 4 appear exactly, and leave the directory byte-for-byte as it
  was (golden cases).
- **SC-003**: The `web` template's `src/` is at most about 150 lines of vo, so that a reader can take
  it in whole.
- **SC-004**: Every existing golden case is unchanged.

## Assumptions

- The templates live in a top-level `templates/NAME/` directory (the tree as it is written, plus one
  description line) and are embedded with the standard library. Adding a template means adding a
  directory. The plan decides the exact embedding.
- `src/` with `main.vo` follows the layout of `examples/`, and every example's run line already uses it.
- The `web` template's port is 8080, as in the examples and the docs. The run test in User Story 2 uses a
  copy with another port (8080 is taken on the development machine).
- No project name or module name: nothing in a vo project needs one.
- Out of scope: more templates (a CLI with files, workers, server-sent events, WebSockets: each its own
  spec when wanted), an `init` tool in `vo mcp`, `vo init` in another directory, and `git init`.
