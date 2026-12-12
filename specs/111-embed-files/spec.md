# Feature Specification: Files embedded in a program

**Feature Branch**: `111-embed-files`

**Created**: 2026-12-12

**Status**: Implemented (2026-12-12; not released)

**Input**: the agent building voke (`~/dev/priv/voke`, a build tool in vo) reported "vo has no file
embedding". Its `voke help` prints the page `site/docs/agents.md`. To get that text into the program, its
Makefile turns the Markdown into `src/help.vo`, 192 lines of string literals marked "do not edit", which
goes stale whenever the page changes and make has not run. Reading the page at run time instead would need
a `file.read` grant and the page beside the executable, which a built program is meant not to need.

Background: `vo build` already carries files that are not vo source. Spec 074 puts a program's migration
files into the executable (`K_MIGRATION` in `src/build.c`), checked and hashed with the program. This spec
does the same for any file a program names.

Review (2026-12-12):
- **Two builtins**: `embed(PATH) -> str` (the file must be UTF-8) and `embed_bytes(PATH) -> bytes`. PATH
  is a string literal or a constant, relative to the directory of the file that contains the call. The
  value is known when the program is checked, so `embed` may also be a constant's value
  (`const help = embed("../site/docs/agents.md");`), the one call allowed there, and may stand where a
  literal is required: `sql(embed("report.sql"))` checks the file's SQL as `sql("...")` would.
- **Where a file may be**: as for an `entry:` scope (spec 109), `..` may lead out of the source file's
  directory, but the file must stay inside the git repository that holds the entry file, or inside the
  entry file's directory when there is no repository. A symbolic link may not lead outside that bound.
- **After the security review** (2026-12-12): a path with a control character is E0218 (a NUL ended the
  path the system opened early, past the bound check); a repository at or above the home directory does
  not count as the bound (a home kept in git reached every file of the user's), which also holds for
  spec 109's `entry:` scopes; a path out of the bound is "outside" whether or not the file exists; the
  file is opened once and judged by what was opened; at most 64 MiB is embedded in all.
- **Not in packages, for now** (decided while implementing): a package's pin hashes only its `.vo` files,
  and covering embedded files would change every existing pin. `embed` in a package is E0218.
- **No effect**: the content is part of the program, not something it reads at run time. A reviewer sees
  the path in the source and the file in the repository; `vo.effects` does not change.
- **Part of the program**: the embedded files count in the program's fingerprint (replay, `vo test
  --results`), in `vo impact` (a changed file affects the functions that embed it), and in `vo build`,
  which carries them in the executable and checks them as it checks the program's sources.
- **One error code, E0218 `embed_file`**, with a message per case: the path is not a literal or a
  constant, the file is missing or a directory, it lies outside the bound, `embed` found bytes that are
  not UTF-8 (the fix suggests `embed_bytes`), or it is larger than 16 MiB.
- **Not for websites**: the docs say what embedding is for (help text, default settings, SQL, message
  templates, test fixtures). Rendering and serving pages stay out of scope (spec 053); nothing here adds
  anything for HTML.
- **Declined**: embedding a directory or a pattern of files, and a file system view of embedded files.
  Each embedded file is named once, in the code that uses it, until a program needs more.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A program carries a text file (Priority: P1)

voke prints `site/docs/agents.md` as its help, without a generated source file and without a grant.

**Independent Test**: a program in a git repository embeds `../docs/help.md` from `src/main.vo` and
prints it. `vo run` prints the file. Changing the file changes the output of the next `vo run` with no
other step. `vo build` gives an executable that prints the same text when started in an empty directory
with the repository gone.

**Acceptance Scenarios**:

1. **Given** `const help = embed("../docs/help.md");` in `src/main.vo` of a repository, **When** the
   program runs, **Then** `help` is the file's text, and `main` needs no `file.read`.
2. **Given** a built executable, **When** it starts anywhere, **Then** the embedded text is there, and an
   executable whose embedded part was changed after the build does not start (T0014, as for its sources).

### User Story 2 - Binary files (Priority: P2)

**Independent Test**: `embed_bytes("logo.png")` gives the file's bytes, and its `len` is the file's size;
`embed("logo.png")` is E0218 with a fix to `embed_bytes`.

### User Story 3 - Mistakes are caught by vo check (Priority: P1)

**Independent Test**: one program per case, each E0218 with the file and the reason: a computed path, a
missing file, a directory, a path out of the repository, a link out of it, a file over 16 MiB, non-UTF-8
text for `embed`.

### User Story 4 - The file is part of the program (Priority: P2)

**Independent Test**: after a change to an embedded file, `vo replay` of an older recording notes that the
program differs, `vo test --results` from before the change is T0017, and `vo impact` lists the tests of
the functions that embed the file.

## Requirements *(mandatory)*

- **FR-001**: `embed(PATH)` MUST give the file's content as `str`, and `embed_bytes(PATH)` as `bytes`. PATH
  MUST be a string literal or a constant (E0218 otherwise).
- **FR-002**: PATH MUST be resolved from the directory of the file that contains the call. The resolved
  file MUST lie inside the entry file's git repository (the nearest directory above the entry with a
  `.git`), or inside the entry's directory without one.
  Links MUST NOT lead outside that bound (E0218).
- **FR-003**: `embed` MUST be allowed as a constant's value; no other call becomes allowed there.
- **FR-004**: The content MUST be read once, when the program is checked, and MUST NOT be read again at
  run time. Embedding MUST need no effect.
- **FR-005**: `embed` MUST refuse a file that is not UTF-8, and both MUST refuse a file larger than
  16 MiB and anything that is not a regular file (E0218).
- **FR-006**: `vo build` MUST carry every embedded file in the executable, covered by the same check as
  the program's sources (T0014 when changed), and a built program MUST read embedded files from itself.
- **FR-007**: The embedded files' contents MUST count in the program's fingerprint and in `vo impact`.
- **FR-008**: `embed` and `embed_bytes` in a package's file MUST be E0218 (a pin covers only `.vo` files).
- **FR-009**: Programs that do not embed anything MUST behave and fingerprint exactly as before.

## Success Criteria *(mandatory)*

- **SC-001**: voke can replace its generated `src/help.vo` with one `embed` call and drop the Makefile rule
  that made it.
- **SC-002**: Every E0218 case in User Story 3 is reported by `vo check` with the file and the reason.
- **SC-003**: The reference grows by at most 100 tokens and stays within its 15,200-token budget.

## Out of scope

Embedding directories or patterns; a file system view of embedded files; compressing embedded files;
anything for rendering or serving web pages (spec 053); reading files outside the repository at check
time.
