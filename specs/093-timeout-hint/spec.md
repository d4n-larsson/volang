# Feature Specification: R0009 says when its limit was the default

**Feature Branch**: `093-timeout-hint`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released; long tests pending)

**Input**: finding 12 of `docs/feedback-veamo-2026-12-09.md`. A long-running client stops after 10 s
under `vo run` unless given `--timeout 0`; `vo build`'s executable has no limit. It is documented (the
reference: "`--timeout SEC` ... default 10; `0` disables it"), but it surprised veamo once, and R0009's
message, "Time limit of 10 s exceeded.", does not say that 10 s was a default or how to change it.

Review (2026-12-09):
- **Keep the default.** 10 s protects agent-run programs from loops that never end, which is what
  R0009 exists for; servers are not stopped by it (it limits each handler call, not the server).
  Raising it or removing it for some programs (those that read input, say) would trade that safety for
  one surprise that a message can prevent.
- **The message is the fix.** The person or agent sees R0009 at the moment of surprise; a hint there
  names the two ways out. It must appear only when the limit was the default: with `--timeout N` given,
  the limit was chosen and the current message is right.
- **Tests differ.** Under `vo test` (10 s per test by default) "no limit" is wrong advice for a test; the
  hint there says how to give a test longer.
- **No golden case changes**: every existing case that reaches R0009 passes `--timeout` explicitly.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A long-running program stopped by the default limit (Priority: P1)

A developer runs a client that is meant to run for minutes with `vo run` and no `--timeout`; it stops
after 10 s, and the message says why and what to do.

**Independent Test**: a program that loops for longer than the limit, run with `vo run` and no
`--timeout` (the limit lowered for the test through the same default path), reports R0009 with the
hint; with `--timeout 1` given, it reports R0009 without it.

**Acceptance Scenarios**:

1. **Given** `vo run FILE` without `--timeout`, **When** the program runs past 10 s, **Then** R0009's
   message is "Time limit of 10 s exceeded: `vo run` stops a program after 10 s unless given
   `--timeout SEC`; a program meant to run longer takes `--timeout 0` (no limit) or is built with
   `vo build`."
2. **Given** `vo run --timeout N FILE`, **When** it runs past N s, **Then** the message is as today:
   "Time limit of N s exceeded."
3. **Given** `vo test` without `--timeout`, **When** a test runs past 10 s, **Then** its R0009 message
   is "Time limit of 10 s exceeded: each test gets 10 s unless `vo test --timeout SEC` gives it more."
4. **Given** the JSON report (`--json`), **Then** the same message text (no new field).

### Edge Cases

- `vo replay` and a recording: the same rule (default or given) as the run it replays.
- A server's handler past the default limit (`vo run` of a server, no `--timeout`): the `vo run` hint,
  which applies (the handler call was limited by the default).
- Exit status (124) and the code (R0009) unchanged.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: R0009's message names the default and the ways out when `--timeout` was not given, as in
  User Story 1; unchanged when it was.
- **FR-002**: `vo test`'s variant says how to give a test more time.
- **FR-003**: R0009's catalog entry describes the default (10 s for `vo run` and per test, none for a
  built executable), `--timeout 0`, and `vo build`.
- **FR-004**: No reference change (the reference already states the default).

## Success Criteria *(mandatory)*

- **SC-001**: The three messages of User Story 1 appear exactly, in golden cases.
- **SC-002**: Every existing golden case is unchanged.

## Assumptions

- The default stays 10 s (review above).
- The golden cases cannot wait 10 s each: the cases set the default lower through a test-only
  environment variable if one exists, else run a program that takes just over 10 s in one case per
  command (decided in the plan).
