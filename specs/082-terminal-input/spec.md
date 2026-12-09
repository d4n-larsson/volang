# Feature Specification: Terminal input (keys and window size)

**Feature Branch**: `082-terminal-input`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released)

**Input**: roadmap item "Terminal input": "no raw mode, single keys or window size: line input only;
needed for a full-screen client (seen sketching a Microsoft Teams chat client, 2026-12-09)". Decided
with the user: in the core, as minimal primitives, argued under principle VI as operating services
(operator consoles, interactive clients of service APIs); the plan's Constitution Check must carry that
argument. A package cannot do it: vo code makes no system calls, and `std.process` children get the
input they are given, not the terminal. Builds on spec 081 (`receive_line_or_first`): keys must be
waitable together with workers.

Background: since spec 081 a program can react to lines on its input while its workers bring news. A
line is all it can get: the terminal echoes what is typed and hands it over at Enter, and the program
cannot know how large the window is. So an operator console (a queue's depth and its workers' state,
redrawn as they change; keys to pause a worker, retry a job, scroll a log) or an interactive client of
a service's API (a chat, an approval inbox) can only scroll lines past, and must ask the user to type a
command and press Enter for every action.

Drawing is already possible: a program can print the terminal's control sequences (`\u{1b}[...`) to
move the cursor and clear the screen. What is missing is the input side and the size.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Keys as they are pressed (Priority: P1)

A developer switches the terminal to key mode: what the user types is no longer echoed or held until
Enter, and the program receives each key as it is pressed, as a named key (an arrow, Enter, Escape,
Backspace, Tab, a function key, a key with Ctrl) or the text of a printable key.

**Why this priority**: it is the gap; without it no screen can be navigated.

**Independent Test**: under a pseudo-terminal, a program in key mode receives `a`, Up, Ctrl-A, Escape
and `é` typed one after another, as five keys with their names, and nothing is echoed.

**Acceptance Scenarios**:

1. **Given** a program whose standard input is a terminal, **When** it switches to key mode, **Then**
   typed keys are not echoed and each reaches the program without waiting for Enter.
2. **Given** key mode, **When** the user presses a key that sends several bytes (an arrow, a function
   key, a non-ASCII letter), **Then** the program receives one key for it, never its pieces.
3. **Given** key mode, **When** the user presses Escape alone, **Then** the program receives Escape,
   distinguished from the start of an arrow key's sequence, within 50 ms.
4. **Given** bytes the program does not know as a key, **When** they arrive, **Then** they come as
   one key that carries them as they are, so nothing typed is lost.
5. **Given** key mode, **When** the user presses Ctrl-C, **Then** the program ends as it does today on
   Ctrl-C, and the terminal is restored (story 3).
6. **Given** standard input that is not a terminal (a pipe, a file), **When** the program asks for key
   mode, **Then** it gets an error value saying so and its input stays as it was; reading keys from such
   input still works, byte sequences decoded as above, so a program can be tested with piped input.

---

### User Story 2 - Keys together with workers, and with a time limit (Priority: P1)

A developer waits for the first of a key or a worker's message, as spec 081 waits for a line, so the
screen is redrawn when a worker brings news and when the user presses a key.

**Why this priority**: an operator console shows what changes in the service while it waits for the
operator; that is the case spec 081 answered for lines.

**Independent Test**: in key mode under a pseudo-terminal, a worker emits every 100 ms while keys are
typed at 250 and 550 ms; the program receives ticks and keys in the order of their times, each within
20 ms.

**Acceptance Scenarios**:

1. **Given** key mode and workers, **When** the program waits for the first event, **Then** it gets a
   key or an arrival, whichever comes first; a key waiting comes before a waiting message, as a line
   does in spec 081.
2. **Given** a time limit and nothing in time, **When** the program waits, **Then** it is told the limit
   passed.
3. **Given** the end of input (the terminal closed, the pipe ended), **When** the program waits,
   **Then** it is told once, as spec 081 tells the end of lines.

---

### User Story 3 - The terminal is always given back (Priority: P1)

However the program ends, the terminal is left as it was before key mode: echo and line editing work in
the shell afterwards.

**Why this priority**: a program that leaves the terminal without echo forces the user to type `reset`
blind; for an agent-written program, the failure paths are the common ones.

**Independent Test**: under a pseudo-terminal, a program in key mode is ended by returning from `main`,
`exit`, a runtime error, `--timeout`, Ctrl-C and SIGTERM; after each, the terminal's settings are those
it had before.

**Acceptance Scenarios**:

1. **Given** key mode, **When** the program leaves key mode, **Then** the terminal is as before.
2. **Given** key mode, **When** the program ends in any way it can observe (its main function returns,
   `exit`, a runtime error, `--timeout`, Ctrl-C, SIGTERM, SIGHUP), **Then** the terminal is restored
   before the program exits.
3. **Given** a program killed with SIGKILL, **When** it dies, **Then** the terminal cannot be restored
   by it; the documentation says so and names `reset`.
4. **Given** key mode switched on twice, or off when it is not on, **When** called, **Then** nothing
   changes and no error is given.

---

### User Story 4 - The window's size (Priority: P2)

A developer asks for the terminal's size in rows and columns to lay out the screen, and learns when it
changed so the screen can be redrawn.

**Why this priority**: a screen that ignores the size breaks on the first resize, but a fixed layout is
usable for a first version.

**Independent Test**: under a pseudo-terminal of 24 × 80 the size is 24 rows and 80 columns; resized to
40 × 120 while the program waits for keys, the program receives a resize event and then reads 40 × 120.

**Acceptance Scenarios**:

1. **Given** standard output or input that is a terminal, **When** asked, **Then** the size is its rows
   and columns.
2. **Given** no terminal, **When** asked, **Then** an error value says so.
3. **Given** a program waiting for keys (alone or with workers), **When** the window is resized, **Then**
   the wait gives a resize event, once per resize that happened while nothing read it (several resizes
   between two waits give one event).

---

### User Story 5 - Recorded, replayed, tested (Priority: P1)

A program that reads keys can be recorded and replayed, and tested without a terminal.

**Why this priority**: vo's promise; and agents test their programs without a terminal.

**Independent Test**: a key-mode session under a pseudo-terminal is recorded; replayed without a
terminal, the program prints the same output and ends with the same status.

**Acceptance Scenarios**:

1. **Given** `vo run --record`, **When** the program switches modes, reads keys, asks the size and waits
   with workers, **Then** the recording holds what each call gave; **When** replayed, **Then** each gives
   the same, with no terminal and no change to any terminal.
2. **Given** `vo test`, **When** a test reads keys from the test run's input, **Then** it gets them
   decoded as in story 1, scenario 6; asking for key mode or the size gives the "not a terminal" error
   value even when the tests run in a terminal, so a test never changes the developer's terminal and
   gives the same result wherever it runs.
3. **Given** reading keys or switching mode, **When** the program is checked, **Then** the function must
   declare the `input` effect, as `read_line` does; asking the size needs `console`.

---

### User Story 6 - Documented, within budget (Priority: P2)

**Acceptance Scenarios**:

1. **Given** the reference, **When** read, **Then** it names the key and size operations within its
   token budget.
2. **Given** the guide, **When** read, **Then** it shows a small full-screen loop (keys, a worker, a
   redraw on resize) and says how the terminal is restored and what SIGKILL leaves.
3. **Given** the documented examples of the new items, **When** the doc tests run, **Then** they pass.

### Edge Cases

- Key mode while a line is half typed: what was typed before key mode is given as keys.
- Leaving key mode with keys not yet read: they stay, and later reads get them (as lines, after Enter
  completes one, for `read_line`).
- `read_line` in key mode: it still returns a line, made of the keys up to Enter, with no echo; the
  documentation says to leave key mode for line editing.
- Bracketed paste and mouse reports are not asked for; a terminal that sends them anyway gives them as
  unknown keys (story 1, scenario 4).
- Standard input a terminal but standard output not (output piped to a file): key mode works; the size
  comes from the input's terminal.
- A program in a worker or a `concurrent_map` task: switching mode and reading keys are refused as
  reading input is there (R0007, E0511). A request worker is not refused, as `read_line` is not.
- Ctrl-Z (suspend): the terminal is restored while the program is stopped, and key mode is set again
  when it continues (`fg`); the wait then gives a resize event, so the screen is redrawn.
- Two programs on one terminal (a vo program run by another): only the one that switched restores.
- `--timeout` while in key mode: R0009 as today, the terminal restored first.
- Non-UTF-8 bytes: an unknown key carrying them (scenario 1.4).

## Requirements *(mandatory)*

### Functional Requirements

**Key mode and keys**

- **FR-001**: The program MUST be able to switch its terminal to key mode (no echo, no waiting for Enter)
  and back. Switching when already in that mode MUST do nothing.
- **FR-002**: In key mode Ctrl-C MUST still end the program as it does today.
- **FR-003**: The program MUST be able to read the next key, with or without a time limit. A key MUST be
  one of: a printable key's text (one character), Enter, Tab, Backspace, Escape, the four arrows, Home,
  End, Page Up, Page Down, Insert, Delete, F1 to F12, Ctrl with a letter, or an unknown key carrying the
  bytes as they came.
- **FR-004**: A key that arrives as several bytes MUST be given as one key. Escape alone MUST be told
  from the start of a sequence by a wait of at most 50 ms.
- **FR-005**: Asking for key mode when standard input is not a terminal MUST give an error value and
  change nothing; reading keys from such input MUST decode its bytes as keys.
- **FR-006**: The program MUST be able to wait for the first of a key or an arrival from a list of
  workers, with or without a time limit, with the same rules as spec 081: a key waiting comes first; the
  end of input once; `err(ended)` when the input and every worker have ended.

**Restoring**

- **FR-007**: When the program leaves key mode, and when it ends in any way it can observe (return,
  `exit`, runtime error, `--timeout`, SIGINT, SIGTERM, SIGHUP), the terminal's settings MUST be those it
  had before key mode by the time the program has exited (echo and line editing do not change how
  output is written, so an error report written in key mode reads the same).
- **FR-008**: The documentation MUST say that SIGKILL leaves the terminal in key mode and that `reset`
  restores it.

**Size**

- **FR-009**: The program MUST be able to ask the terminal's size in rows and columns; without a terminal
  it gets an error value.
- **FR-010**: While a program waits for keys, a resize of the window MUST be given as a resize event, at
  most one for the resizes since the last wait gave one. A pending resize comes before a waiting key.

**Determinism, tests, limits**

- **FR-011**: `vo run --record` MUST record what each of these operations gave (mode switches, keys,
  sizes, resize events, the wait's choice), and `vo replay` MUST reproduce it without a terminal and
  without changing one.
- **FR-012**: Reading keys and switching mode MUST need the `input` effect; asking the size MUST need
  `console`.
- **FR-017**: Under `vo test`, switching to key mode and asking the size MUST answer "not a terminal",
  whatever the tests' input and output are.
- **FR-013**: A worker and a `concurrent_map` task MUST be refused these operations as they are refused
  reading input (R0007, E0511). In a request worker or a server's background function they MUST behave as
  `read_line` does there (today: no refusal; spec 081, research R5).
- **FR-014**: `read_line`, `receive_line_or_first` and every existing golden case MUST keep their
  behaviour when key mode is never switched on.
- **FR-015**: The feature MUST work on x86-64, ARM64 and RISC-V.
- **FR-016**: Every new exported item MUST have a doc comment with an example that runs; the reference
  MUST stay within its token budget (15,200).

### Key Entities

- **Key**: one key press: a named key, a printable key's text, Ctrl with a letter, or an unknown key with
  its bytes.
- **Key mode**: the terminal state in which keys reach the program one at a time, without echo.
- **Size**: rows and columns of the terminal.
- **KeyOrArrival**: what one wait gives: a key, a resize, the end of input, or a worker's arrival.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: Under a pseudo-terminal, each of the keys of FR-003 typed once is received as itself, 100
  of 100 times; Escape alone arrives within 50 ms; nothing typed is echoed.
- **SC-002**: With a worker emitting every 100 ms and keys typed at set times, every event is received
  within 20 ms of its arrival and in the order of arrival.
- **SC-003**: After 50 runs ended in each of the ways of FR-007 while in key mode, the terminal's
  settings equal those before each run, every time.
- **SC-004**: A resize while the program waits gives one resize event within 50 ms, and the size read
  after it is the new size.
- **SC-005**: 50 recorded key-mode sessions racing a worker each replay to the output and exit status of
  their own run, with no terminal.
- **SC-006**: The reference stays within 15,200 tokens; every doc example passes; the full suite passes
  on x86-64 and the new cases on ARM64 and RISC-V.

## Assumptions

- **Not raw mode in full**: Ctrl-C keeps ending the program (signals stay on) and output processing is
  unchanged, so `print` still starts new lines at the left edge. A program that wants Ctrl-C as a key is
  out of scope.
- **Keys, not a screen library**: drawing is the program's (control sequences through `print`/`write`);
  no screen model, widgets, colours API or alternate-screen helper. A package can build those on these
  primitives.
- **The wait is spec 081's**: keys join the same wait as lines; the shape (one function with a key
  variant, or a mode of the existing one) is the plan's.
- **Common xterm-style sequences**: the keys of FR-003 as the terminals in common use send them (xterm,
  VT220 and their descendants: GNOME Terminal, iTerm2, Windows Terminal, tmux, screen); anything else is
  an unknown key.
- **Under principle VI** (decided with the user): this serves operating services and clients of their
  APIs; the plan's Constitution Check states the case, and if it does not hold the work stops there.
- Out of scope: mouse input, bracketed paste, Ctrl-C as a key, the alternate screen, colours, Windows
  consoles, terminal capability databases.
