# Results: Checked Requirements (spec 064)

Implemented 2026-11-28 on `main`, not released. `make test` passes (1,436 golden cases, 302 step cases,
64 scripts). T048 (the agent runs of SC-003 and the voledger feature of SC-004) is not run: it waits for
the user's word, as it spends their tokens.

## Success criteria

| Criterion | Evidence |
|---|---|
| SC-001: status tells exactly which requirements are not done | `tests/cases/spec/status_ten/`: ten requirements, 2 with a hole, 2 with no test, 1 failing; exactly those five are not proven. |
| SC-002: every mistake in one run | `tests/cases/spec/req_all_mistakes/` (E0123, E0124, E0125 and a type error); `req_bad_lines/` (17 malformed lines, one run). |
| SC-003: agents reach "all proven" from the documentation | Not run (T048). |
| SC-004: a voledger feature without a tasks file | Not run (T048). |
| SC-005: the example's budget catches a real breach | `examples/notes-api/src/vo.spec` (FR-006 `uses api.Storage`); `tests/cases/spec/example_breach/` is E0514. |
| SC-006 / FR-004: nothing changes without `vo.spec` | `tests/spec_identity.py`: 101 programs give the same output and exit status as the build from before the spec; 42 more use what the spec adds and are left out. |
| FR-015: the same on three platforms | The 208 golden cases of `spec`, `hole` and `query` and the 2 step cases pass unchanged on the ARM64 and RISC-V builds under qemu. |
| FR-016: at most 10% slower | `tests/spec_speed.py`: 1,000 requirements, 28 ms without `vo.spec`, 30 ms with, median +6.9% (in `make gate`). |

Also run: the collector stress build at interval 1 on the three areas (208 cases, identical output);
the instrumented build on them (212 cases, no reports); `tests/fuzz.py --specs` with 1,800 damaged
files (no crash, no hang); `tests/catalog.py`, `tests/mcp.py`, `tests/lsp.py`, `make site-check`.

## What was built

- `src/spec.c` (new, about 780 lines): the file, the ID table, links, budgets, the status report.
- Calls into it from `check.c`, `check_expr.c`, `loader.c`, `main.c`, `testrun.c`, `query.c`, `build.c`,
  `mcp.c`; `lex_range` in `lex.c`; `parse_uses_only` in `parse.c`; the `spec` field of a diagnostic.
- 54 golden cases and 2 step cases under `tests/cases/spec/`, 5 under `tests/cases/hole/`, 13 under
  `tests/cases/query/`, one in `tests/cases/fmt/`; `tests/spec_identity.py`, `tests/spec_speed.py`; a `--specs` mode in
  `tests/fuzz.py`; a case in `tests/lsp.py`.
- Catalog entries E0123, E0124, E0125, E0514, T0015; changed texts of E0117, E0118, W0601, R0011, T0011.
- A guide chapter (`site/docs/guide/requirements.md`), a command page (`site/docs/tools/spec.md`), rows
  and notes on the query, impact, JSON, MCP and exit-status pages; `examples/notes-api` with a `vo.spec`.

## Where it differs from the plan

| What | Why |
|---|---|
| E0125 offers its fix only when the one closest ID has the same digits | `FR-003` is within two edits of `FR-001` but is another requirement; the plan's rule would have offered `FR-001` for every dropped or mistyped number, and an agent applying it would link a test to the wrong requirement without any error left. |
| `vo.spec` is named relative to the entry file (`vo.spec`, `../vo.spec`) | The absolute path that `find_up` gives made every report line long and machine-specific. |
| `uses E` in a budget is E0509, not E0123 | No effect parameter can be in scope at the top level, so the name is simply unknown there. |
| A budget is printed expanded in E0514 and in status (`uses file.read("data/"), ...` for `uses Storage`) | It is rendered from the set, as every other report renders effects. |
| `vo impact` lists a requirement only for added or changed lines of `vo.spec` | A line that a diff only removes is not listed (marked `ponytail:` in `src/query.c`); counting removals at the next line would list the neighbour instead. |
| The new directories are named `req_*`, `status_*`, `budget_*` | `repeated`, `unknown` and `all_mistakes` already exist as flat cases of spec 012. `req_too_big` and `req_in_package` are step cases: one generates its file, one adds a package. |
| The identity check uses `build-base/vo-before-064` (a build of commit 841fbfd) | `build-base/vo` is version 0.1.0, kept for speed comparisons. Without the file the check is skipped and says so. |
| The reference has no executed `vo.spec` example | Its budget: see below. The hole example now shows `todo("FR-001", ...)`; the guide chapter has the executed examples. |
| The MCP `spec` tool passes `status` itself | So its arguments are `entry` and `id`, as the contract says. |

## The reference

14,998 tokens before, about 14,999 after (words × 1.3, `tests/ref_examples.py`). The annotation
paragraph went from 75 to about 150 words and covers `@spec` on functions, `vo.spec`, the four codes,
budgets and `vo spec status`; the builtin table, the command lists and the list of JSON kinds gained a
few words. Paid for by: the hole example's description shortened (it also shows the ID now), and the
wording of 31 sentences tightened with no rule removed (`git diff docs/reference.md` shows each). The
roll-up of states to a parent is not in the reference; it is in the guide and on the command's page.

## Found on the way

- `src/packages.c` `pkg_requirements`: arithmetic on an uninitialised pointer when a package has no
  version (reported by the instrumented build in `req_in_package`). Fixed.
- Not fixed, not part of this spec: under the instrumented build the step cases `packages/author` and
  `packages/conflict` stop at `src/packages.c:1531` with the same kind of report (an offset applied to
  a null pointer). The plain build passes them.
- `tests/web_security.py`'s timing comparison (spec 052 SC-006) failed once inside a full `make test`
  and passes alone and in the next full run: it is sensitive to the machine's load.

## Open

- T048: SC-003 and SC-004.
