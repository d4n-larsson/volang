# Results: vo init starts a project from a template

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-10

`vo init [TEMPLATE]` (`src/init.c`, about 200 lines) writes a template embedded from `templates/` by
`tools/embed.py` (`template_files`, `template_list`). It checks every target first, without following
links, and refuses with T0016 (exit 65) before writing anything. It writes each file with `O_EXCL|O_NOFOLLOW`,
and a failed write removes what the run wrote and made (T0009, exit 74). `--list` and `--json` work as
specified. There are two templates: `hello` (15 lines) and `web` (`src/main.vo` and `src/app.vo`,
148 lines of vo; four routes and `/health`, four tests on an in-memory database, `vo.spec` with
FR-001 to FR-004, all proven).

| Criterion | Result |
|---|---|
| SC-001 | `tests/init_templates.py` makes a project from each template in an empty temporary directory. The written tree equals `templates/NAME` byte for byte. `check`, `test` and `fmt --check src` pass, and `effects --update` changes nothing. In full mode, `web` runs on a free port, answers `GET /health` with 200 and stops on SIGTERM with 0. `make test` runs it with `--quick` (no run). |
| SC-002 | 12 step cases in `tests/cases/init/`. Failing before the change, passing after. `exists/` and `link/` give T0016 and the files are unchanged. `unwritable/` gives T0009, and a second `vo init web` then succeeds, which shows the rollback left nothing. `init_templates.py` also compares the whole directory before and after both refusals. |
| SC-003 | `web` is 148 lines of vo (asserted at 150 or fewer). |
| SC-004 | Four expected outputs changed. Three name the command list in T0001 (`cli/unknown_command`, `cli/unknown_command_json`, `build/damaged`) and now include `init`. `test/list_with_run` says that `--list` works with `test` or `init`. No other golden or step case changed. `make test` passes. |

Deviations from the plan:
- **The next commands** are every header-comment line of `src/main.vo` that starts with `#   `, not
  only the ones starting with `#   vo `. This way `web`'s address line needs no second rule.
- **Step cases don't `keep` the written files.** `init_templates.py` compares every file with
  `templates/` byte for byte, and copies under `expected/` would be a second place to update on every
  template change.
- **`web` has no error variant and no `web.typed`.** Its operations return `result[http.Response]`
  (a database error is answered 500 by std.web) and answer 404 with `web.problem_reply`. Rows are read
  with `sqlite.query_as`. Both are shorter than `notes-api`'s pattern and fit the line budget.
- **An empty text is 422, not 400.** That is std.web's answer to a body that parses but fails `@size`.
  `vo.spec` and the test say so.
- **The reference** was at its budget (15,200 tokens) before the change. To make room for the synopsis
  line, the `lsp` bullet no longer lists the protocol's features, which the site's lsp page has.
  The reference's exit-status table is unchanged: T0009's row there already covers this case.

Long tests (run 2026-12-10):
- The instrumented build (ASan, UBSan): 1,653 of 1,654 golden cases. The `vo init` step cases and
  `init_templates.py` pass with no report.
- GC stress at interval 1: the golden cases pass, and so do all 429 step cases.
- ARM64 and RISC-V under qemu: 1,654 golden cases and every step case pass on each.
- Timeouts under the parallel load, all of which pass alone:
  - `image/fit_sizes` (instrumented, and RISC-V)
  - `workers/exchange` and `run/oom_small` (stress)
  - `image_check.py` (RISC-V)

They found a bug that predates this spec: `term_rec` in `src/terminal.c` did not root the value while it
allocated the event's name, so under stress a recorded `key_mode()` error became `"mode"`
(`terminal/replay`). A stress build of 5b4d1f6f fails the same way. Fixed in the same change.

They also found a hang in a test: `held_ws.Client.read` restarted its wait at every ping. Under qemu
(SLOW=20) a 2 s wait is 40 s, longer than the server's 25 s ping interval, so `rooms.py`'s replay group
never returned. `read` now keeps one deadline.

Under qemu, `detached.py` `survive/kill` and `rooms.py`'s state case "a conversation pulled into a room
while its message waits for a worker" fail on both architectures, alone too, and pass natively. An
ARM64 build of 5b4d1f6f fails both the same way. Spec 095's long run passed them, so something in the
setup or timing changed since then. Not investigated here.
`src/init.c` uses only system calls that the three platform headers define.
