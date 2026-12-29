# Feature Specification: embedding a folder

**Created**: 2026-12-29

**Status**: Implemented (2026-12-29), see [results.md](results.md)

**Input**: the agent that built the game `spy_vs_spy`: "`embed` takes one file at a time, so each new page script
needed its own case in `pages.vo`. An `embed_dir` would replace that whole function."

Spec 111 declined this "until a program needs more". The game serves 13 embedded files (145 KB), 12 of them through a
`match` with one arm per file, and it grew by a file whenever the page did. Spec 111 also said embedding was not for
websites; a program with its page inside is now what its authors praise.

## Decisions for review

- **D1. `embed_dir("web", ["html", "css", "js"]) -> map[str, bytes]`** (name for review). The keys are paths inside
  the folder, such as `"main.js"` or `"img/icon.svg"`, in sorted order. Bytes, since a folder mixes text and images.
- **D2. The endings are named, and nothing else is embedded.** This is the rule against stray files: `.env`, an
  editor's `main.js~` or a private key never gets into an executable because it happened to lie there. A reviewer
  reads in the source what kind of file the program carries. Names that begin with `.` are left out whatever their ending.
- **D3. Subfolders are included. Links are refused**, with an error that names the link, so that no file comes from
  outside the folder.
- **D4. Spec 111's rules hold for each file**: inside the repository, at most 16 MiB each and 64 MiB in all, no
  effect, part of the program's fingerprint and of `vo build`, not in packages, and E0218 for what is wrong. At most
  1,000 files.
- **D5. No file at all is an error.** A folder that is missing, or has no file with those endings, is a mistake in the
  path or the list.
- **D6. One function to serve them**, in `std.web`: `web.embedded(files, name) -> result[http.Response]`. It gives the
  file with its content type, or `not_found`. Without it each program writes its own table of content types, which was
  half of the function the agent wanted to be rid of. The name is looked up in the map, so a request can't reach
  anything that is not embedded.
- **D7. `vo impact`**: a file that changes, appears or goes away affects the functions that embed the folder.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A new page script needs no code (Priority: P1)

1. **Given** a program that serves `embed_dir("web", ["js", "css"])`, **when** `web/new.js` is added and the program
   starts again, **then** `/new.js` answers with the file as `text/javascript`, and no source changed.
2. **Given** the program built with `vo build` and the folder gone, **then** it answers the same.
3. **Given** `web/.env` and `web/notes.txt`, **then** neither is in the map nor in the executable.

### User Story 2 - The mistakes are caught when checking (Priority: P1)

1. **Given** a folder that doesn't exist, lies outside the repository, holds a link, or has no file with the endings,
   **when** the program is checked, **then** E0218 says which.

### Edge Cases

- **An ending the program's author forgot** (`"svg"`): the file is missing at `/icon.svg`. `vo check` says nothing; the
  documentation of `embed_dir` names this first.
- **File names that are not UTF-8**: E0218.
- **`"JS"` and `"js"`**: endings are compared as written.
- **An ending without a known content type**: `application/octet-stream`.
- **A recording**: the files are in the fingerprint, so a changed file is reported as a changed program, as for `embed`.

## Requirements *(mandatory)*

- **FR-001**: D1 to D7, with step cases for every scenario and edge case.
- **FR-002**: The folder is read once per check, in sorted order, so that two builds of the same files are identical.
- **FR-003**: `docs/security.md` says what D2 and D3 prevent. The names go in `vo doc`; the reference's one line is paid
  for by shortening another (15,197 of 15,200 tokens).

## Success Criteria *(mandatory)*

- **SC-001**: In a copy of `spy_vs_spy`, `show_file` becomes one call of `web.embedded`, and all 13 files answer with
  the same bytes and content types as before.
- **SC-002**: Checking a program with 1,000 embedded files takes at most 100 ms longer than with none.
- **SC-003**: `make test` passes.

## Assumptions

- Patterns such as `*.min.js`, compressing, and caching headers are out of scope.
- Serving a folder from the disk while the program runs is another feature.
