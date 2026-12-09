# Implementation Plan: Terminal input (keys and window size)

**Branch**: `082-terminal-input` (work on `main`, as for the specs before it) | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/082-terminal-input/spec.md`

## Summary

A new library module, `std.terminal`, over new operations of the existing internal builtin `__worker`
(9 to 13: any std module may call a `__` builtin, so no new builtin is registered) and a new runtime
file `src/terminal.c`:

- `key_mode()` / `line_mode()`: clear `ICANON`, `ECHO` and `IXON` on fd 0 with `TCGETS`/`TCSETS`,
  `VMIN` 1, `VTIME` 0; `ISIG` and output processing stay (R1). The settings before are kept and put back.
- **Restoring** (R2): while key mode is on, handlers for SIGINT, SIGTERM and SIGHUP put the settings
  back and re-raise the signal with its default action, so the program ends exactly as it does today;
  SIGTSTP's handler puts them back, stops the process, and sets key mode again when it continues.
  `vo_exit` puts them back on every other end. A handler needs an `sa_restorer`: a three-line
  `vo_sigreturn` per platform file. Forked children (workers, tasks, request workers) drop the handlers.
- **Keys** (R3): the C side finds where one key ends in the stdin buffer that `read_line` shares (a
  UTF-8 character, a control byte, `ESC [ ... final`, `ESC O x`, `ESC` alone after 50 ms of nothing) and
  gives its bytes; `std/terminal.vo` names them (`Key`).
- **The wait** (R4): `receive_key_or_first(ws, wait)` reuses spec 081's wait in `src/workers.c` with
  keys instead of lines and one more source, SIGWINCH read through a signalfd (blocked, never a
  handler): answers 0 (limit), 1 (a key or the end), 2 (workers), 3 (resized).
- **Size** (R5): `TIOCGWINSZ` on fd 1, then fd 0.
- **Replay** (R6): every operation's answer is an event (`EVK_TERMINAL`); a replay touches no terminal.

| Part | File | What |
|---|---|---|
| Runtime | `src/terminal.c` (new), `src/vo.h` | modes, handlers, size, the signalfd, key boundaries, recording |
| Hooks | `src/workers.c` (the wait takes a keys flag and the resize fd), `src/sys.c` (`vo_exit` restores), `src/task.c`, `src/serve_workers.c`, `src/workers.c` `worker_child` (children drop the handlers), `src/rt_io.c` (key boundary beside the buffer), `src/replay.c` and `src/vo.h` (one event kind) | |
| Platform | `src/platform/{x86_64,aarch64,riscv64}.S` | `vo_sigreturn`, 3 lines each |
| Library | `std/terminal.vo` (new), `src/doc.c` (the module list), `tools/quick.sh` (an area) | contracts/terminal.md |
| Docs | `docs/reference.md` (one library row; words cut elsewhere to stay within 15,200), `site/docs/guide/` (a section in the workers page or a terminal page), `CHANGELOG.md`, `docs/roadmap.md` | |
| Tests | `tests/terminal.py` (new: a pseudo-terminal), `tests/cases/terminal/` (new: piped keys, refusals, replay), `tests/cases/doc/all*.out` | R7 |

## Technical Context

**Language/Version**: C11 (freestanding, no libc); vo for the library; assembly only for `vo_sigreturn`.

**Primary Dependencies**: none new. System calls: `ioctl` (`TCGETS`, `TCSETS`, `TIOCGWINSZ`),
`rt_sigaction`, `rt_sigprocmask`, `signalfd4`, `kill`, `getpid`, `ppoll`.

**Storage**: none.

**Testing**: golden cases with piped input (keys decode the same from a pipe, FR-005); `tests/terminal.py`
with Python's `pty` for key mode, echo, Escape timing, restoring after every end, Ctrl-Z, resize,
latency with a worker, record and replay. `make quick AREA=terminal` between edits, `make test` once.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64. The terminal ioctls and `termios` flag values are
the same on the three (asm-generic).

**Project Type**: compiler toolchain with its standard library.

**Performance Goals**: an event within 20 ms of arrival; Escape alone within 50 ms; a resize within
50 ms.

**Constraints**: no change when key mode is never switched on (FR-014); the reference within 15,200
tokens (15,174 now: a library row costs about 30, so about 10 must be cut elsewhere); platform
assembly under 300 lines each (91, 91, 172 now).

**Scale/Scope**: about 300 lines of C, 9 of assembly, 150 of vo, 350 of Python, 10 golden cases, a step
case and a `vo test` case, a guide page.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first, one form | No syntax. One wait (spec 081's, with keys); one way to switch modes; keys are a variant to `match`, not byte codes to compare. `read_line` stays the form for lines. | Pass |
| II. Machine-readable feedback | No new code: R0007 and E0511 as for reading input; "not a terminal" is an error value. | Pass |
| III. Determinism | Keys, sizes and resizes enter only through named operations, each recorded; a replay changes no terminal. Without key mode nothing changes. Under `vo test` key mode and the size always answer "not a terminal" (FR-017), so a test's result does not depend on where it runs. | Pass |
| IV. Test-first | Golden cases and `tests/terminal.py` before the code. | Pass |
| V. Minimal surface, budget | One module of 7 items, no new builtin (five `__worker` operations); the reference row paid for by cuts elsewhere; no screen library. Assembly: 3 lines per platform, within the platform layer's purpose (system call return paths). | Pass |
| VI. Backend services | **Operate.** vo services run headless on servers reached over SSH; the operator's interface there is the terminal. An operator console written in vo beside a service (a queue's depth, its workers' state, live log lines, keys to pause a worker, retry or drop a job) needs keys and the size, and waits on keys and workers together (spec 081's wait). Today it can only print lines and ask for a typed command per action. **Write**: interactive clients of a service's API (an approval inbox, a chat) are written by the same agents in the same language as the service, sharing its records and its recorded-replay testing. No rendering enters the core: drawing stays the program's own `print` of control sequences, and widgets, colours and screens stay out (a package's work). Decided with the user on 2026-12-09. | Pass (argued) |
| Workflow: C changes | Zero warnings; `make test`; the instrumented build and GC stress on the new cases; the gate when the user asks. | Pass (planned) |

Re-checked after Phase 1: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/082-terminal-input/
├── plan.md
├── research.md          # R1–R7
├── data-model.md
├── quickstart.md
├── contracts/
│   └── terminal.md
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
src/terminal.c (new), src/vo.h, src/workers.c, src/sys.c, src/task.c, src/serve_workers.c, src/rt_io.c,
src/replay.c, src/platform/*.S
std/terminal.vo (new), src/doc.c, tools/quick.sh
docs/reference.md, site/docs/guide/, CHANGELOG.md, docs/roadmap.md
tests/terminal.py (new), tests/cases/terminal/ (new)
```

**Structure Decision**: one new C file owns the terminal (settings, handlers, size, resize fd, recording);
the wait stays spec 081's in `src/workers.c`, given a keys flag.

## Order of work

1. Golden cases and `tests/terminal.py` written and failing; the module registered.
2. `vo_sigreturn`; modes and restoring (exit paths, handlers, children); the restoring checks.
3. Key boundaries and naming; the wait with keys and resizes; size.
4. Recording and replay; refusals.
5. Docs and the reference budget; ARM64 and RISC-V; `make test`; results.

## Complexity Tracking

| Added | Why the simpler way was rejected |
|---|---|
| Signal handlers (the toolchain had none) and `vo_sigreturn` in assembly | A signalfd, as `serve` uses, is read only where the program polls it: Ctrl-C during a computation or a blocking call (sleep, an HTTP request, a database wait) would not end the program until its next wait, breaking FR-002 and FR-007. Handlers act at once; they only restore settings and re-raise, all system calls. |
| Key boundaries in C, names in vo | Boundaries need the buffer `read_line` shares and the 50 ms Escape wait; names are a table, easier to read and extend in vo. |
| A signalfd for SIGWINCH only | A handler would interrupt every blocking call with EINTR on each resize; blocked and read in the wait, a resize touches nothing else (its default action is to ignore it). |
