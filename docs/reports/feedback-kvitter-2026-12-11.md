# Feedback from moving kvitter's acceptance checks into vo tests (2026-12-11)

kvitter is a small social network: an HTTP api on PostgreSQL behind nginx, with plain HTML pages.
It is about 17,100 lines of vo (`../kvitter`, commit `638c808`), written against vo 0.22.0 (commit
`d7e04b68`). Over two days an agent (Claude) moved about 700 checks from a Python script against
the running stack into vo tests. The vo tests are e2e: the api's real server over HTTP through
`e2e.server`, each test on a database of its own. They are 23 files and 4,800 lines in
`src/tests/` (spec 100), 160 tests in all. The agent also replaced two small Python tools with vo.

This is what was missing or awkward along the way, most costly first. Each item gives the problem,
where it showed up in kvitter, and a proposal; all are open. Several are about what an agent sees
and types, since an agent did the work.

**Summary: 12 findings.**
- Three cost the most code or the clearest tests: no default for a `result` (1), no `expect` in a
  test's helpers (2), and test helpers that cannot live with the tests (3).
- Three are about the structure warnings and the tools' output in a large test suite: the limits
  (4), repeated diagnostics and uncaptured logs (5), and `vo spec status` running every test again
  (7).
- One is about running the right vo at all (6).
- The rest are small language and library gaps.

What worked well is at the end.

## 1. A default for a `result`

**Problem.** There is no short way to turn a `result[T]` into a `T` with a default.
`std.option.or_else` does it for an `Option`, `get_or` for a map key, and there is no `??`. A
helper that reads one field of a JSON body, `""` when it is missing, is a nested `match` of 12 to
17 lines.

**In kvitter.** The same shape again and again:
- in `src/test_server.vo`: `code_of`, `token_of` and `posted_id`;
- in `src/tests/moderation.vo`: `text_of`;
- in `src/tests/invites.vo`: `link_of`;
- in `src/tests/languages.vo`: `quoted`, `unquoted`, `tag_name` and `contents`;
- in `src/tests/questions.vo` and others: one-field decodes.

On a first draft, the agent wrote `json.text_field(j, "link") ?? ""` and `read_file(path) ?? ""`
in several places, and had to rewrite each as a `match` (E0101 says there is no `?`).

**Proposal.** A builtin or std function `or_else(r: result[T], default: T) -> T` for a `result`, to
match the one for an `Option`: `or_else(json.text_field(j, "link"), "")`. Reading through
several results (parse, then field) would still need a `match` per step. A way to run `try`
statements and fall back to a default at the first `err` would cover those too, such as a
`try_or(default) { ... }` block.

## 2. `expect` in a test's helpers

**Problem.** `expect` and `expect_eq` work only inside a `test` (E0410). A helper that sets a test
up cannot check its own steps. It has to return a sentinel, which the test checks after the fact.

**In kvitter.** For example:
- `ties` in `src/tests/settings.vo` returns `[-1, -1, -1, -1]` when any of its 12 steps fails;
- `moderator` in `src/test_server.vo` returns `""`;
- `confirmed` in `src/tests/recovery.vo` returns `""`;
- `posted` returns `-1`.

A failure then shows up in the test's `expect_eq(len(filter(made, fn(i) => i > 0)), 4)`, not at
the step that broke. The test doesn't say which of the 12 steps it was.

**Proposal.** Let a function be marked as a test helper (`test fn`, or `@test_helper`), callable
only from tests, where `expect` works and a failure names both the helper's line and the test's
call.

## 3. Test helpers that cannot live with the tests

**Problem.**
- Files in `tests/` (spec 100) each load as part of the program, but they cannot import each
  other.
- `import tests.x;` loads `x` as an ordinary import, whose imports then resolve from `tests/`, so
  `import api;` inside it fails.
- A helper module shared by the tests therefore has to sit among the program's own modules.

**In kvitter.** Two test-only modules sit in `src/` beside the server's modules:
- `src/test_server.vo`: the server on a database of its own, plus 25 helpers;
- `src/test_mail.vo`: reading the letters waiting as jobs.

They were first named `served.vo` and `outbox.vo`, and the project's owner found it unclear which
files were tests. Renaming them with a `test_` prefix was the workaround, which in turn led to
finding 4.

**Proposal.** Modules of `tests/` that other test files may import, with imports resolving as the
entry's do. One option is a `tests/support/` folder, or any file of `tests/` without tests in it.
vo would reject an import of one of them from the program's own code.

## 4. Structure limits in e2e tests, counted after formatting

**Problem.** W0703 (50 statements in a function or test) and W0702 (400 code lines in a file) fit a
program's own code. An e2e test is long and linear by nature: sign up, act, check, act, check.
W0702 counts lines after `vo fmt`, so a change that adds no logic can cross the limit.

**In kvitter.**
- Several tests were split only for W0703: the export and the deletion of an account; the
  questions tests, four where one would do; recovery and notices.
- The last split came from a rename alone. `served.` became `test_server.` across the tests, `vo
  fmt` wrapped the longer lines, and `src/tests/moderation.vo` went from under 400 lines to 405
  with nothing else changed. A whole test moved to a new file to get under the limit again.

**Proposal.**
- Higher limits for `test` items and for files in `tests/`, say 100 statements and 800 lines.
- Or count W0702 in statements rather than wrapped lines, so formatting cannot change the count.

## 5. Each diagnostic once, and a test's logs captured

**Problem.**
- `vo check` printed the same E0504 ("`test "..."` gains net(...)...; approve with
  `vo effects --update`") about 10 times for one test, once per call that brought in an effect. A
  half-finished edit ended with "133 errors, 8056 warnings (8139 more not shown)".
- What a test prints is captured, but what the server it starts logs through `std.log` is not. It
  goes to stdout between the PASS lines: a JSON line per request, hundreds per e2e test.

**In kvitter.** Every check and test run during the work went through
`grep -v E0504 | sort -u` or `grep -vE '^\{"time"'` to find the lines that mattered. An agent reads
all of that output, and it is most of what it reads.

**Proposal.**
- One diagnostic per item and code, listing the calls under it.
- Capture `std.log` output per test, as print output is, and show it only under a test that did
  not pass (or with `--verbose`).

## 6. Running the vo a program pins

**Problem.** `vo.packages` names the vo version (`vo 0.22.0`), but nothing runs that version. The
developer's local build is not on `PATH`, so every `make` needed `VO=/home/.../volang/build/vo`.

**In kvitter.** A `make accept` without it ran 10 minutes and failed only at its last step, which
runs `vo spec status`. The fix was a check before the first test. CI installs the pinned release
by hand in its workflow, and the api's image does the same in its Dockerfile.

**Proposal.** A launcher, like `rustup`'s or Go's toolchain line. `vo` finds the `vo.packages`
above the entry. When the pin differs from itself, it runs, or downloads, checks and caches, the
pinned release. With an override for a local build (`VO_TOOLCHAIN=path`).

**Looked into (2026-12-11).** kvitter's Makefile runs `$(VO)`, `vo` by default, and no `vo` was on
`PATH` at all: `make accept` runs Playwright for about 10 minutes, and only its last test calls vo, which
then failed to start. A mismatched vo would have been refused at once by the `vo` line of `vo.packages`
(E0712). A launcher would not have helped here either: it is itself a `vo` that must be on `PATH`.
What is left is installing the pinned release, which kvitter's CI and Dockerfile do by hand; a launcher
that downloads, verifies and caches releases is a distribution feature of its own, deferred.

## 7. `vo spec status` from results already recorded

**Problem.** `vo spec status ENTRY` runs the tests naming each requirement, which is all of them in
a project like kvitter.

**In kvitter.** `make test` runs the vo tests, and `make accept` runs `vo spec status` at its end to
fail on a requirement proven nowhere. That runs the same 160 tests again: 3.6 of the 5.4 minutes of
the browser tests.

**Proposal.** `vo test --record FILE` writes each test's result and `@spec` IDs. Then
`vo spec status --from FILE` reads them instead of running anything, and fails when the program
changed since (by hash).

## 8. Builtins taking common local names

**Problem.** Builtins share one namespace with locals, so `keys`, `all`, `map`, `filter`, `sort`
and others cannot name a local. Nor can `text`, once `std.text` is imported (E0203). The fix it
suggests is good, but it is churn on almost every new file.

**In kvitter.** Renames forced while writing tests:
- `keys` → `wanted` and `all` → `parsed` in `languages.vo`;
- `map` → `listing` in `pages.vo`;
- `text` → `words` in several helpers.

**Proposal.** Let a local shadow a builtin (W, not E). Or reserve the namespace only where the
builtin is called, so `let keys = ...; ... keys(m)` is the error, not the `let`.

## 9. File scopes for tests, relative to the program

**Problem.** File scopes are relative to where the program starts (spec 086 added `home:` and
`config:`).

**In kvitter.** The translation check, `src/tests/languages.vo`, reads the pages in `web/`, beside
`src/`. From the entry's folder that is `../web/`, and `..` in a scope is E0506. So it declares
`file.read("web/")`, relative to where `vo test` starts, which works only from the repository root,
as `make test` runs it. Run from `src/`, it fails to read its files.

**Proposal.** A scope relative to the entry file, such as `"entry:../web/"`, checked to stay inside
the folder that holds the entry's `vo.packages` or the repository.

## 10. Small library gaps

**In kvitter.**
- **No start offset for `find`.** The comment remover in `src/tests/languages.vo` slices first,
  `find(slice(rest, at, len(rest)), "-->")`. `rfind` is only in `std.text`.
- **No list concatenation or insert.** One sort had to be written with a `used` list.
- **No structural JSON comparison.** Tests compared bodies as exact strings, which depends on key
  order, or searched them with `find(body, "...") >= 0` for a subset. A `json.equal(a, b)` that
  ignores key order, and a `json.contains(whole, part)`, would make these checks exact and robust.
- **A decode with a type argument needs an annotated `let`.** For example,
  `let d: result[kvitter.Page] = test_server.body_as(a);`. `body_as[kvitter.Page](a)` or inference from
  the later `match` would read better.

**Proposal.** `find(s, sub, from)`; `xs + ys` or `concat`; `json.equal` and `json.contains`.

## 11. A debug print in a test without granting `console`

**Problem.** A test that prints needs `console` in its `uses`, and so a recorded effect change.

**In kvitter.** The agent compared the translation check's 508 texts with the old Python script's.
To get them out, it added a test that fails on purpose, `expect_eq(join(needed(), "\n"), "")`, and
parsed the "actual:" line.

**Proposal.** A `debug(v)` builtin, allowed in tests without an effect, that prints `v` under the
test's result. W or E in non-test code.

## 12. Moving the test clock forward on purpose

**Problem.** The test's fixed clock moves only through `time.sleep`, which also moves the server's
clock. That is good. But to say "the next second" a test sleeps, and a reader cannot tell a wait
from a clock change.

**In kvitter.** Tokens count from whole seconds, so after signing out everywhere a token issued in
the same second still works. Two tests sleep 1,100 ms to get past it, each with a comment
explaining the sleep: `src/tests/settings.vo` and `src/tests/recovery.vo`. Two-factor codes move
the clock 105 s to get past the first steps (`test_server.step_now`).

**Proposal.** `time.advance(ms)` in tests: the same as `sleep` on the fixed clock, but named for
what it does.

## What worked well

- **Error messages that come with the fix.** "`keys` is a builtin: rename the local to
  `keys_value`", and "Assignments start with `set`: write `set keys[...] = ...;`". The agent fixed
  most errors without reading the reference.
- **Effects as a grant.** Every e2e test says exactly what it touches:
  `uses net("localhost"), clock, random, env("KVITTER_DB_ADMIN_PASSWORD", ...), serve("0")`. The
  `vo.effects` diff of each change was easy to review.
- **`e2e.server` with the program's background, and the fixed clock.** The api's real server, its
  live streams and its jobs worker run on a database of each test's own, and the time is the
  test's to move. 160 e2e tests ran deterministically. That includes time-based two-factor codes and
  rate limits, which the Python checks could only approach with real waits.
- **`@spec` and `vo spec status`.** They let `make accept` fail on a requirement proven nowhere, so
  nothing was lost in the move from Python.
- **`expect_eq` output**: expected, actual and the first difference.
- **`docs/reference.md`**, precise enough to look things up rather than guess.

## Status

| # | Finding | Size | Status |
|---|---|---|---|
| 1 | A default for a `result` | Small | done (spec 101: `value_or`; `try_or` not needed, see the spec) |
| 2 | `expect` in test helpers | Medium | done (spec 107: in the functions of `tests/`, no marker) |
| 3 | Importable helper modules in `tests/` | Medium | done (spec 106: `import tests.x;`, E0217 from the program's code) |
| 4 | Structure limits for tests; W0702 independent of formatting | Small | done (spec 103: 100 statements, 800 lines; counting statements deferred) |
| 5 | Each diagnostic once; `std.log` captured per test | Small | done (spec 104: one note per callee; a repeated E0504 not reproduced) |
| 6 | A launcher that runs the pinned vo | Medium | deferred (no vo on PATH, not a version mismatch: see under 6) |
| 7 | `vo spec status` from recorded results | Small | done (spec 108: `--results FILE` on both commands) |
| 8 | Locals that shadow builtins | Small | open |
| 9 | File scopes relative to the entry | Small | done (spec 109: `entry:`, bounded by the git repository) |
| 10 | `find` from an offset, list concatenation, JSON comparison, decode type arguments | Small | done (spec 102: `find_from`, `concat`, `covers`; `==` already ignores key order; type arguments deferred) |
| 11 | `debug(v)` in tests | Small | open |
| 12 | `time.advance(ms)` | Small | done (spec 105) |
