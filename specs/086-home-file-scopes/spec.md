# Feature Specification: File scopes in the user's home and configuration directories

**Feature Branch**: `086-home-file-scopes`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released; long tests pending)

**Input**: finding 3 of `docs/feedback-veamo-2026-12-09.md`. File effect scopes are directories
relative to where the program starts; an absolute scope is E0506. Per-user state belongs under the
user's home directory (`~/.config/app/`, or `$XDG_CONFIG_HOME/app/` when that is set), so a program
that keeps such state must declare `file.read`/`file.write` with **no scope**, and give up the
guarantee scopes exist for: the declaration says "any file", the runtime checks nothing, and a
reviewer reading the effects record cannot tell which files the program touches.

In veamo the session (it holds a refresh token) first lived in `.veamo/` under the start directory, so
starting from another directory meant signing in again. Moving it to `~/.config/veamo` turned the
storage functions' effects into `file.read, file.write, env("HOME", "XDG_CONFIG_HOME")` (and
`process("chmod")`, a separate gap), with hand-written code to find the directory from the two
variables. The code touches one directory; nothing checks that any more.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Declaring and using a directory in the user's configuration (Priority: P1)

A developer writes a tool that keeps its settings or session in the user's configuration directory.
They declare file effects scoped to that directory, named by what it is (the configuration directory,
then `veamo/`), not by an absolute path; the program reads and writes files there, from whatever
directory it is started in, and the runtime refuses any file outside it, as it does for scopes under
the start directory.

**Why this priority**: it is the gap.

**Independent Test**: a program declaring read and write access scoped to `veamo/` in the
configuration directory writes and reads a file there, started from two different directories; an
attempt to write next to it (outside `veamo/`) is refused as outside the grant; the effects record
names the anchored scope.

**Acceptance Scenarios**:

1. **Given** a function declaring file access scoped to a directory under the configuration
   directory, **When** the program writes and reads a file in it, **Then** it works from any start
   directory and touches only that directory.
2. **Given** the configuration directory's location, **When** `XDG_CONFIG_HOME` is set to an
   absolute path, **Then** the configuration directory is that path; **otherwise** it is `.config`
   under the user's home directory (`HOME`).
3. **Given** a path outside the anchored scope (a sibling directory, `..`, an absolute path elsewhere,
   a symbolic link leading out), **When** the program opens it, **Then** it is refused at run time
   exactly as a path outside a start-directory scope is (R0010), and a literal path outside it is
   refused at check time (E0503).
4. **Given** the program's effects record and the review output, **When** read, **Then** the scope
   appears with its anchor (the configuration directory, then `veamo/`), not as a machine's absolute
   path, so the record is the same on every machine.
5. **Given** a function that declares the anchored scope, **When** it is checked, **Then** it needs no
   `env` effect: finding the directory is the runtime's job, and the program does not read `HOME` or
   `XDG_CONFIG_HOME` itself.
6. **Given** a caller and a callee, **When** the callee's anchored scope is not covered by the caller's
   scopes, **Then** it is E0503 as for any scope; an anchored scope covers only directories under the
   same anchor (a start-directory scope never covers an anchored one, nor the reverse).

---

### User Story 2 - The home directory itself (Priority: P2)

A developer needs a directory under the home directory that is not configuration (a tool's cache or
data directory chosen by the program, `~/.cache/app/`, `~/notes/`), and declares a scope anchored at
the home directory.

**Why this priority**: the same mechanism; the configuration directory is the common case, the home
anchor covers the rest without a name for every XDG directory.

**Independent Test**: as User Story 1 with a scope under the home directory.

**Acceptance Scenarios**:

1. **Given** a scope anchored at the home directory, **When** used, **Then** it behaves as User
   Story 1's, with `HOME` as its base.
2. **Given** a home-anchored scope that names the whole home directory (no subdirectory), **When**
   checked, **Then** it is refused with a message asking for a subdirectory: a grant of the whole home
   is no narrower than no scope.

---

### User Story 3 - Tests and recordings stay deterministic and local (Priority: P1)

A developer tests the storage functions with `vo test`, and records and replays a run, without
touching their real configuration and with the same results on every machine.

**Why this priority**: tests that write to the developer's real `~/.config` are dangerous (a test can
erase a real session) and differ between machines; this must hold from the first release of the
feature.

**Independent Test**: a test that writes a file through an anchored scope leaves the real home
directory unchanged and sees an empty configuration directory at its start; two runs give the same
output; a recording made on one machine replays on another (or with a different `HOME`).

**Acceptance Scenarios**:

1. **Given** `vo test`, **When** a test uses an anchored scope, **Then** the anchors resolve to a
   fresh directory of that test's own, empty at its start and removed afterwards, never to the real
   home or configuration directory.
2. **Given** a recorded run, **When** replayed with a different `HOME`, **Then** it replays to the
   same output.
3. **Given** `vo run` or a built executable, **When** `HOME` is unset, empty or not absolute,
   **Then** the first use of a home or configuration anchor is an error value (or, where the operation
   has no error value, a runtime error) naming the missing variable, never a fallback to the start
   directory or to `/`.

### Edge Cases

- `XDG_CONFIG_HOME` set but relative or empty: ignored, as the XDG specification says; the
  configuration directory is then `$HOME/.config`.
- The anchored directory does not exist yet: creating the scope's own directory is allowed under a
  write scope, as it is for a start-directory scope (`make_dir("out")` under `file.write("out/")`).
  Directories between the anchor and the scope (`a/` for `"config:a/b/"`) are outside the grant; the
  anchor's base itself must exist (under `vo test` it is made).
- `HOME` is a symbolic link: the anchor is resolved once, as the start directory is, and confinement
  is checked against the resolved directory.
- The anchor directory changes while the program runs (the environment cannot change for a running
  process; a link swapped under it): confinement holds as it does today for scopes (each open walks
  from the resolved anchor without following links).
- An anchored scope in an effect set, a constant, a `vo.spec` budget, a package's declaration and the
  effects record: accepted everywhere a scope is today, written the same way.
- `std.process.run_with`'s working directory inside an anchored read scope: allowed, as inside a
  start-directory scope.
- A program run as a service with no home (a system user): the error of User Story 3, scenario 3.
- Windows and macOS conventions are out of scope (vo runs on Linux).

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: A file scope can be anchored at the user's configuration directory or home directory
  instead of the start directory, in one written form usable everywhere a scope is written.
- **FR-002**: The configuration directory is `$XDG_CONFIG_HOME` when that is an absolute path, else
  `$HOME/.config`; the home directory is `$HOME`, which must be an absolute path.
- **FR-003**: Paths under an anchored scope are confined at run time as start-directory scopes are
  (resolution of `..` and links, walking without following links, refusal as R0010), and checked at
  check time when literal (E0503).
- **FR-004**: The program can name a path under an anchor without declaring `env` and without knowing
  the machine's absolute path.
- **FR-005**: The effects record, review output and diagnostics about scopes show the anchor, not the
  resolved absolute path. (A path the program built and passed to a file operation is shown as given.)
- **FR-006**: Coverage between scopes compares anchor and directory: same anchor and the callee's
  directory under the caller's.
- **FR-007**: Under `vo test`, anchors resolve to a per-test temporary directory, empty at the test's
  start; replay does not depend on the recording machine's home.
- **FR-008**: An anchor that cannot be resolved (`HOME` unset, empty or relative) is an error at first
  use naming the variable.
- **FR-009**: A home-anchored scope must name a subdirectory (a scope of the whole home directory is
  E0506).
- **FR-010**: The reference, the E0506 and E0503 entries, the effects guide and the contracts state
  the anchors.

### Key Entities

- **Anchor**: a named base directory resolved at run time: configuration directory, home directory.
- **Anchored scope**: an anchor plus a relative directory under it.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: veamo's storage functions can be declared with read and write scoped to its
  configuration subdirectory and no `env` effect; their effects record line names that directory.
  (Shown by a test program of the same shape; the veamo change is outside this repository.)
- **SC-002**: Every escape attempt in the existing scope-confinement tests (`..`, absolute paths,
  links, links swapped after the check), repeated against an anchored scope, is refused.
- **SC-003**: Running the full test suite leaves the developer's real home directory unchanged
  (checked by comparing a listing of a fake `HOME` before and after a run that uses anchored scopes
  outside `vo test` too).
- **SC-004**: A recording made with one `HOME` replays with another to identical output.
- **SC-005**: Programs without anchored scopes behave exactly as before: every existing golden case
  passes unchanged.
- **SC-006**: The reference grows by at most two short sentences, within its token budget.

## Assumptions

- **Two anchors, configuration and home.** The configuration directory is the finding's case and has
  an XDG override that a home-relative path cannot express; everything else under the home directory
  is reachable from the home anchor. Data, cache and state XDG directories can be added the same way
  when a program needs their overrides.
- **The written form is settled in the plan**, under Principle I's one-form rule: it must be readable
  in a review, survive in `vo.effects` and `vo.spec`, and need no change to how a scope's literal is
  written elsewhere (constants, effect sets).
- **Resolving an anchor is not an `env` effect**: the runtime reads the two variables once, as it
  finds the start directory; the program never sees their values unless it declares `env`.
- **Out of scope**: file permissions (veamo's `process("chmod")` to make the session private is a
  separate gap: a write mode or `std.fs.set_private` is a follow-up), Windows/macOS directories,
  anchors other than these two.
