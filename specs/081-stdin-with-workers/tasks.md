---

description: "Task list for vo-lang spec 081: Waiting on standard input and workers at once"
---

# Tasks: Waiting on standard input and workers at once

**Input**: Design documents from `specs/081-stdin-with-workers/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R6), data-model.md, contracts/workers-input.md,
quickstart.md

**Tests**: REQUIRED (constitution IV). Each story's golden cases and its checks in `tests/workers.py`
land first and fail before its code.

**Organization**:
- Setup: nothing to initialize (no new file, module or area).
- Foundational: the stdin buffer helpers and the wait operation; every story needs them.
- US1 (P1) a line or a worker; US2 (P1) end of input and `read_line`; US3 (P1) recording, replay,
  tests, refusals; US4 (P2) documentation.
- Polish: three architectures, `make test`, results.

## Conventions

- **Surface**: exactly contracts/workers-input.md: `export variant LineOrArrival[Out] { line(result[str]);
  arrival(Arrival[Out]); }` and `export fn receive_line_or_first[In, Out](ws: list[Worker[In, Out]],
  wait: Wait) -> result[LineOrArrival[Out], WorkerError] uses input`. Decisions: research.md R1–R6.
- **The operation** `__worker(8, ws, wait)` returns an int: "0 timed out, 1 input, 2 workers"
  (research R2). It never reads a line or a message; the vo function does, with `read_line()` or
  `receive_first(ws, Wait.at_most(0))`.
- **Golden cases** go in `tests/cases/workers/`, named `line_*`. Only ready input (a `.in` file or
  `/dev/null`) and workers whose timing cannot change the outcome (a worker that has already ended,
  or that never emits). Run with `tests/run.sh tests/cases/workers`; accept with `--accept` and review
  the diff. Step cases (record, then replay) use a directory with `main.vo`, `steps` and `expected/`,
  as `tests/cases/workers/record_replay/` does.
- **Timing checks** go in a new group `input` in `tests/workers.py` (registered in `GROUPS`), using its
  `run`, `case`, `module_form`, `SLOW` and `EMULATED` helpers.
- **No existing golden case may change**, except `tests/cases/doc/all*.out` (the module's listing).
- Between edits: `make quick AREA=workers`. Once at the end: `make test`. Never two suites at once.

---

## Phase 2: Foundational (blocking prerequisites)

**Purpose**: the input's readiness and the wait, without the library surface.

- [X] T001 In `src/rt_io.c`, add `int stdin_line_ready(Node *node)`: first the R0007 check exactly as
  `stdin_fill` makes it (`if (worker_self) rt_raise_c("R0007", "A worker cannot read standard input:
  the program reads it and sends what the worker needs.", node);`); then return 1 if `in_eof`, or a
  `'\n'` is in `in_buf[in_pos, in_len)`, or `in_len - in_pos == sizeof in_buf` (with the comment
  `ponytail: a line over 64 KiB counts as ready when the buffer fills; read_line then waits for its
  end. A growable buffer if long interactive lines matter.`); else 0. Declare it in `src/vo.h` beside
  `stdin_fill`.
- [X] T002 In `src/rt_io.c`, add `void stdin_more(void)`: move `in_buf[in_pos, in_len)` to the front
  (`in_len -= in_pos; in_pos = 0`), then one `sys_read(0, in_buf + in_len, sizeof in_buf - in_len)`;
  `> 0` adds to `in_len`; `0` or an error other than EINTR/EAGAIN sets `in_eof = 1`. Call it only after
  `ppoll` said fd 0 is readable. Declare it in `src/vo.h`. `read_line`, `read_all` and `stdin_fill`
  stay unchanged.
- [X] T003 In `src/workers.c`, give `w_wait` an `int with_input` parameter (existing callers pass 0):
  when set, add `{0, POLLIN, 0}` to the `ppoll` set, and when its `revents` is set call `stdin_more()`.
  The `out_flush()` before waiting, the `until` and the `--timeout` deadline (R0009) stay as they are.

**Checkpoint**: `make` builds with zero warnings; `make quick AREA=workers` passes unchanged.

---

## Phase 3: User Story 1 - A line or a worker's message, whichever comes first (P1) 🎯 MVP

**Goal**: `receive_line_or_first` answers with a line or an arrival, the line first when both wait.

**Independent Test**: quickstart.md "A line and a polling worker" prints the ticks and the two lines in
the order of their times.

### Tests for User Story 1 (write first, see them fail)

- [X] T004 [P] [US1] Golden case `tests/cases/workers/line_first.vo` + `.in` (`one\ntwo\n`) + `.out` +
  `.code` (0): a worker `Worker[int, int]` that emits 7 and returns; the program loops
  `receive_line_or_first([w], Wait.forever)` until `err(_)` and prints each answer: expected `line ok
  one`, `line ok two`, `line err eof`, `arrival 0 ok 7`, `arrival 0 err ended`, `err ended`. A file on
  stdin is always ready and the input is checked first (FR-004), so the order does not depend on when
  the worker emits.
- [X] T005 [P] [US1] Golden case `tests/cases/workers/line_types.vo` + `.in` + `.out` + `.code`: the
  same loop over workers whose `Out` is a record `{ id: int, text: str }`: lines and records together
  (FR-002).
- [X] T006 [P] [US1] Golden case `tests/cases/workers/line_wait.vo` + `.code` + `.out` + `.hold-stdin`
  (stdin held open, never written): one worker that never emits; `receive_line_or_first([w],
  Wait.at_most(50))` prints `err timed_out`; `Wait.at_most(0)` too; `Wait.at_most(-1)` stops with
  R0007 (as `bad_wait` does).
- [X] T007 [P] [US1] Golden case `tests/cases/workers/line_timeout.cmd` (`run --timeout 1 {}`)
  + `.vo` + `.err` + `.code` + `.hold-stdin`: the wait with `Wait.forever` on a held-open stdin and a
  worker that never emits stops with R0009 after 1 s, as `tests/cases/run/timeout_stdin` does for
  `read_line`.
- [X] T008 [US1] In `tests/workers.py`, add `group_input` with checks:
  `input/order-and-latency`: a worker emits `"tick N"` every 100 ms, 10 times; the test writes `hello\n`
  at 250 ms and `bye\n` at 550 ms to the program's stdin pipe, then closes it; the program prints each
  event with `now_ms()` relative to its start; the check asserts the order (ticks 0–1, hello, ticks
  2–4, bye, …) and that each line is printed within 20 ms (× `SLOW`) of being written (SC-001).
  `input/partial-line`: the test writes `hel`, waits 300 ms, writes `lo\n`; the program prints the
  line once, at the later time, as `hello`, and ticks in between (FR-005).
  `input/idle-cpu`: the program waits 2 s with `Wait.at_most(2000)` on a held-open stdin and a silent
  worker; the child's user+system time (from `resource.getrusage(RUSAGE_CHILDREN)` deltas) is under
  10 ms (SC-003; skip the bound when `EMULATED`). Register `"input": group_input` in `GROUPS`.

### Implementation for User Story 1

- [X] T009 [US1] In `src/workers.c`, add `WO_WAIT_INPUT` (8) to the op enum and `static long
  w_wait_input(List *handles, Variant *wait, Node *call)`: `ms = w_wait_ms(wait, call)`; loop: build the
  live slots as `w_first` does (skip ended handles and duplicates); `int input = !in_said_end;` if
  `input && stdin_line_ready(call)` return 1; if any live slot `w_ready`, return 2; if `!input && n ==
  0` return 2 (so `receive_first` answers `err(ended)`); if `!w_wait(live, n, until, call, input)`
  return 0. Dispatch it from `worker_op`.
- [X] T010 [US1] In `std/workers.vo`, add `LineOrArrival[Out]` and `receive_line_or_first` with the doc
  comments of contracts/workers-input.md, after `receive_first`. Body: `let ready: int = __worker(8,
  ws, wait);` then `if ready == 0 { return err(WorkerError.timed_out); }`; `if ready == 1 { return
  ok(LineOrArrival.line(read_line())); }`; else match `receive_first(ws, Wait.at_most(0))`: `ok(a)` →
  `ok(LineOrArrival.arrival(a))`, `err(e)` → `err(e)`. The operation takes its type from the annotated `let`,
  as `start_worker`'s `let started: result[int, WorkerError] = __worker(1, body);` does.
- [X] T011 [US1] Run `tests/run.sh tests/cases/workers`, accept T004–T007 after reading their output,
  and `python3 tests/workers.py --group input` (order, partial line, idle CPU pass).

**Checkpoint**: the quickstart's first two sections behave as written.

---

## Phase 4: User Story 2 - End of input and its mix with `read_line` (P1)

**Goal**: the end is given once; every line is given once whichever way it is read.

**Independent Test**: `line_mixed` below.

### Tests for User Story 2

- [X] T012 [P] [US2] Golden case `tests/cases/workers/line_mixed.vo` + `.in` (`a\nb\nc\nd` with no
  last newline) + `.out` + `.code`: `read_line()` → `a`; `receive_line_or_first([], Wait.forever)` →
  `line ok b`; `read_line()` → `c`; the wait → `line ok d` (the last line without a line end, given by
  the wait: FR-005); the wait → `line err eof`; the wait again → `err ended` (empty list: everything
  ended, never a wait forever).
- [X] T013 [P] [US2] Golden case `tests/cases/workers/line_end_once.vo` + `.out` + `.code` (stdin
  `/dev/null`): a worker that emits 1 and 2; the loop prints `line err eof` exactly once, then
  `arrival 0 ok 1`, `arrival 0 ok 2`, `arrival 0 err ended`, `err ended` (FR-006).
- [X] T014 [P] [US2] Golden cases `tests/cases/workers/line_rest.vo` and `line_rest_bytes.vo`, each
  with `.in` (`x\ny\nz\n`) + `.out` + `.code`: the wait gives `x`; then `read_all()` gives `y\nz\n`
  in the first, `bytes.read_stdin()` gives the same bytes in the second (FR-007).
- [X] T015 [US2] In `tests/workers.py` `group_input`, add `input/volume`: 100,000 lines through the
  wait with one idle worker vs `read_line` alone; the wait's run takes at most twice as long (SC-004;
  bound skipped when `EMULATED`).

### Implementation for User Story 2

- [X] T016 [US2] In `src/workers.c`, add `static int in_said_end;` and expose the buffer's state with
  `int stdin_at_end(void)` in `src/rt_io.c` (1 when `in_eof && in_pos >= in_len`; declared in
  `src/vo.h`). In `w_wait_input`, when it returns 1 and `stdin_at_end()`, set `in_said_end = 1` (the
  vo function's `read_line()` then returns `err("eof")`, the one `line(err("eof"))`). Leave it as it is
  in `workers_forget`: a server's background process is forked from the program and shares its input's
  state, as `read_line`'s buffer is copied (research R5).
- [X] T017 [US2] Run the workers cases and `--group input`; accept T012–T014 after reading them.

**Checkpoint**: stories 1 and 2 pass together.

---

## Phase 5: User Story 3 - Recorded, replayed, tested (P1)

**Goal**: recordings replay each wait's answer; refusals match `read_line`'s.

**Independent Test**: 100 recordings of racing runs replay to their own output.

### Tests for User Story 3

- [X] T018 [P] [US3] Step case `tests/cases/workers/line_replay/`: `main.vo` (a worker that emits 1
  and 2, a loop over `receive_line_or_first` printing each answer), `in.txt` (`hi\n`), `steps`:
  `vo run --record r.jsonl main.vo < in.txt`, then `vo replay r.jsonl` (stdin empty by default), and
  `expected/` with the same output twice (as `tests/cases/workers/record_replay/` lays it out; the step
  format is in `tests/steps.py`).
- [X] T019 [P] [US3] Golden case `tests/cases/workers/line_in_worker.vo` + `.out` + `.code`: a worker
  whose function calls `receive_line_or_first` on an empty list; the program receives `failed: …
  R0007 … A worker cannot read standard input…` (as `stdin.vo` does).
- [X] T020 [P] [US3] Golden case `tests/cases/workers/line_task.vo` + `.err` + `.code` (65): a
  `concurrent_map` whose function calls `receive_line_or_first`: E0511 at check time.
- [X] T021 [P] [US3] Golden case `tests/cases/workers/line_effect.vo` + `.err` + `.code` (65): a
  function without `uses input` calls `receive_line_or_first`: the missing-effect error `read_line`
  gives (FR-009).
- [X] T022 [US3] In `tests/workers.py` `group_input`, add `input/replay`: 100 runs (10 when
  `EMULATED`) of a program whose worker ticks every 20 ms while the test writes three lines at
  jittered times, each with `--record`, each replayed (stdin `/dev/null`) to the same stdout, stderr
  and status; and at least two different outputs among the runs when not `EMULATED` (the race is real)
  (SC-002).
- [X] T023 [US3] In `tests/workers.py` `group_input`, add `input/background`: a program whose
  `http.serve_workers_background` background function loops on `receive_line_or_first([], Wait.forever)`
  and prints each line (address `"0"` or a free port other than 8080); the test writes two lines to its
  stdin, waits for them in its output, then ends it with SIGTERM; both lines appear once, in order
  (FR-012's background case, research R5).
- [X] T024 [P] [US3] A `vo test` case in `tests/cases/test/` (`line_wait_test.vo`, stdin `/dev/null`):
  a test calls `receive_line_or_first` on an empty list and expects `ok(LineOrArrival.line(err("eof")))`
  (FR-011).
- [X] T025 [P] [US3] Trace case in `tests/cases/trace/` (`line_wait`, laid out as the existing
  `worker` step case there: `main.vo`, `steps`, `expected/`; `in.txt` with `hi\n`, given as `< in.txt`
  in `steps`): the trace shows `receive_line_or_first`'s
  `call` and its `return` value `ok(LineOrArrival.line(ok("hi")))`.

### Implementation for User Story 3

- [X] T026 [US3] In `w_wait_input` (`src/workers.c`): first, `if (worker_self)` raise R0007 with
  `read_line`'s message (in every mode). When `rcd_mode == 2`, take `rp_take(EVK_WORKER,
  str_from_cstr("wait"))`, read its one word and return it, without polling or looking at stdin (the
  recording already holds the later answers, so `in_said_end` is not needed there). When `rcd_mode ==
  1`, record the answer before returning it: `w_rec = sb_new(); put_word(w_rec, answer);
  w_rec_event("wait");`.
- [X] T027 [US3] In `src/replay.c`, nothing should be needed (`EVK_WORKER` events carry a name); confirm
  a replay that meets `wait` where the recording has `first` reports the usual mismatch (R0014), and
  that a recording from before this change replays unchanged (`tests/cases/workers/record_replay/`).
- [X] T028 [US3] Run the workers cases, `tests/cases/test`, and `--group input`; accept T018–T021,
  T024 and T025 after reading them.

**Checkpoint**: all P1 stories done.

---

## Phase 6: User Story 4 - Documented with an example (P2)

- [X] T029 [US4] `docs/reference.md`: in the `std.workers` row, add `receive_line_or_first` after
  `receive_first`. Run `python3 tests/ref_examples.py`; if over 15,200 tokens, shorten another row's
  wording by the difference (state the change in the commit).
- [X] T030 [P] [US4] `site/docs/guide/workers.md`: after the `receive_first` section, a section "Input
  and workers together" with the quickstart's loop (lines and a polling worker, ending on
  `line(err("eof"))`), one sentence on the line coming first, and one on replay. No development
  material (no spec numbers).
- [X] T031 [P] [US4] `std/workers.vo` header comment: one line naming `receive_line_or_first` for
  waiting on input and workers together. (Dropped: any line above the existing items moves every
  `std/workers.vo` line number in the existing golden traces; the function's own doc comment says it.)
- [X] T032 [US4] Regenerate `tests/cases/doc/all.out` and `all_json.out` (the module listing) with
  `tests/run.sh tests/cases/doc --accept`, review the diff (only the new items); run `python3
  tests/doc_conformance.py` and `make site-check`.
- [X] T033 [P] [US4] `CHANGELOG.md`: an entry under the unreleased section. `docs/roadmap.md`: remove
  the row "Waiting on standard input and workers at once" (the "Terminal input" row stays; drop its
  reference to "the Teams sketch" only if it no longer reads).

---

## Phase 7: Polish & cross-cutting

- [X] T034 `make lint` and a zero-warning build; the instrumented build passes the workers cases
  (`tests/run.sh` with the instrumented `vo`).
- [X] T035 ARM64 and RISC-V under qemu: `tests/cases/workers` and `python3 tests/workers.py --group
  input` with the cross builds (as spec 047's results did).
- [X] T036 `tests/run.sh --stress 1 tests/cases/workers` (GC stress at interval 1).
- [X] T037 `make test` once.
- [ ] T038 `make gate` (the full suite under the instrumented and stress builds, the constitution's
  completion rule for C changes), after asking the user: it is long. (Skipped on 2026-12-09 at the user's word; the
  instrumented build and GC stress at interval 1 passed the workers cases.)
- [X] T039 Write `specs/081-stdin-with-workers/results.md` (what was measured for SC-001–SC-005, the
  golden cases added, files changed outside the plan) and set the spec's status to Implemented.

---

## Dependencies & execution order

- Phase 2 (T001–T003) blocks every story.
- US1 (T004–T011) before US2 (T012–T017): `in_said_end` builds on `w_wait_input`.
- US3 (T018–T028) after US1; it can run beside US2 except for edits to `w_wait_input` (same function:
  do T016 before T026).
- US4 (T029–T033) after US1's surface exists; T030, T031, T033 in parallel.
- Polish last; T037 is the only full suite run, T038 the gate (asked first), T039 the results.

## Parallel examples

- US1 tests: T004, T005, T006, T007 together (separate files); T008 alone (`tests/workers.py`).
- US2 tests: T012, T013, T014 together.
- US3 tests: T018, T019, T020, T021, T024, T025 together; T022 and T023 in turn (`tests/workers.py`).
- US4: T030, T031, T033 together, then T029 and T032.

## Implementation strategy

- **MVP**: Phase 2 + US1. That alone answers the roadmap row for a program that never reaches the end
  of its input.
- Then US2 (a loop that can end), US3 (vo's replay promise; required before release), US4 (docs).
- Commit after each story with its cases passing; `make quick AREA=workers` between edits.
