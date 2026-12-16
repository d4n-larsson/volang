# Feature Specification: File scopes from the entry file's directory

**Feature Branch**: `109-entry-scopes`

**Created**: 2026-12-11

**Status**: Implemented (2026-12-11; not released)

**Input**: finding 9 of `docs/reports/feedback-kvitter-2026-12-11.md`. File scopes are relative to where the
program starts (spec 086 added `home:` and `config:`). kvitter's translation check,
`src/tests/languages.vo`, reads the pages in `web/`, beside `src/`: from the entry's folder that is
`../web/`, and `..` in a scope is E0506. So it declares `file.read("web/")`, which works only when
`vo test` starts at the repository's root. kvitter proposed `"entry:../web/"`, bounded by the folder of
the entry's `vo.packages` or the repository.

Review (2026-12-11):
- **An `entry:` anchor**, beside `home:` and `config:`: the directory is taken from the entry file's
  directory, so the same files are granted wherever the program starts. `std.fs.entry_path(p)` builds the
  absolute path, as `home_path` does.
- **`..` only at the start of an `entry:` scope, and only inside the git repository that holds the entry
  file** (the nearest directory above it with a `.git`), checked by `vo check` (E0506). `vo.packages` is
  no bound: kvitter's is in `src/`, beside the entry, and `web/` is not under it. Outside a repository an
  `entry:` scope cannot go up. A `..` after a name stays E0506, as in every scope.
- **A built program has no entry file**: `entry_path` is `err("unavailable: a built program has no entry
  file")`, and nothing is granted under such a scope; the build checked the bound.
- Recordings record the base like the other anchors' (event `anchor`, name `entry`).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Files beside the program, from any start directory (Priority: P1)

**Independent Test**: `tests/cases/fs_steps/entry_scope` (in a repository, a test and `main` read
`web/a.html` through `"entry:../web/"` and `entry_path`; a scope two levels up leaves the repository, and
without `.git` the same program is E0506).
