---

description: "Task list for vo-lang spec 072: teardown, cleanup when a server stops"
---

# Tasks: Teardown, cleanup when a server stops

**Input**: Design documents from `specs/072-server-teardown/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R13), data-model.md, contracts/teardown.md, quickstart.md

**Tests**: REQUIRED (constitution IV). Each story's golden cases and its group in `tests/teardown.py`
land first and fail before its code. Step cases that pin today's stop land before any C change.

**Organization**:
- Setup: the two builtins, the test script and quick area, step cases pinning today's stop.
- Foundation: the library (`with_teardown`, `stopping`, `scripted_stopping`, `Ending.stopping`) and its
  behaviour under `vo test` and outside a server.
- US1 (P1) each worker cleans up: the worker's teardown, the opt-in flag, the stop's windows.
- US2 (P1) conversations hear the stop: the `stopping` end and its delivery during the stop.
- US3 (P2) the background function finishes its step: the stop byte, `stopping()`, the wait, its
  teardown, the sleep.
- US4 (P2) the operator sees what the stop did: `teardown_failed`, the `stopped` fields.
- US5 (P2) test, record and replay; one worker.
- Polish: docs, the example, timing, three architectures, `make test`, results.

## Format: `[ID] [P?] [Story] Description`

## Conventions

- **Signatures, records, fields**: contracts/teardown.md and data-model.md; decisions: research.md R1 to
  R13. Verbatim: the cleanup share is "a third of `--drain`, at most 10 s" (`S = min(D * 1000 / 3,
  10000)` ms); requests until `t0 + D − S`, end calls until `t0 + D − S/2`, everything until `t0 + D`;
  `teardown_failed` fields `worker` ("1-based; 0 the background process") and `error`; `stopped` gains
  `teardowns`, `teardowns_failed`, `teardowns_cut_off`, `ends`, `ends_cut_off` (with a message
  function), `background` (`returned`, `failed`, `ended`; with a background function), `cleanup_ms`,
  only with a teardown; level `warn` when a `_failed` or `_cut_off` count is non-zero or `background`
  is not `returned`.
- **Without a teardown nothing changes**: no end calls, the background process killed at the signal,
  `--drain` as spec 055, the `stopped` record byte for byte. Every existing step case, golden case and
  script passes unchanged after every phase (except the chat program's new `Ending` arm, T006, and
  `tests/cases/doc/all.out`/`all_json.out`).
- **C code**: the stop is in `rt_serve_workers` and `worker_run` (`src/serve_workers.c`); models:
  `TW_BACK_END` for a message with a result byte and text, `sw_setup_block` for recording blocks,
  `rt_serve_background` / `sw_back_next` for a closure given by a builtin, `sw_wake_talking` for the stop
  byte. Every heap pointer held across an allocation is rooted; after each C task `make STRESS=1` and
  `tests/run.sh --stress 1 tests/cases/teardown`.
- **Library code is vo** in `std/http.vo` and `std/websocket.vo`; no two std modules may export one name
  (`tests/std_names.py`).
- **Golden cases** live flat in `tests/cases/teardown/`, need no network and have a `.code` file; accept
  with `--accept` and review the diff. Everything that needs a server is in `tests/teardown.py`, whose
  programs are strings inside it (as `tests/held_ws.py`).
- **Every wait is bounded in tests**; free ports, never 8080. Stops are timed against `--drain` with
  margins scaled by `SLOW` (qemu, the stress build).
- **Doc comments**: every exported item has one with examples in the form `#     EXPR is VALUE`;
  private functions have none. No spec numbers on the site.
- **Shortcuts are marked** with a `ponytail:` comment naming the ceiling and the way up where they are
  built.
- `make quick AREA=teardown` between edits; `make test` once, in T032; the gate is not run. Never two
  suites at once.

---

## Phase 1: Setup

- [X] T001 Add the builtins in `src/vo.h`, `src/check_expr.c`, `src/check_effects.c`, `src/rt_call.c` (`B_COUNT` and `B_LAST` 127, the static assert's first term): `__serve_teardown(f)` (126; a function argument `fn() -> result[void]` whose effects become the caller's, result void, typed as `__serve_background` is; `EF_SERVE`) calling `rt_serve_teardown(void *f)`; `__serve_stopping(op: int) -> bool` (127; `EF_SERVE`) calling `rt_serve_stopping(long op)`. Stubs in `src/serve_workers.c`: `rt_serve_teardown` stores nothing yet, `rt_serve_stopping` returns false.
- [X] T002 [P] Create `tests/teardown.py` after `tests/held_ws.py`: `--quick`, `--group NAME`, `--demo` (start the workers program of quickstart.md §1 on a free port; print port, pid and directory); a server helper from `events.VoServer` with `extra` arguments (`--drain`, `--workers`); `stop(srv, sig=15)` returning code, out, err and the seconds the stop took; `records(err, message)` (from `held_ws.py`); `lines_of(path)`. Add area `teardown` to `tools/quick.sh` (the script `--quick`, `tests/cases/teardown`, the `serve_workers_steps` cases) and `"teardown.py --quick"` to `make test`'s scripts in `Makefile`.
- [X] T003 [P] Step cases that pin today's stop, under `tests/cases/serve_workers_steps/`: `background_stop/` (a background function that prints "tick" every 100 ms; a request; the stop: the `stopped` record, no `background_ended`, exit 0) and `teardown_none/` (3 workers, requests, the stop, the exact `stopped` record). They pass before any C change and must pass unchanged at the end (with `held_stop/` and `held_ws_stop/`).

---

## Phase 2: Foundation (the library)

**Goal**: the new items exist; under `vo test` and outside a server they behave as the contract says.

- [X] T004 [P] Golden cases in `tests/cases/teardown/` (fail until T007): `wrap_test` (`http.with_teardown(setup, teardown)()` under `vo test` returns the setup's `ok(7)` and the teardown does not run; a setup error passes through as `err`), `stopping_test` (`http.stopping()` is false; after `http.scripted_stopping(true)` true; the next test starts false), `ending_test` (a message function given `websocket.Incoming.ended(websocket.Ending.stopping)` on a `scripted_held` conversation runs its end path; `Ending.stopping == Ending.stopping`), `old_match.vo` (a 0.14.0 `match` on `Ending` listing the five old cases: `vo check` gives E0401 "This `match` is missing cases: `stopping`." with the fix; `.code` 1), `outside.vo` (a program that serves nothing: `stopping()` is false; the wrapped setup called from `main` runs the setup only).
- [X] T005 Add to `std/http.vo` after `serve_workers_background`, per the contract: `with_teardown` (the returned setup: `let s = try setup(); __serve_teardown(fn() => teardown(s)); return ok(s);`), `stopping` (`__serve_stopping(0)`), `scripted_stopping` (`__serve_stopping(yes ? 1 : 2)`), each with its doc comment and examples.
- [X] T006 Add `stopping` to `Ending` in `std/websocket.vo` (doc: "The server stopped (closed with 1001). Only in a server given a teardown (http.with_teardown)."), map the word `stopping` to it in `ending_of`; add the arm to `ending_text` in the chat program inside `tests/held_ws.py`.
- [X] T007 `rt_serve_stopping` in `src/serve_workers.c`: op 1 and 2 set `stopping_scripted` (in `src/testrun.c`, reset to 0 at the start of each test beside the held registry's reset), op 0 answers it under `vo test` outside a worker, else false (the server cases come in T018). Accept T004's cases; `make quick AREA=teardown`; `tests/std_names.py`.

**Checkpoint**: the library is complete under `vo test`; no server behaves differently.

---

## Phase 3: User Story 1 - Each worker cleans up what its setup opened (P1) 🎯 MVP

**Goal**: with a teardown, each worker runs it once at the stop after its last request; the stop is bounded by `--drain` with the cleanup share.

**Independent Test**: `python3 tests/teardown.py --group workers --group limits`.

- [X] T008 [P] [US1] Write `WORKERS` inside `tests/teardown.py` (`serve_workers` with workers from an argument, `with_teardown(setup, teardown)`; setup gives each worker its number from a file counter it creates in `out/`; teardown appends `bye N` to `out/teardowns.txt`; routes: `/x` answers "x N", `/slow?ms=M` sleeps then answers, `/crash` stops the worker with a runtime error outside the handler's recovery (as `held_ws.py`'s crash), `/exit` calls `exit(3)` only from the teardown when a flag file says so; variants by argument: the teardown fails with an error value, with a runtime error, never returns, calls `exit`; a setup that fails on worker 2). Fill groups `workers` and `limits` (fail until T011): spec story 1 scenarios 1 to 6 (one line per worker, written after the last answered request: the file's mtime after the last response's time; three lines for 3 workers; error value, runtime error and `exit` logged with `teardown_failed`, the others still run, exit status 0; a teardown that never returns is cut off at `--drain`; a crashed and replaced worker: only the replacement's line; a failed setup: none; no teardown: no file, the `stopped` record as T003 pins); limits: `--drain 3` (a `/slow?ms=5000` request is cut off at 2 s, teardowns still run, the stop ends by 3 s), `--drain 0` (all cut off, logged), a second signal during the teardowns (ends at once).
- [X] T009 [US1] In a worker (`src/serve_workers.c`): `rt_serve_teardown` stores the closure in `sw_teardown` when `sw_in_worker()` (else nothing); `worker_run` sends `TW_READY` with one byte (`sw_teardown != 0`); at end of file on the request pipe, when `sw_teardown` is set: `rt_serve_call_n` it inside the recovery point with `deadline_ms` as for a handler, `worker_flush()`, `TW_TEARDOWN {ok byte, text}` (the error value's or runtime error's text), then exit. Add `TW_TEARDOWN` to the enum.
- [X] T010 [US1] In the parent: `TW_READY`'s byte sets `sw_cleanup`; `TW_TEARDOWN` records the worker's result (`torn` 1 or 2) and, when it failed, writes `teardown_failed` (`worker` 1-based, `error`, level warn); a `TM_EXIT` from a worker in `W_TEARING` counts as failed with the text "the teardown ended the process".
- [X] T011 [US1] The windows of research R4 in `rt_serve_workers`: at the first signal compute `sw_stop_t0`, `S`, `sw_req_end = t0 + D − S`, `sw_end_end = t0 + D − S/2`, `sw_stop_end = t0 + D` (without `sw_cleanup`: `sw_req_end = t0 + D` and the rest unused); at `sw_req_end` cut off busy request workers and waiting requests as today's limit does, but with `sw_cleanup` go on instead of breaking; when no request or delivery is outstanding, close the request pipe of every `W_READY` worker and mark it `W_TEARING`; keep polling their control pipes until each sent `TW_TEARDOWN` and exited, or `sw_stop_end`, where the rest are killed and counted as cut off (`sw_counts`); then `sw_finish` without killing. A second signal kills everything as today. `ponytail:` the windows are fixed fractions of `--drain`; per-step limits if operators need them. Groups `workers` and `limits` pass; T003's cases pass unchanged; `make STRESS=1` and the stress run.
- [X] T012 [P] [US1] Step case `tests/cases/serve_workers_steps/teardown_stop/`: 2 workers with a teardown that prints `bye`; requests; the stop: two `bye` lines after the last response, the `stopped` record with the new fields (after T021 it is pinned with them; until then accept it with the old fields and re-accept in T021).

**Checkpoint**: the MVP. Per-worker cleanup works; held conversations and the background function stop as today.

---

## Phase 4: User Story 2 - Conversations hear that the server is stopping (P1)

**Goal**: with a teardown, each held conversation gets one `stopping` end call before the teardowns.

**Independent Test**: `python3 tests/teardown.py --group held`.

- [X] T013 [P] [US2] Write `ROOMS` inside `tests/teardown.py` (`websocket.serve_held` with `with_teardown`; setup opens `data/rooms.db` (SQLite) and creates `online(id primary key)`; the message function inserts its id on a message and deletes it at any end, printing `ended ID REASON`; the teardown prints `bye N`; a flag argument makes the end path sleep 50 ms; one without a teardown). Fill group `held` (fails until T015): spec story 2 scenarios 1 to 6 (200 conversations: after the stop `online` is empty and each id has one `ended ID stopping` line, all before every `bye`; messages waiting at the stop are not handled; with the slow end path and `--drain 3` the ends not made by 2.5 s are counted in `ends_cut_off` and the stop still ends by 3 s; a conversation the client closed just before the stop gets its one `closed` end only; held streams beside them end as today; without a teardown no `ended … stopping` line at all).
- [X] T014 [US2] The `stopping` end in `src/held_ws.c` and `src/held.c` (R5): `held_close_all(why, cleanup)`; with `cleanup`, each open conversation row goes through `hw_end(i, "stopping", 1001, close frame, 0)` with its waiting messages dropped (extend `hw_end`'s drop rule to this reason) and the `held_ended` record as today; rows already ended keep their one end item; without `cleanup`, `hw_stop` as today. Streams unchanged.
- [X] T015 [US2] Deliveries during the stop in `rt_serve_workers`: with `sw_cleanup`, end items keep being handed out after `sw_req_end` (requests do not); at `sw_end_end` workers busy with a delivery are killed (no teardown; `hw_delivered` is not called for them, their rows are freed with `hw_stop`) and rows still holding an end item are freed with `hw_stop`, each counted in `ends_cut_off`; delivered ends are counted in `ends`. The teardown phase starts only when none is outstanding. Group `held` passes; `make STRESS=1` and the stress run.

---

## Phase 5: User Story 3 - The background function finishes its step (P2)

**Goal**: the stop notice, `stopping()`, the background function waited for and its teardown, the sleep's early end.

**Independent Test**: `python3 tests/teardown.py --group background`.

- [X] T016 [P] [US3] Write `RELAY` inside `tests/teardown.py` (`serve_workers_background` with `with_teardown`; the background function loops `while not http.stopping()`: print `step K`, sleep 10 s; then prints `bye background` and returns; variants: it ignores the notice (sleeps 60 s in a loop without asking), it returns after 1 s on its own (restart), it fails with an error value at the stop; a route `/stopping` answers `str(http.stopping())`). Fill group `background` (fails until T019): spec story 3 scenarios 1 to 5 (the sleep ends within 100 ms of the signal × SLOW; `background` is `returned`; its teardown line `bye 0` follows `bye background`; ignoring: ended at `--drain`, `background` `ended`, no teardown line from it; restart: a teardown line per run before the next `step 1`; failing: `background_ended` and `background` `failed`; without a teardown it is killed at the signal as T003 pins); `/stopping` answers `false` before the stop; a slow request asking during the drain answers `true`.
- [X] T017 [US3] The stop byte (R6): at the first signal send byte 9 on every worker's pair (`sw_wake_talking` becomes `sw_wake_all`, the talking ones included as today) and, with `sw_cleanup`, on the background process's pair instead of `sw_bg_end()`; `sw_answer_byte` and `sw_take`'s loop set `sw_stop_seen` when they skip a 9.
- [X] T018 [US3] `rt_serve_stopping(0)` in a server: in a worker or the background process `sw_stop_seen`, else a `poll` with no wait on `sw_pair` and a `MSG_PEEK` read of one byte equal to 9 (then set `sw_stop_seen`); in plain `http.serve` (`src/serve.c`) whether its drain began; under `vo test` T007's flag; elsewhere false.
- [X] T019 [US3] The background process at the stop: with `sw_cleanup` it is not killed at the signal; `sw_bg_round` goes on reading it while stopping, never restarts it, and records its end (`returned`, `failed` from `TW_BACK_END`'s how, or `ended` when it is killed at `sw_stop_end`; `background_ended` as today when it failed). In `worker_run`'s background branch: after the function's call, when `sw_teardown` is set, run it as T009 does and send `TW_TEARDOWN` (worker 0) before `TW_BACK_END`, at the stop and before a restart alike. `rt_sleep` (`src/rt_effects.c`): in the background process with `sw_teardown` set, `ppoll` on `sw_pair` (POLLIN) too, and return at once when a 9 is waiting or `sw_stop_seen`. Group `background` passes; `make STRESS=1` and the stress run.

---

## Phase 6: User Story 4 - The operator sees what the stop did (P2)

**Goal**: `teardown_failed` (T010) and the new `stopped` fields.

**Independent Test**: `python3 tests/teardown.py --group record`.

- [X] T020 [P] [US4] Fill group `record` (fails until T021): spec story 4 scenarios 1 and 2 (a failing teardown on one worker of two, a background function that ignores the notice, held conversations: the `teardown_failed` record names worker and error; `stopped` is `warn` with `teardowns` 1, `teardowns_failed` 1, `background` `ended`, `ends` equal to the conversations; a clean stop is `info`; `cleanup_ms` between 0 and the share; a server without a teardown writes the record of T003).
- [X] T021 [US4] `sv_stopped` in `src/serve.c` takes the counts (a struct from `serve_workers.c`, or NULL without `sw_cleanup`) and writes the fields of the contract in that order, `ends`/`ends_cut_off` only with a message function and `background` only with a background function, and the level rule. Re-accept T012's step case with the fields. Group `record` passes.

---

## Phase 7: User Story 5 - Test, record and replay (P2)

**Goal**: recordings of stops with teardowns, end calls and `stopping()` replay offline; one worker is the single-process case.

**Independent Test**: `python3 tests/teardown.py --group replay --group one`.

- [X] T022 [P] [US5] Fill group `replay` (fails until T024): `vo run --record` of `WORKERS` (requests, a route that prints `http.stopping()`, a slow request that asks during the drain, the stop) and of `ROOMS` (conversations, messages, the stop's end calls), then `vo replay` with the network off: same stdout, stderr and exit status; the teardown's output is in the replay once.
- [X] T023 [P] [US5] Fill group `one`: `WORKERS` and `ROOMS` with `--workers 1` give one teardown line, every end call before it, the same records.
- [X] T024 [US5] Events 42 `serve_stopping`, 43 `teardown`, 44 `teardown_end` in `src/vo.h` and `src/replay.c` (names, descriptions, `EVK_LAST` 44); `rt_serve_stopping(0)` records its answer in the current block when recording and takes it when replaying; a worker's teardown events go into a block `teardown` (index) … `teardown_end` (result) that the parent writes after `sw_write_all_held()` (as `sw_setup_block`); `sw_replay`, when the next event is `teardown`, runs the teardown its own setup registered on the first block and skips the others, then returns. Groups `replay` and `one` pass.

---

## Phase 8: Polish

- [X] T025 [P] `docs/reference.md` (R12): the `std.http` row names `with_teardown` and `stopping`; the `serve_workers` bullet gains "wrap `setup` with `with_teardown(setup, teardown)` to run `teardown(state)` in each worker at the stop"; the `std.websocket` row's `Ending` mention, if any, stays correct. Cut the same number of words elsewhere and say where in the change; `tests/ref_examples.py` (15,200) and `tests/doc_examples.py` pass; accept `tests/cases/doc/all.out` and `all_json.out`.
- [X] T026 [P] `site/docs/guide/operating.md`, section "Stopping": the teardown (an example with a database and a flush), what giving one turns on, the timeline with `--drain 30` (20 s, 25 s, 30 s), the new `stopped` fields and `teardown_failed`; `site/docs/guide/events.md`: the stop's end in the held-conversation section and the background function's `while not http.stopping()` loop. No spec numbers. `tests/site_examples.py` passes.
- [X] T027 [P] `CHANGELOG.md` (Unreleased: "What may stop or change a program written for 0.14.0": a `match` on `websocket.Ending` that lists every case needs `case stopping`; the new functions), `docs/roadmap.md` (the 072 section), one line in `specs/071-held-websockets/spec.md`'s assumption "No end calls are made when the server stops" pointing to spec 072.
- [X] T028 [P] `examples/match-lobby/` (SC-007, R13): `http.with_teardown(open_lobby, close_lobby)` in `src/main.vo`; `close_lobby` closes the database; `on_message` handles `Ending.stopping`: a waiting player leaves `waiting`, a match being played moves to a new table `interrupted` (created in `prepare`) and the opponent is not told (it is stopping too); a test for each; `sim.py --stop-after N`; README's paragraph; re-record `recordings/demo.jsonl`; check SC-007 with 100 players.
- [X] T029 [P] Group `timing` in `tests/teardown.py` (outside `make test`) and the full groups: SC-001 (8 workers, 100 stops under load, 8 lines each), SC-002 (2,000 conversations, an end call that updates a row each, the stop within 5 s, none cut off), SC-003 (the sleeping background function returns within 100 ms), SC-004 (a teardown that never returns: the stop within `--drain` + 1 s), SC-005 (each program of T003 and `held_stop`, with and without this change's binary: the same output and record, stop time within 50 ms; the median of 9), SC-006 (50 replays).
- [X] T030 The feature's golden cases, the step cases and `tests/teardown.py --quick` on ARM64 and RISC-V under qemu, as quickstart.md §5.
- [X] T031 The stress build: `tests/teardown.py --quick` with `VO_BIN` absolute and `VO_GC_STRESS=1`; `tests/run.sh --stress 1 tests/cases/teardown tests/cases/serve_workers_steps`.
- [X] T032 `make test` once; then `specs/072-server-teardown/results.md` with each SC as met or not and how it was measured, and the spec's status set to Implemented.

## Notes from the implementation

- T003: `teardown_none/` was not added: `serve_workers_steps/shutdown/` already pins a stop without a
  teardown (three workers, requests drained, the exact `stopped` record).
- The stop byte ends one sleep of the background function (the one it is in, or the next one); later
  sleeps wait as asked. Ending every later sleep at once made a function that ignores `stopping()` spin
  until it was ended at the limit.
- `drained` in the `stopped` record counts requests only: deliveries to held conversations (and the
  stop's end calls) had been counted too since spec 071.
- The test helper `module_form` (`tests/migrate_058.py`) qualified every bare name a std module exports;
  with `http.stopping` it turned `case stopping` into `case http.stopping`. It now leaves a name after
  `case ` alone. `tests/doc_conformance.py` declares the concrete effects of a returned function's type,
  so `with_teardown`'s example can call the setup it returns.
- The stress build found one unrooted value: the background process read its setup's result after its
  function had run (the teardown then never ran).
- After a review: a worker runs its teardown only when the teardown phase tells it (a request-pipe header
  of kind 2), not whenever its pipe closes; `net.c` tells the worker when it reads the stop byte of a
  taken connection's wait; per-server reset of the teardown-block flag; the background process's early
  sleep end is used up before its teardown; group `taken` added.
- `make test`: the example's `lobby.vo` passed 400 code lines once formatted; its storage moved to
  `src/store.vo`. Seven step cases' recordings changed in their fingerprint only (std/http.vo).
- The step case `teardown_stop` runs with `--log-level warn`: `cleanup_ms` varies from run to run, so
  the `stopped` record is checked in `tests/teardown.py`, not in a step case.

## Dependencies

- Setup (T001–T003) → Foundation (T004–T007) → US1 (T008–T012).
- US2 (T013–T015) needs T011 (the windows and the teardown phase).
- US3 (T016–T019) needs T009–T011 (the background teardown reuses the worker's); T017–T018 do not need US2.
- US4 (T020–T021) needs the counts of US1 to US3.
- US5 (T022–T024) needs US1 and US2; its `stopping()` part needs T018.
- Polish needs everything; T028 needs US2; T029's SC-005 needs T003.

## Parallel opportunities

- T002 and T003 beside T001.
- T004 beside T005–T007.
- T008 and T012 beside T009–T011.
- T013 beside T014–T015; T016 beside T017–T019 (and beside US2).
- T020 beside T021; T022 and T023 beside T024.
- T025 to T029 beside each other.

## Implementation strategy

1. **MVP**: through T012. Per-worker teardown with a bounded stop; nothing else changes.
2. **Games and chats**: through T015: the stop's end calls keep per-conversation state right.
3. **Background**: through T019.
4. **Complete**: the record, replay, docs, the example, timing, other architectures, results.
