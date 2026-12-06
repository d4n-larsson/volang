# Feature Specification: Teardown, cleanup when a server stops

**Feature Branch**: `072-server-teardown`

**Created**: 2026-12-06

**Status**: Implemented

**Input**: User description: "Teardown: cleanup when a server stops. Today (vo 0.14.0) on SIGTERM or
SIGINT a server drains (--drain, default 30 s), writes the `stopped` record and the serve call returns
ok(), so code after it in main runs once in the main process. But: a worker of serve_workers (and of
everything built on it: serve_workers_bytes, serve_background, web.serve_app, serve_app_background,
websocket.serve_held and its _bytes/_background forms, web.serve_app_held) runs setup once and has no
teardown: its process just exits after the drain, so what setup opened closes with the process and work
not yet committed or flushed is lost, and nothing can be logged per worker. The background function
(spec 070) is ended without being waited for, mid-work. Held conversations (spec 071) are closed with
1001 and logged, but the message function gets no end call at the stop, so per-conversation state (a
player in a match, a seat in a room) is never released by the program. Add: (1) an optional teardown
function beside setup, called once in each worker with that worker's setup result when the server stops
(after the drain, before the worker exits), and when a worker is retired normally; not when a worker
crashes or is killed; its failure or runtime error logged, not fatal; bounded by a time limit so a stuck
teardown cannot hold the stop past what the platform allows (Kubernetes' 30 s grace period); (2) the
background function learns that the server is stopping (a way to ask, and its waits ending early) and is
given a bounded time to return before it is ended, its own end logged; (3) at the stop, each held
conversation's end is delivered to the message function (Ending.stopping) before the workers'
teardowns, within the same bound, conversations whose end cannot be delivered in time logged as cut
off. The stop log record says what each step did (teardowns run, failed, cut off; background returned
or ended; ends delivered, cut off). Existing programs keep working unchanged (teardown is optional;
forms without it behave as today). The same in the single-process server, in tests (vo test can
exercise a teardown), and in record and replay (a teardown's effects are recorded; replay runs it). Out
of scope: hooks for runtime errors in main, exit, --timeout, a second signal or a crash (those end at
once, as today); signals other than SIGTERM and SIGINT; plain std.http.serve (one process: the code
after serve already covers it); a teardown for a task or a workers.spawn worker."

Background: spec 028 gave servers worker processes, each running the program's `setup` once and then
handling requests with its result; spec 055 made the stop orderly: the server stops accepting, answers
what it has read within `--drain` seconds (default 30), writes the `stopped` record, and the serve call
returns `ok()`. Code after that call runs once, in the main process: that is the only cleanup a program
can write today.

Everything a worker holds is outside that reach. A worker that opened a database connection, buffered
log lines or metrics, held a lease or registered itself with another system simply exits after the
drain. SQLite keeps committed transactions, but anything a worker kept in memory to write later is lost,
and nothing can say goodbye to the systems it registered with. The background function (spec 070) is
ended without warning, wherever it is: in the middle of a batch it was relaying, between reading a
message from an outside queue and acknowledging it. Held conversations (spec 071) are closed with 1001
and logged, but the program's message function hears nothing, so the state it keeps per conversation (a
seat in a match, a player marked online, a lock on a shared document) stays as it was when the process
went away, and the next instance starts from a database that says players are still connected.

Services are stopped all the time: every deploy, every scale-down, every node drained by the platform.
Each stop is a chance to lose or corrupt state, and an agent writing a service has no place to put the
code that prevents it.

What this spec must keep:
- **Every existing program** behaves as before, with the same stop timing, unless it gives a teardown:
  the teardown is what turns on all of the stop's cleanup (end calls, the background function's grace
  time, the teardowns). One compile-time change is accepted: spec 071's `Ending` gains a case for the
  stop, so a `match` on it that lists every case needs one more arm (only programs written for 0.14.0,
  released 2026-12-06, can have one); the checker says so with the fix.
- **Principle III**: a recording of a stop replays to the same output and exit status with no network.
- **Principle V**: one way to say "clean up at the stop", the same in every serve form, without a second
  copy of each serve function.
- **The stop stays bounded**: a stuck teardown, background function or message function cannot hold the
  process past a limit the operator controls.

## User Scenarios & Testing *(mandatory)*

The users: AI coding agents writing a vo service that keeps something per worker, runs a background
function or holds conversations; the people who review it; and the people who operate it and stop it
on every deploy.

### User Story 1 - Each worker cleans up what its setup opened (Priority: P1)

An agent writing an API service opens, in `setup`, what every request of that worker uses: a database
handle, a batch of metrics it flushes every hundred requests, a registration with a service directory.
It gives the server a teardown beside the setup. When the operator stops the service, each worker
answers its last request, then runs the teardown once with its own setup result: the teardown flushes
the batch, deregisters, and writes a log record. Then the worker exits and the serve call returns.

**Why this priority**: it is the gap named in the request and the one every multi-worker service has;
with it alone, an agent has a place for per-worker cleanup.

**Independent Test**: a server with 3 workers whose setup gives each worker a number and whose
teardown writes one line naming it to a file; after requests and a stop signal, the file has exactly
three lines, one per worker, written after the last request was answered.

**Acceptance Scenarios**:

1. **Given** a server given a setup and a teardown with W workers, **When** it is stopped by SIGTERM or
   SIGINT, **Then** each worker that is running runs the teardown exactly once, with its own setup
   result, after it has answered its last request, before it exits; the serve call returns after every
   teardown ended.
2. **Given** a teardown that returns an error value, or stops with a runtime error, **When** the server
   stops, **Then** the failure is logged with the worker and the error, the other workers' teardowns
   run, and the serve call still returns `ok()`.
3. **Given** a teardown that does not return in time, **When** the stop's limit passes (FR-010),
   **Then** that worker is ended, the stop is logged as cut off for it, and the server stops anyway.
4. **Given** a worker that crashed or was killed and replaced while serving, **When** the server stops
   later, **Then** the crashed worker's teardown never ran, and the replacement runs its teardown with
   its own setup result.
5. **Given** a worker whose setup failed, **When** the server stops, **Then** no teardown runs for it.
6. **Given** a server without a teardown, **When** it stops, **Then** it behaves as today.

---

### User Story 2 - Conversations hear that the server is stopping (Priority: P1)

An agent writing the match lobby of spec 071 keeps, in SQLite, who is in which match and who is
online. It gives the server a teardown (which closes the database). When the instance is stopped for a
deploy, each held conversation's end reaches the message function like any other end, saying the server
is stopping; the function marks the player offline and
tells the opponent's record the match was interrupted, not lost. The clients are closed with 1001
(going away) as today and reconnect to another instance, which finds a consistent database.

**Why this priority**: spec 071 left this out to keep the stop fast; without it every deploy leaves the
program's per-conversation state wrong, which is the failure games and chats see most.

**Independent Test**: a server with a teardown and 200 held conversations whose message function marks
each conversation's row "online" on the first message and "offline" at its end; after a stop signal,
every row says offline, and each conversation got exactly one end call.

**Acceptance Scenarios**:

1. **Given** held conversations, a message function and a teardown, **When** the server is stopped,
   **Then** each conversation's client is sent the close (1001) and the message function receives one
   end call for it whose reason is `stopping`, after any message of that conversation already being
   handled, before the workers' teardowns.
2. **Given** messages of a conversation that arrived before the stop and were not yet handled, **When**
   the server stops, **Then** they are dropped, not handled, and the end call is the conversation's last
   call, as when the program closes a conversation itself.
3. **Given** 2,000 held conversations, **When** the stop's limit passes before every end call was made,
   **Then** the ends not delivered are logged as cut off, with how many, and the server stops anyway.
4. **Given** a conversation that already ended before the stop (its end call made or queued), **When**
   the server stops, **Then** it gets no second end call.
5. **Given** held event streams (spec 070), **When** the server stops, **Then** they end as today: a
   stream has no message function.
6. **Given** held conversations and no teardown, **When** the server stops, **Then** no end calls are
   made, as today.

---

### User Story 3 - The background function finishes its step (Priority: P2)

An agent writing a service that relays messages from an outside queue to its clients runs that relay as
the background function: it takes a batch, publishes each, then acknowledges the batch. It gives the
server a teardown. When the server stops, the background function is told: the wait it is in (a sleep, a long poll it does with a time
limit) ends early, and it can ask whether the server is stopping, so it finishes or abandons the batch
and returns. The server waits a bounded time for it, logs how it ended, and only then ends it if it has
not returned.

**Why this priority**: today's background functions are written to survive being ended at any point;
the stop notice makes an acknowledged-or-not boundary possible. Services without a background function
do not need it.

**Independent Test**: a background function that loops: sleep 10 s, then write a line; on a stop signal
during the sleep, the sleep ends at once, the function sees that the server is stopping, writes "bye"
and returns; the log says it returned, and the stop took well under 10 s.

**Acceptance Scenarios**:

1. **Given** a server with a teardown and a background function waiting in a sleep, **When** the server
   is stopped, **Then** the sleep ends early and the function can learn that the server is stopping.
2. **Given** a background function that returns after the stop notice, **When** it returns, **Then** it
   is not started again, its end is logged as returned, and the stop goes on.
3. **Given** a background function that ignores the notice, **When** its share of the stop's limit
   passes, **Then** it is ended as today, and its end is logged as ended.
4. **Given** any function asking whether the server is stopping, outside a stopping server (in a handler
   before the stop, in a test, in a program that serves nothing), **When** it asks, **Then** the answer
   is no.
5. **Given** a server with a background function and no teardown, **When** it stops, **Then** the
   background function is ended at once, as today.

---

### User Story 4 - The operator sees what the stop did (Priority: P2)

An operator stopping a service reads the `stopped` record and learns, besides the requests drained and
cut off (spec 055), how many teardowns ran, failed or were cut off, how the background function ended,
and how many conversation ends were delivered or cut off. Each failure has its own record before it,
with the worker and the error. A stop that took longer than expected says which step took the time.

**Why this priority**: without it a teardown that silently fails on every deploy looks the same as one
that works; stories 1 to 3 can be shown first.

**Independent Test**: a server with a failing teardown on one worker of two, a background function that
ignores the notice and held conversations; after a stop, the records name the failing worker, the
background function as ended, and the counts of ends delivered; the `stopped` record's counts match.

**Acceptance Scenarios**:

1. **Given** any server with a teardown, a background function or held conversations, **When** it
   stops, **Then** the `stopped` record carries the counts of each step that applied, with the time each
   took, and its level is `warn` when anything failed or was cut off.
2. **Given** a server with none of them, **When** it stops, **Then** the `stopped` record is as today.

---

### User Story 5 - Test, record and replay (Priority: P2)

An agent tests its teardown with `vo test`: a teardown is an ordinary function of the program, called
with a setup result the test builds; a test can also check that a message function handles the stop's
end, and that the background function returns when told the server is stopping. A recorded run that
was stopped replays offline to the same output, its teardowns and end calls included.

**Why this priority**: Principles III and IV; the feature can be shown before it, but it is not done
without it.

**Independent Test**: a `vo test` that calls the setup and the teardown and checks what the teardown
wrote; a recording of a server stopped with held conversations and a teardown replays to the same output
and exit status with the network off.

**Acceptance Scenarios**:

1. **Given** a teardown, **When** a test calls it with a setup result, **Then** it runs like any
   function, with the effects it declares.
2. **Given** a test, **When** it asks for the scripted stop's end of a held conversation or tells a
   background function the server is stopping, **Then** the function under test behaves as it would at
   a real stop.
3. **Given** `vo run --record` of a server stopped by a signal, **When** `vo replay` runs the recording,
   **Then** it gives the same output and exit status, with the teardowns and end calls run as recorded.

---

### Edge Cases

- **A second signal** during the stop ends the process at once, as today: teardowns and end calls not
  yet made are skipped, and nothing more is logged than today.
- **A teardown that calls `exit`** or stops the program: the worker ends, the failure is logged as for
  a runtime error, and the other workers' teardowns still run; the program's exit status is the one the
  stop gives.
- **A teardown that publishes** to held streams or conversations: they are already closed at that point;
  the publish reaches nobody, as a publish to an empty topic does.
- **A message function that, during the stop's end call, sends to or publishes to other
  conversations**: those are closing too; what is sent may not arrive, and no error is raised beyond
  what spec 071 returns for an id no longer held.
- **A stop before any worker finished its setup**: workers whose setup has not finished are ended
  without teardown, as a worker whose setup failed.
- **`--drain 0`**: nothing is drained or waited for; teardowns, end calls and the background function
  get no time and are all cut off and logged.
- **A short `--drain`** (say 3 s): the cleanup share is a third of it (1 s), requests get the other 2 s.
- **A worker busy with a request when the drain's limit passes** is ended and its request answered 503
  as today (spec 055); it runs no teardown.
- **The program exits from a handler or fails outside one** (spec 028: the program ends): no teardown
  runs; that is not a stop.
- **Held conversations whose end calls take long** (a slow database): they share the workers with
  nothing else at that point, since requests are no longer taken; the limit bounds them as a whole.
- **A teardown given together with `vo run --workers 1`**: one teardown, as with any worker count.

## Requirements *(mandatory)*

### Functional Requirements

**Teardown**

- **FR-001**: Every serve form that runs a `setup` per worker (the `serve_workers` family, its
  `_bytes` and `_background` forms, `web.serve_app` and its forms, `websocket.serve_held` and its forms,
  `web.serve_app_held` and its forms) MUST accept an optional teardown that takes that worker's setup
  result, with the effects the program declares for it. Giving none MUST behave exactly as today,
  timing included: no end calls at the stop, no grace time for the background function, no cleanup
  share of the limit (FR-006, FR-008, FR-010 apply only to a server given a teardown).
- **FR-002**: A teardown MUST be given the same way in every one of those forms, without a second copy
  of each serve function for it.
- **FR-003**: At a stop by SIGTERM or SIGINT, each worker whose setup succeeded and that was not ended
  by the drain's limit MUST run the teardown exactly once, after its last request or message, before it
  exits. A worker that crashed, was killed, was cut off by the drain, or whose setup failed or had not
  finished MUST NOT run it. The background process, which runs its own setup, MUST run the teardown with
  that result when its function's run ended and the process ends in order (at the stop, or before it is
  started again); not when it is ended at a limit (plan R2).
- **FR-004**: A teardown that returns an error value, stops with a runtime error, exceeds its time or
  ends its process MUST be logged (record `teardown_failed`, with the worker's number and the error),
  MUST NOT stop the other workers' teardowns, and MUST NOT change the serve call's result.
- **FR-005**: The serve call MUST return only after every teardown ended, was cut off or failed.

**Held conversations at the stop**

- **FR-006**: At the stop of a server given a teardown, every held conversation MUST be sent the close
  (1001) as today, and the message function MUST receive exactly one end call for each conversation not
  already ended, with a new end reason `stopping` (a new case of spec 071's `Ending`), before any
  worker's teardown starts. Messages waiting to be handled are dropped. Held event streams (spec 070)
  end as today. A `match` on `Ending` written for 0.14.0 that lists every case MUST get a diagnostic
  naming the missing case and the fix.
- **FR-007**: End calls MUST be made by the workers, as other deliveries, one at a time per
  conversation; an end call not made within the stop's limit MUST be counted as cut off.

**Background function at the stop**

- **FR-008**: A call MUST tell any code whether the server is stopping: yes from the first stop signal
  on, in every process of the server; no outside a stopping server, in tests unless the test says
  otherwise, and in programs that serve nothing. At the stop of a server given a teardown, a sleep the
  background function is in MUST end early. The background function MUST NOT be started again after the
  stop began.
- **FR-009**: A server given a teardown MUST wait for the background function to return within the
  cleanup share (FR-010), then end it as today; its end MUST be logged as `returned`, `failed` or
  `ended`. Without a teardown it is ended at once, as today.

**Limits and the record**

- **FR-010**: `--drain SECONDS` (spec 055) MUST bound the whole stop of a server given a teardown:
  draining requests, end calls, the background function and teardowns together never take longer, so a
  stop within the platform's grace period stays within it whatever the program does. The last part of
  the limit, the cleanup share (a third of it, at most 10 s), is kept for the end calls, the background
  function and the teardowns; requests are drained in the rest, and those still running when the share
  begins are cut off (503) as at today's limit. Cleanup that ends early leaves the rest unused, never
  given back to requests already cut off. Without a teardown the limit means what it means today. A
  second signal MUST still end the process at once.
- **FR-011**: The `stopped` record MUST add, for each step that applied, its counts (teardowns run,
  failed, cut off; ends delivered, cut off; how the background function ended) and the milliseconds it
  took; it MUST be `warn` when anything failed or was cut off. A server to which no step applies MUST
  write the record exactly as today.

**Single-process server, tests, recording**

- **FR-012**: The feature MUST work with any worker count from 1 with the same results. Plain
  `http.serve` (no setup) is unchanged.
- **FR-013**: A teardown MUST be callable by a test like any function; a test MUST be able to make a
  message function receive the stop's end of a scripted conversation (spec 071's test registry) and to
  run code with "the server is stopping" answered yes.
- **FR-014**: `vo run --record` and `vo replay` MUST cover the stop: the end calls made, each teardown
  and what it read, and how the background function ended; a replay MUST run the teardowns and end calls
  and give the run's output and exit status with no network.

**General**

- **FR-015**: Every exported item MUST have a doc comment with examples that run. The guide's page on
  operating a service MUST show a teardown, a background function that returns when told, and a message
  function that handles the stop's end; the reference stays within its token budget.
- **FR-016**: The feature MUST work on x86-64, ARM64 and RISC-V; existing servers, tests and recordings
  MUST pass unchanged.

### Key Entities

- **Teardown**: a function of the program, given to the serve call with the setup, run once per worker
  at the stop with that worker's setup result.
- **The stop**: what happens between the first SIGTERM or SIGINT and the serve call's return: stop
  accepting, drain requests, end held conversations (with end calls), tell and wait for the background
  function, run teardowns, write the `stopped` record.
- **The stop's limit**: the time the operator allows the whole stop (spec 055's `--drain`); for a
  server given a teardown, its last third (at most 10 s) is the cleanup share.
- **Stop notice**: what tells the background function, and any code that asks, that the stop began.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A server with 8 workers and a teardown that appends one line per worker to a file: after
  100 stops under load, every stop's file has exactly 8 lines, each written after that worker's last
  answered request.
- **SC-002**: A server holding 2,000 conversations, whose message function updates one database row per
  end call, stops within 5 seconds on the development machine with every row updated and none cut off.
- **SC-003**: In a server with a teardown, a background function sleeping 60 s returns within 100 ms of
  the stop signal when written to check the notice; one that ignores it holds the stop no longer than
  the cleanup share.
- **SC-004**: With a teardown that never returns, the stop still ends within `--drain` plus 1 second,
  and the record names the worker cut off.
- **SC-005**: A program without a teardown (every server program in `tests/` and `examples/` today)
  stops with the same output, the same `stopped` record and within 50 ms of the same time as before.
- **SC-006**: 50 recordings of servers stopped with teardowns, held conversations and a background
  function replay to the output and exit status of their run with the network off.
- **SC-007**: `examples/match-lobby` cleans up at the stop: after a stop with 100 players in matches,
  its database has no one waiting and no match open, and every match that was being played is recorded
  as interrupted.
- **SC-008**: Every doc example passes; the full suite passes on x86-64 and the feature's cases on ARM64
  and RISC-V.

## Assumptions

Decided with the user on 2026-12-06: the stop's end is a new `Ending.stopping` (Q1); all of the stop's
cleanup is turned on by giving a teardown, so servers without one stop exactly as today (Q2); `--drain`
bounds the whole stop, with a cleanup share of a third, at most 10 s (Q3).

- **No normal retirement of workers exists today**: a worker is replaced only after it crashed or was
  killed, which runs no teardown. If a later spec retires workers on purpose (a memory or request
  limit), it runs the teardown then.
- **The teardown runs in the worker's own process**, with the worker's setup result; there is no
  teardown in the main process, where the code after the serve call already runs.
- **End calls before teardowns**: conversations end first, so a message function can still use what
  the setup opened (the database), and the teardown then closes it.
- **The background function and the end calls run at the same time**: they use different processes;
  the teardowns start when both are done or their share passed.
- **The clients of held conversations are told 1001 at once**, before the end calls, as today: a client
  reconnecting to another instance does not wait for this one's cleanup.
- **Fixed parts**: what ends a sleep early is the stop notice only; long waits other than sleep (an HTTP
  call to another service) end by their own time limits, as today.
- **Names are chosen in the plan**: the teardown's place in the serve calls, the stop notice's function,
  the record fields.
- Out of scope: hooks for runtime errors in `main`, `exit`, `--timeout`, a second signal or a crash;
  signals other than SIGTERM and SIGINT (SIGHUP to reload is a different feature); plain `http.serve`;
  teardowns for tasks (`concurrent_map`) and `workers.spawn` workers; a teardown per route or per
  request.
