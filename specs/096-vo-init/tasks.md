---

description: "Task list for vo-lang spec 096: vo init starts a project from a template"
---

# Tasks: vo init starts a project from a template

## Phase 1: Setup

- [ ] T001 `templates/list` (`hello` and `web` with the descriptions of User Story 3) and
  `templates/hello/src/main.vo` as in the plan. Check and test it with today's `bin/vo`, then write its
  `vo.effects` with `vo effects --update` and confirm that `vo fmt --check` passes.
- [ ] T002 `tools/embed.py`: `templates/list` becomes `template_list`/`template_list_len`, and the other
  `templates/` files go into `template_files[]` (paths relative to `templates/`). Then the `Makefile`
  (`TEMPLATE_FILES`, the prerequisites and the embed call) and the `vo.h` declarations. `make` builds,
  and `build/embedded.c` holds the hello files.

## Phase 2: User Story 1 - A first project (Priority: P1) 🎯 MVP

- [ ] T003 [US1] Write the step cases `tests/cases/init/hello/` and `tests/cases/init/hello_named/`:
  - `hello/`: `vo init`, then `vo check src/main.vo`, `vo test src/main.vo` and `vo run src/main.vo`.
    `keep src/main.vo src/vo.effects`, with `expected/` copied from `templates/hello/`. The output is
    exactly User Story 1's.
  - `hello_named/`: `vo init hello` gives the same output.
- [ ] T004 [US1] Write `tests/init_templates.py` (`--quick`), covering every template named in
  `templates/list`, each in a fresh temporary directory:
  - `vo init NAME` exits 0, and the files written are exactly the template's files.
  - `vo check`, `vo test` and `vo fmt --check` pass on `src/main.vo`, and `vo effects --update` leaves
    `src/vo.effects` unchanged.
  - For `web` only: the `.vo` line budget, and the run on a free port (see the plan).
  - `--quick` skips the run.
- [ ] T005 [US1] Run T003 and T004 and confirm they fail, because `init` is an unknown command.
- [ ] T006 [US1] Add `CMD_INIT` and `"init"` in `cmd_names`, put `init` in both command lists of the
  usage errors, and dispatch to `cmd_init` once options are read.
- [ ] T007 [US1] Write `src/init.c` `cmd_init`. It resolves the template (default `hello`), checks the
  targets (with T0016, which is Phase 5), creates the directories, writes with `O_EXCL|O_NOFOLLOW`,
  rolls back with T0009, and prints the text output (`wrote` lines, `next:` from the header comment).
- [ ] T008 [US1] T003 and T004 (hello) pass.

## Phase 3: User Story 2 - A web service (Priority: P1)

- [ ] T009 [US2] Write `templates/web/`, cut down from `examples/notes-api` as in the plan: `src/main.vo`,
  `src/app.vo`, `src/vo.spec`, `data/.gitignore`, and `src/vo.effects` from `vo effects --update`.
  Check it, test it, format-check it, confirm that `vo spec status src/main.vo` shows every
  requirement proven, and keep it at 150 lines or fewer.
- [ ] T010 [US2] Write the step case `tests/cases/init/web/`: `vo init web` (its output, including the
  address line), then `vo test src/main.vo`, and `keep` every file, with `expected/` copied from
  `templates/web/`.
- [ ] T011 [US2] Run `init_templates.py` in full, including the run of `web` on a free port, and confirm it
  passes.

## Phase 4: User Story 3 - Seeing the templates (Priority: P2)

- [ ] T012 [US3] Write the step cases `tests/cases/init/list/` (`vo init --list`, and
  `vo init --list --json`) and `tests/cases/init/json/` (`vo init --json` gives the `init` record).
  Confirm they fail.
- [ ] T013 [US3] Accept `--list` with `init` in `main.c`'s option checks, and add `--list` and `--json`
  output to `cmd_init`. Refuse `--list` with a template name (T0001). T012 passes.

## Phase 5: User Story 4 - Never overwriting (Priority: P1)

- [ ] T014 [US4] Write the step cases in `tests/cases/init/`:
  - `exists/`: write `src/vo.effects` and `data/.gitignore`, then `vo init web` gives T0016 naming
    both, with exit 65 and both files kept unchanged.
  - `twice/`: `vo init` twice; the second exits 65.
  - `others/`: a `README.md` and a `src/notes.txt` are left alone, and `init` succeeds.
  - `link/`: `symlink nowhere src/main.vo` gives T0016.
  - `unknown/`: `vo init nope` gives T0001 naming hello and web, with exit 64.
  - `args/`: `vo init hello web` gives T0001.
  - `unwritable/`: `mkdir src`, `chmod 555 src`, then `vo init web` gives T0009 with exit 74.
- [ ] T015 [US4] In `init_templates.py`, after `exists` and `unwritable`, list the directory and compare
  it with the listing before the run, which must be the same tree and bytes. This covers the rollback,
  including the removal of `data/`.
- [ ] T016 [US4] Add T0016 `init_would_overwrite` to `docs/errors.md` (fixable no, exit 65, example).
  `tests/catalog.py` and `tests/message_style.py` pass. T014 and T015 pass.

## Phase 6: Polish

- [ ] T017 [P] Write `site/docs/tools/init.md`: synopsis, templates, options (`--list`, `--json`),
  output, exit statuses (0, 64, 65, 74) and an example. Add `init` to `TOOLS` in `tools/site.py`.
- [ ] T018 [P] Update `docs/reference.md` Command line, `site/docs/tools/exit-statuses.md` (65: T0016,
  74: `init`, and the by-command table), and `site/docs/tools/json-output.md` (`init` and `template`
  records).
- [ ] T019 [P] Add a short "Starting a project" section to `site/docs/start/first-program.md`
  (`vo init`, `vo init web`, `vo init --list`). Add the command to `README.md`'s command list.
- [ ] T020 [P] Add `tests/init_templates.py --quick` to the `make test` script list in the `Makefile`.
- [ ] T021 [P] Update `CHANGELOG.md`.
- [ ] T022 Run `make quick`, then `tests/run.sh tests/cases/init` and `tests/steps.py tests/cases/init`,
  then `tests/init_templates.py` in full, then `make test` once. Then write `results.md`, set the
  status and commit.
