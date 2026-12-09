# Feature Specification: Waiting on standard input and workers at once

**Feature Branch**: `081-stdin-with-workers`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released)

**Input**: roadmap item "Waiting on standard input and workers at once": "`read_line` blocks,
`receive_first` waits on workers only, and a worker reading stdin is a runtime error (spec 047), so an
interactive client cannot show what a polling worker brings while the user types. Direction: stdin as a
source for `receive_first`, recorded like a worker's messages. Seen sketching a Microsoft Teams chat
client over Graph (2026-12-09)."

Background: since spec 047 a program can wait for the first message of several workers, with or
without a time limit. Standard input is outside that wait. `read_line` waits until a line comes and
nothing else happens meanwhile; a worker cannot take its place, because a worker that reads standard
input stops with R0007 (the program reads it, so the recording holds it). So a program that must react
both to lines on its input and to what its workers bring cannot be written: it either stops listening
to its workers while it reads, or polls.

The case that found it is a chat client: a worker polls a server for new messages while the user types
replies. The same shape appears in programs driven over a pipe by another program (a process that
takes commands as lines on its input while workers deliver results, a sidecar, a tool run by an agent)
and in an operator console beside a running service.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A line or a worker's message, whichever comes first (Priority: P1)

A developer writes a loop that waits for the next event: a line on standard input or a message from
one of the program's workers. Each is handled as it comes; a line typed while the workers are quiet is
handled at once, and a worker's message that arrives while nothing is typed is shown at once.

**Why this priority**: it is the gap the roadmap names; everything else in this spec refines it.

**Independent Test**: a program starts a worker that emits a message every 100 ms; its input gets a
line after 250 ms and another after 550 ms, then ends. The program prints each event as it receives
it: the messages and the two lines in the order of their times, then that input ended.

**Acceptance Scenarios**:

1. **Given** workers and an input with no line yet, **When** the program waits for the first event,
   **Then** it gets the first worker message that arrives, and which worker sent it, as `receive_first`
   gives it today.
2. **Given** a complete line on the input and no worker message waiting, **When** the program waits,
   **Then** it gets the line, without its line end, as `read_line` gives it.
3. **Given** a line and worker messages both waiting, **When** the program waits, **Then** the choice
   is defined: the line comes first (input is treated as the source before the first worker), so a run
   whose events were all waiting behaves the same every time.
4. **Given** a partial line (text without a line end, the input still open), **When** the program
   waits, **Then** that is not an event: the wait goes on until the line is complete, a worker speaks
   or the limit passes.
5. **Given** a time limit and no event within it, **When** the program waits, **Then** it is told the
   limit passed, as `receive_first` says it today.
6. **Given** the workers' messages of any type (a record, a variant, an int), **When** the program
   waits on them together with the input, **Then** it works: the input's lines do not force the
   workers to send text.

---

### User Story 2 - End of input and its mix with `read_line` (Priority: P1)

A developer relies on the input ending (a closed pipe, Ctrl-D) to mean "quit", and also reads lines
with `read_line` before or after the loop (a login prompt, a confirmation).

**Why this priority**: without a defined end the loop cannot stop; without a shared buffer lines are
lost between the two ways of reading.

**Independent Test**: an input of three lines and an end; the program reads the first with
`read_line`, the second through the wait, the third with `read_line`, then waits and is told the input
ended, then waits again and gets only worker messages.

**Acceptance Scenarios**:

1. **Given** the input at its end, **When** the program waits, **Then** it is told once that the input
   ended (as a worker's end is given once); later waits ignore the input and wait on the workers only,
   and with every worker also reported, say that everything ended.
2. **Given** a last line without a line end, **When** the input ends, **Then** that line is given
   first, as `read_line` gives it, and the end after it.
3. **Given** lines read in turn with `read_line` and with the wait, **When** the input holds them all
   at once, **Then** each line is given exactly once, in order, whichever way it was read.
4. **Given** a program with no workers, **When** it waits on the input alone with a time limit,
   **Then** it gets a line, the end, or "no line within the limit": a line with a time limit, with no
   other function for it.

---

### User Story 3 - Recorded, replayed, tested (Priority: P1)

Programs that wait on their input and workers together can be recorded, replayed and tested like any
other.

**Why this priority**: vo's promise is that a recording replays exactly; a wait whose outcome depends
on timing must be recorded as `receive_first`'s outcomes are.

**Independent Test**: the program of story 1, recorded 100 times with lines arriving at slightly
different times, replays each recording to exactly the output and exit status of its own run, without
a terminal, the workers or the network.

**Acceptance Scenarios**:

1. **Given** `vo run --record`, **When** the program waits on input and workers, **Then** the
   recording holds which event each wait gave (a line, a worker's message, the end of input, a time
   limit), in order; **When** replayed, **Then** each wait gives the same event.
2. **Given** `vo test`, **When** a test waits on the input, **Then** it reads the input `read_line`
   reads there (the test run's standard input), and with that at its end says the input ended.
3. **Given** the wait's use of input, **When** the program is checked, **Then** the function that
   waits on the input must declare the `input` effect, as for `read_line`; a function given only
   workers needs none, as today.
4. **Given** `--trace`, **When** the program waits, **Then** the trace shows the wait's call and the
   event it gave, as for any call.

---

### User Story 4 - Documented with an example (Priority: P2)

**Acceptance Scenarios**:

1. **Given** the reference, **When** read, **Then** it shows how to wait on input and workers
   together, in the `std.workers` row and the input row, within the token budget.
2. **Given** the guide, **When** read, **Then** it shows a loop that handles lines and a polling
   worker's messages, with how to end it.
3. **Given** the documented example of the new item, **When** the doc tests run, **Then** it passes.

### Edge Cases

- A worker still may not read standard input (R0007): the input stays the program's, so a recording
  holds it once.
- The list of workers is empty and the input has ended: the answer is that everything ended, never a
  wait forever.
- A line longer than the input buffer: given whole, as `read_line` gives it.
- A `\r\n` line end: removed, as `read_line` does.
- Bytes that are not UTF-8 on the input: as `read_line` treats them.
- Input that is a file or `/dev/null` rather than a terminal or pipe: lines are ready at once and come
  before worker messages (story 1, scenario 3); the end is given after the last line.
- `read_all` or `bytes.read_stdin` after the wait: they get what the wait has not given, nothing twice.
- `--timeout` passes while the program waits: the program stops with the timeout, as for `read_line`.
- A time limit of 0 asks without waiting; a negative one is R0007, as for `receive_first`.
- Called from a worker or a `concurrent_map` task: the wait on input is refused as reading standard
  input there is today (R0007 in a worker, E0511 in a task). A request worker is not refused, as
  `read_line` is not there today.
- A server (`serve`, `serve_workers`): its input is not a stream of requests, so nothing changes for
  it; a server's background function waits on input as the program would (an operator console beside
  a running service).

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: The program MUST be able to wait, in one call, for the first of: the next line of
  standard input, or the next message (or end, or failure) of any of a list of workers, with or without
  a time limit. No new syntax.
- **FR-002**: The workers' message type MUST be free: waiting on input MUST NOT require the workers to
  send text.
- **FR-003**: The answer MUST say which source spoke: the input (a line, its end, or the not-UTF-8 error
  `read_line` gives) or a worker (its
  position in the list, and its message, end or failure), or that the time limit passed, or that every
  source has ended.
- **FR-004**: When a line and worker messages are both waiting, the line MUST be chosen; among workers,
  the earliest in the list, as `receive_first` chooses.
- **FR-005**: A partial line MUST NOT be an event while the input is open. A last line without a line
  end MUST be given before the end of input.
- **FR-006**: The end of input MUST be given once; after it the input is ignored by later waits.
- **FR-007**: Lines read by the wait and by `read_line`, `read_all` and `bytes.read_stdin` MUST come
  from one stream: each byte is given once, in order.
- **FR-008**: The wait MUST NOT use processor time while nothing arrives (no polling).
- **FR-009**: Waiting on input MUST need the `input` effect, checked as for `read_line`.
- **FR-010**: `vo run --record` MUST record each wait's outcome, and `vo replay` MUST reproduce it,
  so that a replay gives the recorded run's output and exit status.
- **FR-011**: Under `vo test` the wait MUST read the same input as `read_line` does there.
- **FR-012**: A worker and a `concurrent_map` task MUST NOT wait on input, with the errors they give
  today for reading it (R0007, E0511). In a request worker or a server's background function the wait
  MUST behave as `read_line` does there (today: no refusal).
- **FR-013**: `receive_first`, `read_line` and every existing golden case MUST keep their behaviour.
- **FR-014**: Every new exported item MUST have a doc comment with an example that runs; the reference
  MUST stay within its token budget; the site mentions no development material.
- **FR-015**: The feature MUST work on x86-64, ARM64 and RISC-V.

### Key Entities

- **LineOrArrival**: what one wait gives: a line of input, the end of input, or a worker's arrival (position
  and message, end or failure).
- **Input source**: the program's standard input, seen by the wait as one more source, before the
  workers.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: In the test of story 1, every event is handled within 20 ms of its arrival, and the
  program's output lists them in the order they arrived, on the three architectures.
- **SC-002**: 100 recordings of runs whose lines and worker messages race each replay to the output
  and exit status of their own run.
- **SC-003**: A program waiting 2 seconds with nothing arriving uses under 10 ms of processor time.
- **SC-004**: An input of 100,000 lines read through the wait, with an idle worker in the list, takes
  no more than twice as long as reading it with `read_line`.
- **SC-005**: The reference stays within its token budget, every doc example passes, the full suite
  passes on x86-64 and the workers cases on ARM64 and RISC-V.

## Assumptions

- **One wait, not a new mechanism**: the input joins the wait spec 047 already has; the shape (a
  function beside `receive_first`, a source value, the answer's type) is chosen in the plan, which
  must meet FR-002.
- **Lines only**: the wait gives whole lines, as `read_line` does. Single keys, raw mode and window
  size are the roadmap's separate "Terminal input" item.
- **The program owns its input**: workers still cannot read it; this keeps one recorded stream and
  answers the chat case, since the program can wait on the input and the poller together.
- **The line comes first** when both are waiting (FR-004): a person's typing is not delayed by a busy
  worker, and any fixed choice gives the same run every time.
- **No echo or prompt handling**: what the terminal shows while the user types is the terminal's; a
  program that prints a worker's message while a line is half typed prints it as it would anyway.
- Out of scope: waiting on files, sockets or other descriptors; input in workers; reading input as
  bytes through the wait; detached or detachable input.
