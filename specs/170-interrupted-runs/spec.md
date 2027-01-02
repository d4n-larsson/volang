# Feature Specification: a run stopped with Ctrl-C keeps its recording and its profile, and what is said about a recording is true

**Created**: 2027-01-02

**Status**: Implemented (2027-01-02), see [results.md](results.md)

**Input**: points 1, 3 and 4 of the notes from voblast (`docs/vo-notes.md` there), and what was found when they were tried again.

- **Ctrl-C loses the report** (point 4). `--profile` prints nothing for a program that is stopped with Ctrl-C. A program with `window` or `serve` has
  no time limit, and is normally stopped that way.
- **Ctrl-C loses the recording too.** `--record` leaves an *empty file*: the recording is written from a buffer at the end. Playing until the bug
  shows and pressing Ctrl-C is how somebody would record it. The same goes for `--trace` and `--mem-stats`.
- **A recording made with an absolute path cannot be replayed** (point 1), and `vo replay` says that the recording is not complete. Recording it again,
  as the message advises, gives the same. So does a replay from another directory.
- **`vo version` does not tell a release from what came after it** (point 3). The released 0.50.0 has no `std.window`; the vo built from `main` has it
  and also says 0.50.0.

## Decisions

- **D1. The first SIGINT or SIGTERM ends such a run as a time limit does**, at the next step or wait, and then by the signal itself. A signal handler
  can do next to nothing safely, but the run already has a place where it can be ended from outside: its deadline. The handler sets the deadline to
  now, and where the deadline is found to have passed, the report and the recording are completed. The status is the signal's, as before.
- **D2. A second signal ends the program at once**, with nothing written. It is the way out when the program is somewhere that no deadline reaches.
- **D3. Only with `--record`, `--trace`, `--profile` or `--mem-stats`.** Any other run ends by the signal as before.
- **D4. A recording that ended by a signal replays to its last input**, and ends with the recorded status (130 or 143). The program would go on, but there
  is no more to give it, and R0014 ("no more inputs") would blame it.
- **D5. `--record` records the path that replay can use.** `vo replay` opens only a relative path without `..` (spec 013, C5), so that somebody else's
  recording cannot name any file on the machine. That stays. A program under the current directory is run by its path from there, however it was
  written. Any other is refused before it runs, with what to do. The path is changed before the program is loaded, since messages and the
  recording's fingerprint have it in them.
- **D6. `vo replay` says what is wrong with the program's path**, and names it: not a path it opens, or no such file here.
- **D7. Between releases the version is the next one with `-dev`**: `0.51.0-dev`. A commit in the output would make two builds of the same source differ
  by more than the source, and would need git to build. `tools/set_version.sh` writes the version where it stands. The release workflow
  refuses a `-dev` tag.

## Requirements

- **FR-001**: with one of D3's options, SIGINT and SIGTERM to the program give the reports and the complete files that a time limit would give, no
  error message, and death by the same signal.
- **FR-002**: it works while the program computes, sleeps, and waits for input, the network, a child, a worker, a terminal key or a window's frame.
- **FR-003**: a worker and a task end by the signal as before. The program's own stop (`stop_requested`, `serve`) is as before, and its end past
  `--drain` also completes the files.
- **FR-004**: a recording of FR-001 replays with the same output up to its last input, and the same status.
- **FR-005**: `vo run --record` with an absolute path, `..` or an empty component runs the same file by its path under the current directory, or is T0001
  when it is not under it or does not end in `.vo`.
- **FR-006**: T0008 for a program path that replay does not open, and for one that is not there, names the path and says what to do.
- **FR-007**: `vo version` says `0.51.0-dev` from now until the release; so do `--json`, `vo mcp` and `vo lsp`. For the `vo` line of a manifest it counts as
  0.51.0.

### Edge Cases

- **A signal before the program's `main` begins** (while it is checked and compiled): as before. There is nothing to report.
- **A program that computes after its last input** replays past the place where it was stopped, until it asks for more or `vo replay`'s time limit.
- **SIGKILL and SIGHUP**: as before, and the recording is lost.
- **A signal in the instant between looking at the deadline and beginning a wait without end**: the wait goes on. The second signal ends it (D2).
- **A built program** (`vo build`) with `--vo-record`: FR-001 holds. FR-005 does not concern it, since it replays itself.

## Success Criteria

- **SC-001**: a program stopped at a random time, 200 times with each signal, always leaves a recording that `vo replay` takes.
- **SC-002**: a run without D3's options makes the same system calls as before.

## Not in this spec

- **Writing the recording as it goes.** It would also survive SIGKILL and a power cut, at a system call for each input.
