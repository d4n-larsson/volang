---

description: "Task list for vo-lang spec 082: Terminal input (keys and window size)"
---

# Tasks: Terminal input (keys and window size)

**Input**: Design documents from `specs/082-terminal-input/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R7), data-model.md, contracts/terminal.md,
quickstart.md

**Tests**: REQUIRED (constitution IV). Each story's golden cases and its checks in `tests/terminal.py`
land first and fail before its code.

**Organization**:
- Setup: the module registered, the test script's skeleton.
- Foundational: `src/terminal.c` with the settings copy and the `__worker` operations dispatched; every
  story needs them.
- US1 (P1) keys; US3 (P1) restoring, right after US1 because key mode must never ship without it;
  US2 (P1) keys with workers; US5 (P1) recording; US4 (P2) size and resize; US6 (P2) docs.
- Polish: three architectures, stress, `make test`, results.

## Conventions

- **Surface**: exactly contracts/terminal.md (`Key`, `Size`, `KeyOrArrival[Out]`, `key_mode`,
  `line_mode`, `size`, `receive_key_or_first`). Key bytes and names: data-model.md's `Key` table,
  verbatim. Decisions: research.md R1–R7.
- **No new builtin**: `std/terminal.vo` calls `__worker` with operations `9` key mode, `10` line mode,
  `11` size, `12` the wait with keys (answers 0 limit, 1 key or end, 2 workers, 3 resized), `13` read one
  key's bytes (empty at the end). `worker_op` in `src/workers.c` dispatches 9–11 and 13 to
  `src/terminal.c`; 12 is `w_wait_input(handles, wait, call, 1)`. Results take their type from an
  annotated `let`, as `start_worker`'s `__worker(1, body)` does.
- **Constants** (asm-generic, the same on x86-64, ARM64, RISC-V): `TCGETS` 0x5401, `TCSETS` 0x5402,
  `TIOCGWINSZ` 0x5413; `c_lflag` `ISIG` 0x1, `ICANON` 0x2, `ECHO` 0x8; `c_iflag` `IXON` 0x400;
  `c_cc` index `VTIME` 5, `VMIN` 6; kernel `struct termios` 36 bytes (4 × u32, u8 line, u8 cc[19]);
  signals SIGHUP 1, SIGINT 2, SIGTERM 15, SIGCONT 18, SIGTSTP 20, SIGWINCH 28; `SA_RESTORER`
  0x04000000, `SA_RESTART` 0x10000000. `ESC_MS` = 25 (Escape alone must arrive within 50 ms: SC-001).
- **Golden cases** in `tests/cases/terminal/` (input piped or from `.in`, never a terminal); step cases
  as `tests/cases/workers/record_replay/` lays them out (`main.vo`, `steps`, `expected/`; stdin with
  `< FILE` in `steps`).
- **Terminal checks** in `tests/terminal.py`: Python's `pty.fork()` + `os.execv` so the program has a
  controlling terminal. The terminal's settings are read on its slave side: the slave's path is
  `os.readlink(f"/proc/{pid}/fd/0")` of the child (`/dev/pts/N`), opened in the test with `O_RDWR |
  O_NOCTTY` and read with `termios.tcgetattr`. Every run has `--timeout` and a subprocess timeout.
  Helpers `case`, `SLOW`, `EMULATED` as in `tests/workers.py`.
- Between edits: `make quick AREA=terminal`. Once at the end: `make test`. Never two suites at once.
- **No existing golden case may change**, except `tests/cases/doc/all*.out` if they list modules.

---

## Phase 1: Setup

- [X] T001 Register the module: add `std/terminal.vo` to `STD_FILES` in `Makefile` (after
  `std/migrations.vo`), `"terminal"` to `doc_modules` in `src/doc.c` (after `"migrations"`), an area
  `terminal) echo "terminal workers doc" ;; # spec 082` in `tools/quick.sh` with its script line
  `terminal) printf '%s\n' terminal.py ;;` beside the `workers` ones, and `terminal.py` to the `make test`
  script list in `Makefile` after `workers.py`.
- [X] T002 Create `std/terminal.vo` with the module header comment (as `std/workers.vo` has: what it is,
  how to import it), `import std.workers;`, and the four types of contracts/terminal.md with doc comments
  and runnable examples (`Key.ctrl("a") == Key.ctrl("a") is true`; `new Size { rows: 24, columns: 80
  }.rows is 24`; for `KeyOrArrival` bind a `Key` first: `let k: KeyOrArrival[int] =
  KeyOrArrival.key(Key.enter); k == KeyOrArrival.key(Key.enter) is true`). Functions come in later tasks.
- [X] T003 Create `tests/terminal.py` with the docstring (groups `keys`, `restore`, `wait`, `size`,
  `replay`), the helpers (`case`, a `session(source, args)` that writes `main.vo` in a temporary
  directory under `build/`, starts `bin/vo run --timeout N main.vo` under `pty.fork()`, and returns an
  object with `write(bytes)`, `read_until(text, timeout)`, `settings()` (the slave's `tcgetattr`, as in the conventions),
  `resize(rows, cols)` (`TIOCSWINSZ` on the master), `signal(sig)`, `wait()` → status), `GROUPS` and
  `main()` as in `tests/workers.py`.

---

## Phase 2: Foundational

- [X] T004 Create `src/terminal.c` (header comment: spec 082, what it owns) with: `static unsigned char
  term_saved[36]`, `static int term_on`, `static int winch_fd = -1`, `int term_resize_pending`; `static
  long term_ioctl(int fd, long req, void *p)` over `vo_syscall3(SYS_ioctl, ...)`; `void term_restore(void)`
  (if `term_on`: `TCSETS` `term_saved` on fd 0; safe to call twice) and `void term_forget(void)` (default
  actions for the five handled signals, `term_on = 0`, close `winch_fd`); `long terminal_op(int op, long
  a0, long a1, Node *call)` dispatching 9, 10, 11, 13 (bodies in later tasks: return the err "not a
  terminal" until then). Declare them in `src/vo.h`. Dispatch from `worker_op` in `src/workers.c`:
  `case 9: case 10: case 11: case 13: return terminal_op(op, a0, a1, call);` and `case 12:` as in the
  conventions. Add `SYS_ioctl`, `SYS_rt_sigaction`, `SYS_kill`, `SYS_getpid` to the platform headers
  `src/platform/*.h` if missing (x86-64 16, 13, 62, 39; ARM64 and RISC-V 29, 134, 129, 172).
- [X] T005 `src/sys.c` `vo_exit`: call `term_restore()` first. `src/task.c` (where it calls
  `workers_forget()`), `src/serve_workers.c` (same), `src/workers.c` `worker_child`: call `term_forget()`.

**Checkpoint**: `make` with zero warnings; `make quick AREA=workers` unchanged.

---

## Phase 3: User Story 1 - Keys as they are pressed (P1) 🎯 MVP

**Goal**: key mode, and keys read one at a time with their names.

**Independent Test**: `tests/terminal.py --group keys`.

### Tests for User Story 1

- [X] T006 [P] [US1] Golden case `tests/cases/terminal/keys_piped.vo` + `.in` + `.out` + `.code`: the
  `.in` holds, in order, the bytes of every row of data-model.md's `Key` table (one form each, plus the
  alternatives for Home, End and F1), `é`, an Alt+x (`ESC x`), a modified arrow (`ESC [1;5A`), an invalid
  byte (0xff), and a final lone `ESC`; the program loops `receive_key_or_first` on no workers and prints
  each key's name (`text é`, `up`, `f 1`, `ctrl a`, `unknown 1b78`…; a helper `name(k: terminal.Key) ->
  str`), then `input_ended`, then `err ended`.
- [X] T007 [P] [US1] Golden case `tests/cases/terminal/not_a_terminal.vo` + `.out` + `.code`: `key_mode()`
  prints `err not a terminal`; `line_mode()` does nothing; stdin `/dev/null`.
- [X] T008 [P] [US1] Golden case `tests/cases/terminal/keys_then_lines.vo` + `.in` (`ab\nline one\nline
  two\n`) + `.out` + `.code`: three keys through `receive_key_or_first` on no workers (`text a`, `text
  b`, `enter`: `\n` is a key); then `read_line()` gives `line one`; then `workers.receive_line_or_first`
  on no workers gives `line two`, then `line(err("eof"))`. Keys and lines read one stream, nothing lost
  or given twice (spec edge cases).
- [X] T009 [US1] `tests/terminal.py` group `keys`: `keys/no-echo` (in key mode, typed `abc` is not echoed
  and arrives as three keys without Enter); `keys/each` (each key of FR-003 typed 100 times, 10 when
  `EMULATED`, arrives as itself: SC-001); `keys/escape-alone` (Escape alone arrives within 50 ms, 50 × `SLOW`
  when emulated); `keys/before-key-mode` (text typed before key mode arrives as keys).

### Implementation for User Story 1

- [X] T010 [US1] `src/terminal.c` ops 9 and 10 first raise R0007 in a worker (`if (worker_self)`, the
  message `stdin_fill` uses). Op 9 `key_mode`: under `vo test` (`t_running`) `err("not a terminal")`
  with no ioctl (FR-017); otherwise `TCGETS` fd 0 into a local; failing → `err("not a
  terminal")` (a `result[void]`); if `term_on` → `ok()`; else copy to `term_saved`, clear `ICANON | ECHO`
  in `c_lflag` (offset 12), `IXON` in `c_iflag` (offset 0), `c_cc[VMIN] = 1`, `c_cc[VTIME] = 0` (cc at
  offset 17), `TCSETS`, `term_on = 1`. Op 10 `line_mode`: if `term_on`, `TCSETS` `term_saved`, `term_on =
  0`. (Handlers come in US3.)
- [X] T011 [US1] `src/rt_io.c`: `long stdin_key_len(void)` per research R3 (0 while incomplete), `long
  esc_since` (the clock when an incomplete `ESC...` was first seen at the read position; 0 otherwise),
  `int stdin_key_ready(Node *node)` (R0007 in a worker as `stdin_line_ready`; 1 when `stdin_key_len() >
  0`, at the end of input, or an incomplete escape older than `ESC_MS`), and `Bytes *rt_read_key(Node
  *node)` (the key's bytes, advancing the read position; an incomplete escape past `ESC_MS` or at the end
  is taken whole; empty at the end of input). Declare in `src/vo.h`. `terminal_op` 13 returns it
  (recording in US5).
- [X] T012 [US1] `src/workers.c` `w_wait_input`: add `int keys`; with `keys`, readiness is
  `stdin_key_ready(call)` instead of `stdin_line_ready`, and when an escape is pending the wait's limit is
  at most `esc_since + ESC_MS`; the end of input sets `in_said_end` as for lines. Spec 081's call passes
  0.
- [X] T013 [US1] `std/terminal.vo`: `key_mode`, `line_mode`, `receive_key_or_first` (answer 1: `let b:
  bytes = __worker(13);` empty → `ok(KeyOrArrival.input_ended)`, else `ok(KeyOrArrival.key(name_of(b)))`;
  2: `receive_first(ws, Wait.at_most(0))` mapped to `arrival`; 0: `err(WorkerError.timed_out)`; 3:
  `ok(KeyOrArrival.resized)`), and the private `name_of(b: bytes) -> Key` implementing data-model.md's
  table exactly. Doc examples: `key_mode() == err("not a terminal") is true`; for `line_mode`:
  `line_mode(); key_mode() == err("not a terminal") is true`; `receive_key_or_first` on an empty list gives `ok(KeyOrArrival.input_ended)`.
- [X] T014 [US1] Run `tests/run.sh tests/cases/terminal`, accept T006–T008 after reading them; `python3
  tests/terminal.py --group keys`.

---

## Phase 4: User Story 3 - The terminal is always given back (P1)

**Goal**: every observable end restores the settings; Ctrl-Z suspends and resumes cleanly.

**Independent Test**: `tests/terminal.py --group restore`.

### Tests for User Story 3

- [X] T015 [US3] `tests/terminal.py` group `restore`: for each end (return, `exit(3)`, a runtime error,
  `--timeout 1`, Ctrl-C written as `\x03`, SIGTERM, SIGHUP), 50 runs (5 when `EMULATED`): settings before
  == settings after, and the exit status is what it is without key mode (run the same program without
  `key_mode()` once to learn it) (SC-003). `restore/twice` (key mode twice, line mode twice: settings
  back). `restore/suspend`: Ctrl-Z (`\x1a`): while stopped the settings are the saved ones; after
  `SIGCONT` key mode is back and the program receives `resized`. `restore/worker`: a program in key mode
  starts a worker that ends by SIGTERM sent to it alone; the terminal stays in key mode (only the program
  restores).

### Implementation for User Story 3

- [X] T016 [US3] `src/platform/x86_64.S`, `aarch64.S`, `riscv64.S`: `vo_sigreturn` (prototype comment
  `/* void vo_sigreturn(void) */`, global label; x86-64 `mov $15, %eax; syscall`; ARM64 `mov x8, #139;
  svc #0`; RISC-V `li a7, 139; ecall`). Declare in `src/vo.h`.
  (Done for x86-64 only: ARM64 and RISC-V kernels return from a handler through the vDSO when no
  restorer is given, and RISC-V's `sigaction` has no restorer field; `SA_HAS_RESTORER`/`SA_HAS_FIELD` in
  the platform headers.)
- [X] T017 [US3] `src/terminal.c`: a kernel `sigaction` struct (handler, flags, restorer, mask: 8 bytes);
  `static void term_handlers(int on)` installing (on) or resetting to default (off) SIGINT, SIGTERM,
  SIGHUP (handler `term_fatal`) and SIGTSTP (handler `term_stop`), flags `SA_RESTORER | SA_RESTART`.
  `term_fatal(int sig)`: `term_restore()`, default action for sig, unblock it (`rt_sigprocmask`
  `SIG_UNBLOCK`), `kill(getpid(), sig)`. `term_stop`: `TCSETS` `term_saved`, default action for SIGTSTP,
  unblock it, `kill(getpid(), SIGTSTP)`; on return (continued): set key mode again from `term_saved` with
  the R1 changes, reinstall the handler, `term_resize_pending = 1`. Key mode (op 9) installs them; line
  mode and `term_forget` remove them.
- [X] T018 [US3] Run `--group restore` and the workers and terminal cases.

---

## Phase 5: User Story 2 - Keys together with workers (P1)

**Independent Test**: `tests/terminal.py --group wait`.

### Tests for User Story 2

- [X] T019 [P] [US2] Golden case `tests/cases/terminal/keys_with_workers.vo` + `.in` (`ab`) + `.out` +
  `.code`: a worker emitting 1 and 2; the loop prints `key text a`, `key text b`, `input_ended`, `arrival
  0 ok 1`, `arrival 0 ok 2`, `arrival 0 ended`, `err ended`.
- [X] T020 [US2] `tests/terminal.py` group `wait`: in key mode, a worker emitting every 100 ms, keys typed
  at 250 and 550 ms: the order and each within 20 ms (SC-002; order only when `EMULATED`); a time limit
  with nothing typed gives `err(timed_out)`.

### Implementation for User Story 2

- [X] T021 [US2] Confirm T012's wait gives workers' arrivals and limits with keys; fix what T019–T020
  show. Run the cases and `--group wait`.

---

## Phase 6: User Story 5 - Recorded, replayed, tested (P1)

**Independent Test**: `tests/terminal.py --group replay` and the step case.

### Tests for User Story 5

- [X] T022 [P] [US5] Step case `tests/cases/terminal/replay/` (`main.vo` as T019's with `key_mode()`
  and `size()` printed first; `keys.txt`; `steps`: `vo run --record r.jsonl main.vo < keys.txt`, `vo
  replay r.jsonl`; `expected/` with the same output twice).
- [X] T023 [P] [US5] Golden cases `tests/cases/terminal/key_in_worker.vo` (R0007 as `failed` in the
  program), `key_task.vo` (E0511, status 65), `key_effect.vo` (E0501 without `uses input`, status 65),
  `size_effect.vo` (E0501 without `uses console`), `key_mode_in_worker.vo` (a worker that calls
  `key_mode()`: the program receives `failed` with R0007, and its own `key_mode()` afterwards still
  answers as before).
- [X] T024 [P] [US5] `vo test` case `tests/cases/test/terminal_keys.vo` + `.code` (stdin `/dev/null`):
  `key_mode()` and `size()` are `err("not a terminal")` and `receive_key_or_first` on no workers is
  `input_ended`. In `tests/terminal.py` group `replay`, `replay/vo-test-in-a-terminal`: the same test run
  with `vo test` under a pty passes too, and the pty's settings are unchanged after it (FR-017).
- [X] T025 [US5] `tests/terminal.py` group `replay`: 50 sessions (5 when `EMULATED`) in key mode under a
  pty, keys at jittered times racing a worker every 20 ms, one resize, recorded; each replayed with stdin
  `/dev/null` and no terminal gives the same stdout, stderr and status (SC-005); the replay process never
  changed the pty's settings (compare before and after a replay run inside a pty).

### Implementation for User Story 5

- [X] T026 [US5] `src/vo.h`: `EVK_TERMINAL (46)`, `EVK_LAST (46)`; `src/replay.c`: its entries in
  `ev_names` (`"terminal"`), `d_table` (`"uses the terminal (`$1`)"`) and `n_table` (`"the terminal's
  answer to `$1`"`), and whatever per-kind checks `EVK_WORKER` has there.
- [X] T027 [US5] `src/terminal.c`: when `rcd_mode == 2`, ops 9, 11, 13 take their `EVK_TERMINAL` event
  (`mode`, `size`, `key`) and return its value without any ioctl, handler or read; when `rcd_mode == 1`,
  record what they returned. Op 12 records and replays as spec 081's `wait` already does (it is the same
  function). Line mode (op 10) is not recorded (it answers nothing) and does nothing in a replay.
- [X] T028 [US5] Run the cases, the step case and `--group replay`; accept T022–T024 after reading them.

---

## Phase 7: User Story 4 - The window's size (P2)

**Independent Test**: `tests/terminal.py --group size`.

### Tests for User Story 4

- [X] T029 [P] [US4] `not_a_terminal` (T007) also prints `size()`: `err not a terminal`.
- [X] T030 [US4] `tests/terminal.py` group `size`: a 24 × 80 pty gives rows 24, columns 80; resized to
  40 × 120 while the program waits: one `resized` within 50 ms (500 when `EMULATED`) and then `size()` is
  40 × 120; three resizes before the next wait give one `resized` (SC-004); `size/output-piped`: with the
  program's standard output redirected to a file (the pty only on its input), `size()` is still the pty's
  size (from fd 0).

### Implementation for User Story 4

- [X] T031 [US4] `src/terminal.c` op 11: `TIOCGWINSZ` (struct of four u16: rows, cols, xpixel, ypixel) on
  fd 1, then fd 0, and under `vo test` (`t_running`) always the err (FR-017); `ok(Size)` built by the vo side from two ints (`__worker(11)` returns a
  `result[list[int]]`; `std/terminal.vo` `size()` maps it to `Size`), err "not a terminal".
- [X] T032 [US4] Resizes: key mode blocks SIGWINCH (`rt_sigprocmask SIG_BLOCK`) and opens `winch_fd =
  signalfd4(-1, {SIGWINCH}, 8, SFD_NONBLOCK | SFD_CLOEXEC)`; line mode and `term_forget` close it and
  unblock. `w_wait_input` with `keys`: if `term_resize_pending` → answer 3 and clear it; poll `winch_fd`
  too (when ≥ 0); when it is readable, drain it and set `term_resize_pending`. Export `winch_fd` through a
  `int term_winch_fd(void)`.
- [X] T033 [US4] Run `--group size` and the cases.

---

## Phase 8: User Story 6 - Documented, within budget (P2)

- [X] T034 [US6] `docs/reference.md`: the library row of contracts/terminal.md, alphabetically placed;
  run `python3 tests/ref_examples.py` and cut words elsewhere until it is within 15,200 tokens (name the
  cuts in the commit).
- [X] T035 [P] [US6] `site/docs/guide/terminal.md` (new; add `"terminal"` after `"workers"` to `GUIDE`
  in `tools/site.py`, which orders the guide's pages, and link it from the workers page's "Input and
  workers together" section and from `site/docs/guide/standard-library.md`'s module list): key mode, a small
  operator-console loop (a worker's ticks, keys, a redraw on `resized`, `q` to leave), restoring
  (every end, Ctrl-Z, SIGKILL and `reset`), and testing with piped keys. The example runs with a
  ```stdin block of key bytes. No development material.
- [X] T036 [US6] `tests/run.sh tests/cases/doc --accept` if the listing changed (review the diff); `python3
  tests/doc_conformance.py`; `python3 tests/site_examples.py`; `make site-check`.
- [X] T037 [P] [US6] `CHANGELOG.md` under `## Unreleased`; `docs/roadmap.md`: a status row for 082,
  the "Terminal input" gap row removed.

---

## Phase 9: Polish & cross-cutting

- [X] T038 `make lint`; zero warnings; the instrumented build passes `tests/cases/terminal`,
  `tests/cases/workers` and `--group keys --group restore` of `tests/terminal.py` (run one group per call).
- [X] T039 `tests/run.sh --stress 1 tests/cases/terminal tests/cases/workers`.
- [X] T040 ARM64 and RISC-V under qemu: `tests/cases/terminal` and every group of `tests/terminal.py`
  with `VO_BIN` set to the cross build.
- [X] T041 `make test` once.
- [ ] T042 `make gate`, after asking the user. (Skipped on 2026-12-09 at the user's word; the instrumented build,
  GC stress at interval 1 and qemu ARM64/RISC-V passed the new cases and `tests/terminal.py`.)
- [X] T043 `specs/082-terminal-input/results.md` (SC-001–SC-006 measured, cases added, files changed
  outside the plan) and the spec's status set to Implemented.

---

## Dependencies & execution order

- Setup (T001–T003) and Foundational (T004–T005) block everything.
- US1 (T006–T014) → US3 (T015–T018): key mode must not exist without restoring for longer than these two
  phases.
- US2 (T019–T021) after US1. US5 (T022–T028) after US1; its T027 touches `src/terminal.c` after T017.
- US4 (T029–T033) after US3 (T032 shares the handlers' setup in `src/terminal.c`).
- US6 after the surface is complete. Polish last; T041 is the only full suite run, T042 asked first.

## Parallel examples

- Setup: T002 and T003 together after T001.
- US1 tests: T006, T007, T008 together; T009 alone (`tests/terminal.py`).
- US5 tests: T022, T023, T024 together.
- US6: T035, T037 together, then T034 and T036.

## Implementation strategy

- **MVP**: Setup, Foundational, US1 and US3 together: keys that can always be given back.
- Then US2 (keys with workers: the operator console), US5 (replay; required before release), US4 (size),
  US6 (docs).
- Commit after each story with its cases passing.
