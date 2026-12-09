# Feature Specification: Starting a program that outlives the call

**Feature Branch**: `087-detached-processes`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released; long tests pending)

**Input**: finding 4 of `docs/feedback-veamo-2026-12-09.md`. `std.process.run*` waits for the program
to end, starts it with an empty environment, and ends everything the program started (its process
group) when the call returns. Some programs must be started and left running: opening a link in the
user's browser, a desktop notification, a helper that serves while the tool goes on.

In veamo, opening a link (`src/opener.vo`) took three workarounds:
- `sh -c 'setsid -f xdg-open "$1"' sh URL`: a plain `... &` job was killed as soon as `sh` exited,
  found only by testing with a fake `xdg-open`;
- so `process("sh")` as an effect instead of only `process("xdg-open")`: the grant is "any shell
  command", which no reviewer can bound;
- eight `env(...)` reads written out by hand to copy the desktop's variables (`DISPLAY`,
  `WAYLAND_DISPLAY`, `DBUS_SESSION_BUS_ADDRESS`, ...) into `run_with`.

The finding also proposed `std.desktop.open(url)`. Opening windows is outside the core's target
(constitution VI: user interfaces belong to the frontend); a package can build it on this spec.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Starting a program and going on (Priority: P1)

A developer starts a program that must keep running after the call returns (and after the vo program
ends), such as a browser for a link, with the same `process("NAME")` grant used for `run`, and gets
back only whether it started.

**Why this priority**: it is the gap; it removes the shell and its unbounded grant.

**Independent Test**: a started helper that sleeps and then writes a file is still alive after the
call returns and after the vo program exits, and writes its file; the vo program returned at once.

**Acceptance Scenarios**:

1. **Given** a program granted by `process("NAME")`, **When** started detached, **Then** the call
   returns as soon as the program has started (not when it ends), with ok.
2. **Given** a started program, **When** the vo program returns from the call, ends normally, ends by
   a runtime error, or hits `--timeout`, **Then** the started program keeps running.
3. **Given** a program that cannot be started (not found, not executable, not granted), **When**
   started, **Then** the result is the same error value or runtime error `run` gives for it.
4. **Given** the started program, **Then** it has no connection to the vo program's standard input,
   output or error, it is in a session of its own (closing the terminal does not end it), and it
   leaves no unreaped process behind in the vo program.
5. **Given** arguments containing spaces, quotes or shell characters, **When** passed, **Then** the
   program receives them unchanged: no shell is involved.

---

### User Story 2 - Passing on chosen environment variables (Priority: P1)

A developer passes the started program (or one run with `run_with`) a few variables from the vo
program's own environment by name, under the same `env` scope that reading them would need, instead of
reading and re-assembling each one.

**Why this priority**: a desktop program cannot reach the desktop without these variables; today it is
ten lines per call site.

**Independent Test**: passing `["DISPLAY", "LANG"]` gives the started program those two variables with
the vo program's values (an unset one is left out) and nothing else.

**Acceptance Scenarios**:

1. **Given** a list of variable names, **When** turned into the variables to pass, **Then** each set
   variable gives `NAME=value`, an unset one gives nothing, and the order is the list's.
2. **Given** names outside the caller's `env` scope, **When** used, **Then** it is the run-time check
   reading them with `env` through a library function gets (R0010 naming the variable).

---

### User Story 3 - Tests and recordings never start anything (Priority: P1)

A developer tests the code that opens links without a browser appearing, and replays a recording
without starting the program again.

**Why this priority**: a test suite that opens browser windows, or a replay that does, is unusable.

**Independent Test**: under `vo test`, starting a detached program starts nothing, and the test can
see which program and arguments would have started; a recorded run that started one replays without
starting it, to the same output.

**Acceptance Scenarios**:

1. **Given** `vo test`, **When** a test starts a detached program, **Then** nothing is started, the
   call returns ok when the program is granted, and the test can read what was asked (program and
   arguments, in order).
2. **Given** a recording, **When** replayed, **Then** the start is not repeated and the recorded
   result is returned.

### Edge Cases

- The program exits at once with a failure (xdg-open with no browser): the call has already returned
  ok; its exit status is not reported (it is detached). Documented.
- The vo program is killed (SIGKILL): the started program survives, as it is not vo's child.
- Many starts in a loop: each leaves no zombie and no open descriptor in the vo program.
- The working directory: the start directory, as for `run`.
- `--timeout` and memory limits of the vo program do not apply to the started program.
- A started program inherits no file descriptors other than the three null ones.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: std.process can start a program without waiting for it; the call returns ok once the
  program is running (or the error `run` would give when it cannot be started).
- **FR-002**: The started program survives the call, the vo program's end, its timeout and its kill;
  it runs in its own session with standard input, output and error on the null device.
- **FR-003**: It takes the program and arguments as `run` does (no shell) and the environment as
  `run_with` does (`NAME=value` texts), and is granted by the same `process("NAME")` scopes.
- **FR-004**: std.process can turn a list of variable names into `NAME=value` texts from the vo
  program's environment, under the caller's `env` effect and scopes; unset names are left out.
- **FR-005**: Under `vo test` nothing is started; the test can read the starts asked for. In a replay
  the recorded result is returned and nothing is started.
- **FR-006**: The reference's std.process row, the function's doc comments and the guide's processes
  page state it, including that the exit status of a detached program is never seen.

### Key Entities

- **Detached start**: program, arguments, variables; outcome started or not.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: veamo's opener can be written with `process("xdg-open")` and an `env` scope of the
  desktop variables, without `sh` and without a hand-written loop over variables (shown by a test
  program of the same shape with a fake `xdg-open`).
- **SC-002**: A started helper outlives the call, a normal exit, a runtime error, `--timeout` and
  SIGKILL of the vo program in 10 of 10 runs each.
- **SC-003**: 1,000 detached starts in one program leave no zombie process and no extra open
  descriptor in it.
- **SC-004**: A `vo test` run of a test that starts a program starts nothing (checked with a fake
  program that would leave a file).
- **SC-005**: Existing programs and golden cases are unchanged; the reference grows within its budget
  (with a cut of the same size).

## Assumptions

- **No `std.desktop`.** Opening a browser is a user-interface concern (constitution VI); a package can
  offer `open(url)` on top of the detached start. The core gives the primitive.
- **No new effect.** Starting a program is what `process` grants; detaching changes how long it runs,
  not what it may do. A reviewer sees the program's name in the grant as today.
- **The exit status is not reported.** A detached program's end is not the caller's business; a
  program that needs the result uses `run`.
- **Environment by name is a std helper, not a new parameter of `run_with`**, so both `run_with` and
  the detached start use it, and its `env` check is the existing one.
