# Research: Terminal input

## R1. Key mode: which settings

**Decision**: `TCGETS` on fd 0 into a 36-byte kernel `termios` (`c_iflag`, `c_oflag`, `c_cflag`,
`c_lflag`, `c_line`, `c_cc[19]`); keep a copy; clear `ICANON` (0x2), `ECHO` (0x8) in `c_lflag` and
`IXON` (0x400) in `c_iflag`; `c_cc[VMIN]` = 1, `c_cc[VTIME]` = 0; `TCSETS`. `ISIG` stays (Ctrl-C, Ctrl-Z,
Ctrl-\ keep their signals), `ICRNL` stays (Enter arrives as `\n`), `OPOST` stays (`print` starts lines at
the left edge). `line_mode` puts the copy back. `TCGETS` failing (`ENOTTY`) is `err("not a terminal")`.

In a std.workers worker (`worker_self`) ops 9 and 10 raise R0007 with `read_line`'s message, before any
ioctl: the terminal is the program's. Under `vo test` (`t_running`) op 9 answers `err("not a
terminal")` without an ioctl (FR-017).

**Rationale**: the spec's key mode is "cbreak" plus no flow control: Ctrl-S and Ctrl-Q reach the program
as keys instead of freezing the terminal. Values and ioctl numbers (`TCGETS` 0x5401, `TCSETS` 0x5402,
`TIOCGWINSZ` 0x5413) are asm-generic, the same on x86-64, ARM64 and RISC-V.

**Alternatives considered**: full raw mode (`cfmakeraw`): Ctrl-C would become a key and output would
need `\r\n`; both against the spec's assumptions.

## R2. Restoring on every end

**Decision**:

- `vo_exit` calls `term_restore()` first: return, `exit`, runtime errors (R-codes end through it) and
  `--timeout` (R0009) all pass there.
- While key mode is on, `rt_sigaction` handlers (with `SA_RESTORER` → `vo_sigreturn`, `SA_RESTART`) for
  SIGINT, SIGTERM, SIGHUP: `TCSETS` the copy, set the signal's action to default, unblock it, `kill`
  ourselves with it. The program dies of the signal as it does today (same exit status in the shell).
- SIGTSTP: `TCSETS` the copy, default action, unblock, `kill(getpid(), SIGTSTP)`: the process stops
  there; when continued, the call returns, so the handler sets key mode again, reinstalls itself, and
  marks a pending resize (the screen must be redrawn; the wait's ppoll returned EINTR, so it sees it).
- `line_mode` removes the handlers (default actions back).
- Children forked by tasks, workers and request workers call `term_forget()`: default actions, no copy:
  only the program restores.
- `vo_sigreturn`: x86-64 `mov $15, %eax; syscall`; ARM64 `mov x8, #139; svc #0`; RISC-V `li a7, 139;
  ecall`, each with its C prototype comment.

**Rationale**: FR-002 and FR-007 need the terminal back at once, also during computation and blocking
calls; a handler is the only mechanism that runs then. Everything in a handler is a system call
(async-signal-safe). SIGKILL cannot be caught: documented (FR-008).

**Alternatives considered**: a signalfd for these too (see the plan's Complexity Tracking); a watchdog
process that restores after the program dies (a process per program, and it cannot tell SIGKILL from a
normal end without more machinery).

## R3. Keys: boundaries in C, names in vo

**Decision**: in `src/rt_io.c`, beside the buffer `read_line` uses:

- `stdin_key_len()`: the length of the key at the read position, 0 if incomplete: `0x1b '['` followed
  by parameter bytes up to a final byte 0x40–0x7E; `0x1b 'O' x`; `0x1b` followed by another byte: those
  two bytes (Alt+key, an unknown key); a UTF-8 lead byte with its continuation bytes; any other byte
  alone. An invalid UTF-8 sequence is its first byte alone (an unknown key).
- An incomplete `ESC...` with nothing more for 25 ms (`ESC_MS`; SC-001 wants Escape within 50 ms) is
  complete as it is: `ESC` alone is
  Escape; a cut sequence is an unknown key. At the end of input anything left is complete.
- `rt_read_key` takes the key's bytes (recorded), or empty bytes at the end of input.

`std/terminal.vo` names them with a `match` over the bytes' text: `\n`/`\r` Enter, `\t` Tab, 0x7f/0x08
Backspace, 0x1b Escape, 0x01–0x1a other Ctrl letters, `ESC[A`–`D` and `ESCOA`–`D` arrows, `ESC[H`
`ESC[F` `ESCOH` `ESCOF` `ESC[1~` `ESC[4~` `ESC[7~` `ESC[8~` Home/End, `ESC[2~` Insert, `ESC[3~` Delete,
`ESC[5~` `ESC[6~` pages, `ESCOP`–`S` and `ESC[11~`–`ESC[15~` F1–F5, `ESC[17~`–`21~` F6–F10, `ESC[23~`
`24~` F11–F12; a valid single printable character → `text`; anything else `unknown(bytes)`.

**Rationale**: the boundaries need the shared buffer and the timer; the names are a table an agent can
read. Modified keys (`ESC[1;5A`, Ctrl-Up) are unknown keys in this version.

## R4. The wait: spec 081's, with keys and resizes

**Decision**: `w_wait_input(handles, wait, call, keys)` in `src/workers.c`: with `keys`, readiness is
`stdin_key_len() > 0` (or the end, or the Escape timer passed), the ppoll set also holds the SIGWINCH
signalfd, and a pending resize (from the signalfd or from SIGTSTP's handler) answers 3, before the
input (one answer per pending resize, then cleared). The Escape timer shortens the wait's limit to the
50 ms mark. Answers: 0 limit, 1 a key or the end, 2 workers, 3 resized. `std/terminal.vo`:
`receive_key_or_first` maps 1 to `key(...)` or `input_ended` (empty bytes), 2 to `receive_first(ws,
Wait.at_most(0))`, 3 to `resized`. The end is given once, as in spec 081 (`in_said_end`).

The SIGWINCH signalfd is opened, and SIGWINCH blocked, by `key_mode`; closed and unblocked by
`line_mode`. Outside key mode no resize is reported (FR-010 is about waits for keys).

**Rationale**: one wait for lines and keys; a resize is one more readable fd.

## R5. Size

**Decision**: `TIOCGWINSZ` on fd 1, then fd 0; both failing is `err("not a terminal")`. Under `vo test`
always `err("not a terminal")` (FR-017). Recorded.

## R6. Recording and replay

**Decision**: a new event kind `EVK_TERMINAL` with names `mode` (the result of `key_mode`), `size`
(rows and columns, or the err), `key` (the key's bytes) and `wait` (spec 081's answer word, under
`EVK_WORKER` as there). A replay returns the recorded values and never calls `TCSETS` or installs
handlers.

## R7. Tests

**Decision**:

- `tests/cases/terminal/` (piped input; no terminal): `keys_piped` (every key of FR-003 written as its
  bytes in a `.in`, printed by name; Escape alone at the end of input); `not_a_terminal` (`key_mode()`
  and `size()` answer `err("not a terminal")`); `keys_with_workers` (piped keys come before a worker's
  messages, then `input_ended` once, then the arrivals); `key_in_worker` (R0007); `key_task` (E0511);
  `key_effect` (E0501); `replay` (step case: recorded with piped keys, replayed).
- `tests/terminal.py`, using `pty.fork()` (the program gets a controlling terminal): echo off and keys
  without Enter; each key of FR-003 typed, 100 times (SC-001); Escape alone within 50 ms; restoring after
  return, `exit`, runtime error, `--timeout`, Ctrl-C, SIGTERM, SIGHUP, 50 times each (compare
  `termios.tcgetattr` on the pty before and after, SC-003); Ctrl-Z: settings restored while stopped,
  key mode again after SIGCONT and a resize event; resize with `TIOCSWINSZ`: one event within 50 ms and
  the new size (SC-004); a worker ticking with keys typed at set times (SC-002); 50 recorded sessions
  replayed without a terminal (SC-005); a worker started in key mode does not restore on its own.
