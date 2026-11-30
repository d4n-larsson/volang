---

description: "Task list for vo-lang spec 070: Event streams the server holds"
---

# Tasks: Event streams the server holds, not a worker

**Input**: Design documents from `specs/070-held-streams/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R12), data-model.md, contracts/held-streams.md, quickstart.md

**Tests**: REQUIRED (constitution IV). Each story's golden cases and its group in `tests/held.py`
land first and fail before its code.

**Organization**:
- Setup: the builtin's shell, the syscall numbers, the test script.
- Foundation: the table (`src/held.c`) and the library functions over the test registry. After it
  subscribe and publish work in tests, with no server.
- US1 (P1) a stream that costs no worker: first under `serve` (the same table, fewer moving parts),
  then the worker messages.
- US2 (P1) the care: comment, drops, bound, descriptors, stop, log, gauge.
- US3 (P2) the background function. Needs US1's publish message only.
- US4 (P2) tests, record and replay. Its test half is the foundation; this phase is the recording.
- Polish: docs, three architectures, `make test`, results.

## Format: `[ID] [P?] [Story] Description`

## Conventions

- **Signatures, answers, results, log fields, messages**: contracts/held-streams.md and
  data-model.md. Limits, verbatim: topics "1 to 16 names", each "1 to 200 bytes, no CR, LF or NUL";
  label "at most 200 bytes"; queued output "over 1 MiB: the stream is dropped (`not_reading`)";
  "25 s ago: a comment is queued"; "30 s ago: dropped (`not_reading`)"; `max_held` "1 to 4096; 0:
  1000"; `HELD_MAX` 4,096; the pause "1 s, doubling to 30 s". Decisions: research.md R1 to R12.
- **C code**: the table is `src/held.c`; `src/serve.c` has the loop and the builtin;
  `src/serve_workers.c` the messages and the background slot. Models: `TW_TAKE` and `sw_take` for a
  message answered on the socket pair; `sv_give` and `sv_take_here` for freeing a `Conn` slot without
  closing its descriptor; `sw_spawn` and the "ended without a word" branch for the background slot.
  Every heap pointer held across an allocation is rooted; after each C task run `make STRESS=1` and
  `tests/run.sh --stress 1 tests/cases/held`.
- **No static buffer over 64 KiB**: the table is parallel static arrays (R4), pointers in arrays of
  their own.
- **Library code is vo** in `std/sse.vo`, reusing `event_text`, `event_problem`, `stream_head`,
  `options_problem`'s header rules, `refusal`, `plain` and `parse_events`. Exported names must be
  unique across the standard library (`tests/std_names.py`).
- **Golden cases** live in `tests/cases/held/` and need no network (the test registry). A case needs
  a `.code` file; accept with `--accept` and review the diff. Everything that needs a server is in
  `tests/held.py`, whose programs are in `tests/held/`.
- **No existing golden case may change**, except `tests/cases/doc/all.out` and `all_json.out`.
  `serve`, `serve_workers`, `sse` and `websocket` cases and `tests/events.py --quick` must pass
  unchanged after every phase.
- **Every wait is bounded in tests**: scripts run programs with a subprocess timeout; clients use
  socket timeouts. Test servers listen on a free port the script picks, never 8080.
- **Doc comments**: every exported item has one with examples in the form `#     EXPR is VALUE`;
  private functions have none. No spec numbers on the site.
- **Shortcuts are marked** with a `ponytail:` comment naming the ceiling and the way up, where they
  are built: the linear scan per publish (T006); 4,096 streams per server (T006); under `serve`
  streams are serviced only between requests (T012); a replay does not run the background function
  (T030).
- `make quick AREA=held` between edits; `make test` once, in T037; the gate is not run. Never two
  suites at once.

---

## Phase 1: Setup

- [X] T001 Add the builtin's shell: `B_SERVE_HOLD` (123, and `B_LAST` 123) in `src/vo.h` with `rt_serve_hold(long op, Str *a, Str *b)` declared, the name `"__serve_hold"` in `src/check_expr.c` (type `(int, str, str) -> result[str]`, beside `__serve_take`), `[B_SERVE_HOLD] = EF_SERVE` in `src/check_effects.c`, `BU_SERVE_HOLD` and its case and static assert in `src/rt_call.c`; `rt_serve_hold` in `src/serve.c` returns `err("no connection")` for now. Add `src/held.c` (empty but for its header comment and `#include "vo.h"`) to `Makefile` wherever `src/serve_workers.c` is listed.
- [X] T002 [P] Add the syscall numbers `SYS_epoll_create1`, `SYS_epoll_ctl`, `SYS_epoll_pwait`, `SYS_prlimit64` to `src/platform/x86_64.h` (291, 233, 281, 302), `src/platform/aarch64.h` and `src/platform/riscv64.h` (20, 21, 22, 261 on both), and whatever `src/platform/hosted.c` needs for the names to resolve as the existing ones do.
- [X] T003 [P] Create `tests/held.py` after the model of `tests/events.py`: `--quick`, `--group NAME`, a helper that starts `build/vo run [--workers N] FILE` on a free port and waits until it accepts, a raw-socket stream client (`open_stream(path) -> socket`, `read_events(sock, n, timeout)` parsing `event:`/`id:`/`data:` and counting comment lines), and an empty table of groups `hold`, `publish`, `care`, `background`, `single`, `replay`, `hostile`, `speed`. Add area `held` to `tools/quick.sh` (cases `held sse serve_workers_steps doc`; scripts `doc_conformance.py std_names.py "held.py --quick"`; files `src/held.c|tests/held.py|tests/held/*`) and `"held.py --quick"` beside `"events.py --quick"` in `Makefile`.

---

## Phase 2: Foundation (the table, the library, the test registry)

**Goal**: `sse.subscribe` and `sse.publish` exist and work under `vo test` with no server.

- [X] T004 [P] Golden cases in `tests/cases/held/` (they fail until T008): `subscribe_test/` (a test calls a handler that subscribes to `["user:7", "everyone"]` with two first events: the response is 200 with `Vo-End: held`; `subscribed()` has one `Subscription` with those topics and events), `publish_test/` (two subscribes naming `a`, one naming `b`: `publish("a", e)` is `ok(2)`, `publish("c", e)` is `ok(0)`; `published("a")` has the event, `published("b")` is empty), `per_test/` (two tests in one file: the second starts with `subscribed()` empty), `invalid/` (every row of the contract's tables that needs no server: no topic, 17 topics, a topic of 0 and of 201 bytes, a topic with `\n`, the same topic twice counted once, `max_held` of -1 and 4097, a header `Content-Type`, a first event with a line break in its name, head and first events over 1 MiB → 500 with the reason; `publish` with an invalid topic, an invalid name, an event over 1 MiB → `err(StreamError.invalid(...))`), `outside/` (a plain program, not a test: `subscribe` gives 500, `publish` gives `ok(0)`).
- [X] T005 Add to `std/sse.vo` per contracts/held-streams.md: records `HeldOptions` and `Subscription`; `topic_problem(topic) -> option.Option[str]`; `subscribe` (checks options with the header rules of `options_problem` and `max_held` "1 to 4096; 0: 1000", the topics "1 to 16 names" with duplicates removed, each first event with `event_problem`; builds `a` as the lines bound, label (`http.request_header(r, "X-Request-Id")` or "", cut to 200 bytes), then the topics; builds `b` as `stream_head` with the options' headers followed by `event_text` of each first event, refused over 1 MiB; calls `__serve_hold(1, a, b)`; `ok` → 200 with `Vo-End: held`; `err(why)` → `refusal(why)`), `publish` (`topic_problem`, `event_problem`, text over 1 MiB → `err(StreamError.invalid(...))`; `__serve_hold(2, topic, event_text(e))` → the count parsed), `subscribed` (`__serve_hold(3, "", "")`, see T007 for the format) and `published` (`__serve_hold(4, topic, "")` through `parse_events`). Doc comments with running examples on all six items.
- [X] T006 Write the table in `src/held.c` per data-model.md and R3 to R5: parallel static arrays of `HELD_MAX` 4,096 (`fd`, `topics`, `label`, `out`, `started`, `written`, `waiting`, `events`), a count of used rows, and the epoll descriptor (made on first use with `EPOLL_CLOEXEC`). Functions: `held_count()`, `held_poll_fd()` (-1 while nothing is held), `held_add(fd, bound, label, topics, first, **why)` (refuses with "busy" at `min(bound, limit)` where limit is set by T017 and is `HELD_MAX` until then; registers `EPOLLRDHUP`; queues `first` and tries to write), `held_publish(topic, text) -> count` (appends to each row whose `topics` has the name as a whole line, tries to write, drops a row whose queue passes 1 MiB), `held_write(i)` (non-blocking `sendto` with `MSG_NOSIGNAL`; sets or clears `EPOLLOUT` and `waiting`), `held_drop(i, why)` (closes, frees the row by moving the last row into it, calls the hook of T019). Mark the two shortcuts (linear scan; 4,096) with `ponytail:` comments.
- [X] T007 Add the test registry to `src/held.c` (R9): two collected lists rooted in globals, subscriptions (label, topics, first text) and published (topic, text); `held_test_reset()` called from `src/testrun.c` where a test starts; `held_test_add`, `held_test_publish(topic, text) -> count` (the subscriptions naming the topic), `held_test_subscribed() -> Str` (per subscription: a line with the number of topics, the topics one per line, a line with the byte length of the first text, the text) and `held_test_published(topic) -> Str` (the texts concatenated). In `std/sse.vo` `subscribed` parses that format (the first text with `parse_events`).
- [X] T008 Make `rt_serve_hold` in `src/serve.c` choose its case: under `vo test` with no connection being handled and not in a worker → the registry (ops 1 to 4); otherwise ops 3 and 4 give empty text, op 1 `err("no connection")`, op 2 `ok("0")`. Accept the cases of T004; `make quick AREA=held`.

**Checkpoint**: the golden cases of T004 pass; nothing else changed.

---

## Phase 3: User Story 1 - A stream that costs no worker (P1) 🎯 MVP

**Goal**: a handler subscribes and returns; any handler publishes; the streams are the server's.

**Independent Test**: `python3 tests/held.py --group hold --group publish`: a server with 2 workers, 200 clients on the stream, an ordinary route still answering, one publish reaching exactly the 50 streams of its topic.

- [X] T009 [P] [US1] Write `tests/held/app.vo`: `web.serve_app` with routes `GET /live/{topics}` (comma-separated topics; subscribes with first events `hello` and the topics as data), `POST /tell/{topic}` (publishes the body as an event named `note`, answers the count), `POST /burst/{topic}/{n}` (publishes events 1 to n, answers the sum of the counts), `GET /plain` (answers "ok"), `GET /twice` (subscribes twice and answers the second response's status); steps `request_ids` and the request log; address and worker count from its arguments. And `tests/held/single.vo`: the same routes on `http.serve`.
- [X] T010 [P] [US1] Fill groups `hold` and `publish` in `tests/held.py` against `app.vo` with 2 workers (they fail until T014): scenario 1 (head `text/event-stream`, the two first events in order, and `/plain` answers while 10 streams are open); scenario 2 (streams on `a` and `b`: `/tell/a` answers the number on `a`, each `a` stream gets the event once, no `b` stream does); scenario 3 (one stream on `a,b` gets both); scenario 4 (`/burst/a/1000`: 1 to 1,000 in order, none twice); scenario 5 (`/tell/nobody` answers 0); the story's independent test (200 streams, 50 on the topic); `/twice` gives 500 for the second; a request with bytes after it gets 400; the request log has one `request` line with `end` `held` per subscribe. `--quick` runs each with small numbers.
- [X] T011 [US1] In `src/serve.c`, `sv_round`: when `held_poll_fd() >= 0` add it to the poll set and, when it is readable, call `held_service()`; add `held_service()` to `src/held.c`: `epoll_pwait` with timeout 0 in batches of 64, `EPOLLOUT` → `held_write`, `EPOLLRDHUP`/`EPOLLHUP`/`EPOLLERR` → `held_drop(i, "client_gone")`. (The descriptor's row is found through the epoll event's data: keep a generation or look the fd up; rows move when one is dropped.)
- [X] T012 [US1] Subscribe and publish in this process (R8): in `rt_serve_hold`, when a connection is being handled by `serve` (`sv_conn >= 0`), op 1 frees the `Conn` slot as `sv_take_here` does (same refusals: "no connection", "bytes after the request"), calls `held_add`, and on a refusal by `held_add` puts the slot back so the response is sent as usual; `rt_serve_reply` must send nothing to a connection that was held (as it sends nothing to a taken one); op 2 calls `held_publish`. `ponytail:` comment: under `serve` streams are serviced only between requests; `serve_workers` for more. Group `single` in `tests/held.py` (the scenarios of T010 with small numbers against `single.vo`) passes.
- [X] T013 [US1] The worker's side in `src/serve_workers.c`: `TW_HOLD` and `TW_PUBLISH` in the enum; `sw_hold_ask(Str *a, Str *b, char **why)` and `sw_publish(Str *topic, Str *text) -> long`, both after the model of `sw_take` (flush events, `task_send`, then read the answer on `sw_pair`, skipping stop bytes of value 9: one byte for hold, 8 bytes for publish; a closed pair gives "no connection" and 0). `rt_serve_hold` uses them when `sw_in_worker()`.
- [X] T014 [US1] The server's side in `sw_messages`: `TW_HOLD` (only from a `W_BUSY` worker that is not talking; parse bound, label, topics; `sv_give(w->conn, &why)` then `held_add`; granted: `w->conn = -1` and a new flag `w->held = 1` so `TW_RESPONSE` sends nothing to the connection; refused: the byte 2, 3 or 4 as `TW_TAKE` answers, the connection left for the response) and `TW_PUBLISH` (`held_publish`, the count written to `w->pair` with `MSG_NOSIGNAL | MSG_DONTWAIT`). Clear `w->held` at `TW_RESPONSE` and wherever a worker's request ends otherwise. Groups `hold` and `publish` pass; `make quick AREA=held,serve_workers,events`.

**Checkpoint**: the MVP. Streams no longer hold workers; idle streams are not yet looked after.

---

## Phase 4: User Story 2 - The server looks after what it holds (P1)

**Goal**: comments on idle streams, dead and slow clients dropped, a bound, a clean stop, one log record per stream, the gauge.

**Independent Test**: `python3 tests/held.py --group care`.

- [X] T015 [P] [US2] Fill group `care` in `tests/held.py` (fails until T021): an idle stream gets a comment line within 26 s and no event (the full run only; `--quick` skips it); a client that closes is dropped: the server's log has one `stream_ended` record with its `request_id`, `ms`, `events` and `end` `client_gone`; a client that never reads while `/burst` fills it is dropped with `not_reading` when over 1 MiB waits, and 9 other streams on the topic received every event meanwhile; a client that takes nothing for 30 s with something waiting is dropped (full run only); with `max_held` 5 (an argument of `app.vo`) the 6th subscribe gets 503 with `Retry-After: 5` and the handler's response is that 503; SIGTERM with 100 streams held: each client sees its stream end at once, the log has 100 records with `end` `stopping`, and the server ends as fast as with none; `/metrics` shows `http_conversations_open` equal to the held streams plus one open `serve_events` stream (add a route `GET /own` to `app.vo` that holds one with `serve_events`); a worker killed with SIGKILL is replaced and the held streams still receive.
- [X] T016 [P] [US2] Step case `tests/cases/serve_workers_steps/held_stop/` after the model of `shutdown/`: two streams held, the stop signal, both ended, the `stopped` record written, exit status 0.
- [X] T017 [US2] Descriptors (R6): in `rt_serve_listen` (`src/serve.c`) raise the soft `RLIMIT_NOFILE` to the hard limit with `SYS_prlimit64` and tell `src/held.c` the limit of streams, soft limit − 512 (at least 16, at most `HELD_MAX`); extend `sv_child_close` to close every held descriptor and the epoll descriptor in a forked child (`held_child_close()`), and check that every fork under a running server goes through it (replacement workers, the background process, tasks forked by a handler's worker hold none).
- [X] T018 [US2] The once-a-second pass (R5): `held_tick(now)` in `src/held.c` (a row `written` 25 s ago gets `:\n` queued and written; a row `waiting` 30 s ago is dropped with `not_reading`); `sv_round` bounds its wait to 1,000 ms while `held_count() > 0` and calls `held_tick` when a second has passed since the last.
- [X] T019 [US2] The log record and the gauge (R12): `held_drop` writes `stream_ended` with `rt_log_write` (level info; fields `request_id`, `ms`, `events`, `end`); the gauge is set from one place to talking workers plus `held_count()` (`sw_gauge` in `src/serve_workers.c`; under `serve`, the taken conversation plus `held_count()`), called whenever a stream is added or dropped.
- [X] T020 [US2] The stop (FR-013): `held_close_all("stopping")` at the first stop signal in both loops (`rt_serve_workers` beside `sw_wake_talking()`; `rt_serve_next` where `drain_end` is set) and in `sv_end`; held streams never count in `sv_pending()`; a `TW_HOLD` after the signal is refused as busy and a `TW_PUBLISH` answers 0.
- [X] T021 [US2] A replaced or cut-off worker (FR-015): check the three places in `src/serve_workers.c` that end a worker (`ended without a word`, the drain's limit, a failed setup) leave the table alone and clear `w->held`; a worker that dies between `TW_HOLD` granted and its response loses nothing (the stream is held; no 500 is written to it). Group `care` and the step case pass; `make STRESS=1` and `tests/run.sh --stress 1 tests/cases/held`.
- [X] T022 [P] [US2] Group `hostile` in `tests/held.py` (SC-010): clients that close before the head, close mid-event, never read, send bytes after the request; topics and events at and over every limit through `/live` and `/tell`: only the contract's answers appear, the server never ends, and `/plain` answers after each.

**Checkpoint**: stories 1 and 2 together are what a one-instance service needs.

---

## Phase 5: User Story 3 - Events from outside the server's requests (P2)

**Goal**: one background function per server, in its own process, that may publish and is restarted.

**Independent Test**: `python3 tests/held.py --group background`.

- [X] T023 [P] [US3] Write `tests/held/ticker.vo` (`web.serve_app_background`; the background function publishes a counter to `ticks` every 100 ms; with argument `fail` it returns `err("boom")` after 3 ticks; with `exit` it calls a runtime error after 3; route `GET /live/{topics}` and `GET /plain` as in `app.vo`) and fill group `background` (fails until T027): a stream on `ticks` gets 1, 2, 3, … in order while `/plain` answers; the background function runs in one process only and no request is answered by it (its `process_id` is printed once); with `fail`: the log has `background_ended` records with `error` `boom` and `again_s` 1, 2, 4, …, and `/plain` answers throughout (SC-007); with `exit`: the same with the runtime error's code; SIGKILL of the background process: a new counter starts within 2 s; SIGTERM ends the server without waiting for the function; a server started with `serve_app` shows no extra process.
- [X] T024 [US3] `__serve_workers` takes a fourth argument: its type in `src/check_expr.c` (the background function `fn(S) -> result[void]` or a marker for none, as the checker best allows: if an optional function argument is awkward, add a second builtin name `__serve_workers_bg` mapping to the same runtime function), `rt_serve_workers(workers, setup, answer, background, call)` in `src/vo.h`, `src/rt_call.c` and `src/serve_workers.c`; the two existing callers in `std/http.vo` pass none. Add `serve_workers_background` to `std/http.vo` and `serve_app_background` to `std/web.vo` per the contract, with doc comments and examples (the address-error example of their siblings).
- [X] T025 [US3] The slot (R7) in `src/serve_workers.c`: `sw[]` gets one more entry (`WORKER_MAX + 1`; `SV_EXTRA_MAX` in `src/vo.h` 195) and state `W_BACK`; `sw_spawn` with a flag makes `worker_run` run the setup and then, instead of the request loop, call the background function under `rt_serve_call_n`'s recovery point with no deadline, then send `TW_BACK_END` (the `err` text, the runtime error's code, or empty) and exit. A failing setup there sends `TW_BACK_END` with its text, not `TW_SETUP_FAILED`. The slot is never `W_READY`, is skipped by the request hand-out, the `starting` wait and the drain's `busy` count.
- [X] T026 [US3] The server's side: `sw_messages` for the slot handles `TW_PUBLISH`, trace and record frames, `TW_BACK_END`; refuses `TW_HOLD` (byte 4); its output pipes are written through as read (`sw_output` each round). When it ends (`TW_BACK_END` or its control pipe closed): reap it, write `background_ended` (`error`, `ran_s`, `again_s`; warn when `error` is not empty), set `again` to now plus the pause ("1 s, doubling to 30 s", back to 1 s after a run of a minute); `sv_round`'s wait is bounded by `again`; when it passes and the server is not stopping, spawn it again. On the first stop signal and in `sw_stop_all` it is killed and reaped, not waited for.
- [X] T027 [US3] Group `background` passes; `make quick AREA=held,serve_workers`; `make STRESS=1`.

---

## Phase 6: User Story 4 - Record and replay (P2)

**Goal**: recordings of servers with held streams replay with no network. (The story's test half was Phase 2.)

**Independent Test**: `python3 tests/held.py --group replay`.

- [X] T028 [P] [US4] Fill group `replay` in `tests/held.py` (fails until T030): `vo run --record` of `app.vo` under a scripted load (subscribes granted and refused at a small `max_held`, publishes with counts 0, 1 and several), then `vo replay` with the network off: same stdout, stderr and exit status; the same for `single.vo`; the same for `ticker.vo` whose background function prints each tick. `--quick`: 3 recordings; the full run: 100 with random delays (SC-009), compared as `tests/serve_workers.py` compares concurrent recordings.
- [X] T029 [US4] Events in `src/vo.h` and `src/replay.c`: `EVK_SERVE_HOLD` (36, "serve_hold", name "request", ok or err with the refusal), `EVK_SERVE_PUBLISH` (37, "serve_publish", name the topic, value the count), `EVK_BACKGROUND_OUTPUT` (38, "background_output", name "1" or "2", value the bytes); `EVK_LAST` 38; the name table and the writer's field rules beside `serve_take`'s.
- [X] T030 [US4] Record and replay in `rt_serve_hold` (`src/serve.c`): recording writes the hold's result and the publish's count into the request's block; a replay takes them (`rp_take`) and touches no table. Background output: when recording, `src/serve_workers.c` writes each piece it relays from the background slot as a `background_output` event between request blocks (through the same ordered path as `sw_hold`'s blocks); `sw_replay` writes those bytes to their stream when it meets one, and never calls the background function (`ponytail:` comment: a replay does not run the background function; its output is replayed, its run is not). The background process's own recording frames are dropped. Group `replay` passes; `tests/cross_replay.py` and `tests/recorded_tests.py --quick` unchanged.

---

## Phase 7: Polish

- [X] T031 [P] Group `speed` in `tests/held.py` (outside `make test`): SC-001 (2 workers, 1,000 streams, one publish to all: every client has it within 1 s), SC-002 (throughput of `/plain` with 1,000 idle streams at least 95% of with none, median of 9 paired rounds as `tests/web_speed.py` measures), SC-003 (the server process's resident memory grows by no more than 16 KiB per stream), SC-004 (4 concurrent `/burst` callers, 100 streams over 10 topics, 100,000 events: each stream exactly its topics' events, per publisher in order), SC-005 (100 streams, 10 never read, 10,000 events: none later than 1 s for the 90), SC-006 (stop with 1,000 held within 1 s more than with none). Fix what fails.
- [X] T032 [P] `docs/reference.md`: the rows for `subscribe`, `publish`, `subscribed`, `published`, `serve_workers_background`, `serve_app_background`, within the 15,000-token budget (cut elsewhere and say where in the change); `tests/ref_examples.py` and `tests/doc_examples.py` pass; `tests/cases/doc/all.out` and `all_json.out` accepted.
- [X] T033 [P] `site/docs/guide/`: on the events page a section on notification streams (subscribe with the state at connect as first events, publish from the handler that changes it, one stream on several topics), the background function relaying an outside channel (the Postgres loop as the example), and the rule for choosing `serve_events` instead. No spec numbers. `tests/site_examples.py` passes.
- [X] T034 [P] `docs/security.md` (the limits: 4,096 streams, 1 MiB waiting, 30 s, topics are the handler's choice and the only authorization), `docs/roadmap.md` (the "not done" note on broadcast and the row "Workers in tasks and servers": event streams are done here, WebSocket rooms are not), `CHANGELOG.md`, and one line under spec 063's first assumption in `specs/063-events/spec.md` pointing here.
- [X] T035 [P] `examples/job-queue/` or the example that already serves a stream: leave `serve_events` where the handler computes the stream; add nothing unless an example has a notification stream. (Check and note the outcome in results.md; no new example for its own sake.)
- [X] T036 The feature's cases and `tests/held.py --quick` on ARM64 and RISC-V under qemu (the syscall numbers of T002), as quickstart.md section 5.
- [X] T037 `make test` once; then `specs/070-held-streams/results.md` with each SC as met or not and how it was measured (SC-008 is kvitter's and stays open until its move), and the spec's status set to Implemented.

---

## Notes from the implementation

- The programs `tests/held.py` runs are in the script itself (`APP`, `TICKER`), as `tests/events.py`
  keeps its programs, not in `tests/held/`. Golden cases are flat files in `tests/cases/held/`.
- T024: `builtin_call` passes three arguments, so the background function is given by a builtin of
  its own, `__serve_background(f)`, called just before `__serve_workers`.
- T011: rows of the table do not move; a free row has descriptor -1, and the epoll event carries
  the row's index.
- Found on the way: the replay's tables of event descriptions ended at `worker` (33), so a mismatch
  on `local_tz` or `serve_take` read past them; both now have their rows.

## Dependencies

- Setup (T001–T003) → Foundation (T004–T008) → US1 (T009–T014) → US2 (T015–T022).
- US3 (T023–T027) needs T013–T014 (publish from a process) and T017 (the child's close); not the rest of US2.
- US4's recording (T028–T030) needs US1; its background part needs T026.
- Polish needs everything; T031's SC-005 and SC-006 need US2.

## Parallel opportunities

- T002 and T003 beside T001.
- T004 beside T005–T007 (cases against code).
- T009 and T010 beside T011.
- T015, T016 and T022 beside T017–T020.
- T023 beside T024.
- T031–T035 beside each other.

## Implementation strategy

1. **MVP**: through T014. Kvitter could already move its streams on one instance; nothing looks after dead clients yet, so it is not for production.
2. **Usable on one instance**: through T022.
3. **Usable on several instances**: through T027 (what kvitter needs).
4. **Complete**: recording, docs, the other architectures, results.
