---

description: "Task list for vo-lang spec 069: A service waits for a Postgres notification"
---

# Tasks: A service waits for a Postgres notification

**Input**: Design documents from `specs/069-postgres-notifications/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R10), data-model.md,
contracts/postgres-client.md, quickstart.md

**Tests**: REQUIRED (constitution IV). Each phase's cases land first and fail before its code.

**Organization**:
- All code and test paths are in `~/dev/priv/vo-postgres` (written below as `vo-postgres/`). Only the
  last task touches volang.
- Setup: the two test groups and the peer's script hook, empty.
- Foundational: the record, the `Database` field and a `wait_notification` that answers "not built
  yet", so every later test compiles and fails for the right reason.
- US1 (P1) hear a notification, US2 (P1) the time limit, US3 (P2) nothing lost, US4 (P2) what else
  the server sends. US1 and US2 together are the usable feature.
- Polish: the example, README, the whole test script, results.

## Format: `[ID] [P?] [Story] Description`

## Conventions

- **Signatures and `err` texts**: contracts/postgres-client.md is the authority; copy the texts from
  its table. Decisions: research.md. States: data-model.md.
- **Limits, verbatim**: the time limit "1 to 600,000" ms; kept notifications "`len(waiting) <= 1000`
  while the connection is open"; "`closed and len(waiting) > 1000`: the connection was closed because
  they were not read"; a payload "at most 7,999 bytes (the server's limit)".
- **Message kinds**: 65 notification, 78 notice, 83 setting change, 69 failure (research R4).
- **Running tests**: `VO=$HOME/dev/priv/volang/bin/vo python3 tests/postgres.py --group NAME` in
  `vo-postgres`; add `--server` (and the README's Docker PostgreSQL on 127.0.0.1:54329) for `listen`.
  One group at a time; the whole script once, in T017.
- **Every exported item** needs a doc comment with an example that holds (`docs` group), and a name
  that `std.sqlite` lacks goes on the `parity` group's allow list.
- **Shortcuts** named in plan.md's Complexity Tracking get a `ponytail:` comment in the code.
- No commit, tag or push unless the user asks.

## Phase 1: Setup

- [X] T001 Add the groups to `vo-postgres/tests/postgres.py`: `group_notify(d)` in `GROUPS` and `group_listen(d)` in `SERVER_GROUPS`, each with one placeholder `case` that fails ("not written"); add `listen` to the "skip ... need a PostgreSQL server" message. Run `--group notify`: 1 failure.
- [X] T002 [P] In `vo-postgres/tests/postgres_server.py`, add a hook `after_answer(c, a, count)` called after each statement's answer (count = statements answered so far on the connection) and a hook `in_answer(a, count)` whose bytes are sent before the answer's ReadyForQuery; both do nothing for existing scripts. Add a helper `notification(channel, payload, pid=1)` building message `A` (int32 pid, channel, zero byte, payload, zero byte). List the eight new script names of research R8 in the docstring. Run `python3 tests/postgres.py --group failures`: still passes.

## Phase 2: Foundational

- [X] T003 In `vo-postgres/src/client.vo`: add `export record Notification { channel: str; payload: str; }` with doc comment and example; add field `waiting: list[Notification]` to `Database` (doc: "Notifications that came with a statement's answer and were not yet returned, oldest first."); set `waiting: new list[Notification]` in `connect`; add it to every `new Database { ... }` in the file's doc examples; add `export fn wait_notification[E: effects](db: Database[uses E], ms: int) -> result[option[Notification]] uses E` returning `err("error: not built yet")`, with doc comment and an example on a closed connection (`== err("connection: closed")`, which fails until T007).
- [X] T004 [P] In `vo-postgres/tests/notes-api/api.vo` add `waiting: new list[client.Notification]` to the stand-in `Database` (line 192).
- [X] T005 In `vo-postgres/tests/postgres.py`: add `Notification` and `wait_notification` to `ITEMS` and to the `parity` group's allow list of names `std.sqlite` lacks; update any `new Database {` in test templates. Run `--group parity` and `--group unit`: pass. `--group docs`: fails only on the `wait_notification` example.

## Phase 3: User Story 1 - Hear a notification (P1)

**Goal**: a connection that ran `listen` gets what another connection notifies.

**Independent Test**: `--server --group listen`: two connections, the first listens and waits, the
second notifies, the first's wait returns channel and payload.

- [X] T006 [US1] Tests first. In `vo-postgres/tests/postgres_server.py` add script `notify-idle`: after the first statement's answer send a notice (`N`), a setting change (`S`, `TimeZone`/`UTC`) and notifications (`a`, `1`), (`b`, ``) . In `tests/postgres.py` `group_notify`: a program that runs one statement, waits twice (5,000 ms) and prints each as `CHANNEL|PAYLOAD`: expect `a|1`, `b|`. In `group_listen` (real server; one program, two connections `a` and `b`): (1) `a` runs `listen replies`, `b` runs `select pg_notify('replies', '42')`, `a` waits: `replies|42`; (2) `a` listens on two channels, `b` notifies each, two waits in the order sent; (3) `b` sends 10,000 numbered notifications in batches of 500 (one statement each, `select pg_notify('replies', g::text) from generate_series(?, ?) g`), `a` waiting after each batch: all 10,000 in order, none twice; (4) a 7,999-byte payload of `å` and ASCII arrives equal; (5) a connection that listens to nothing waits 200 ms: prints `none`; (6) a connection that notifies a channel it listens on receives it. Run both groups: every new case fails with "not built yet".
- [X] T007 [US1] `vo-postgres/src/wire.vo`: `export record Notified { channel: str; payload: str; }` and `export fn notification(body: bytes) -> result[Notified]` (skip the 4-byte process number; channel and payload with `text_end`/`text_at`; a short body or bad UTF-8 is `err("protocol: a malformed notification")`), with a `test` for a good body, an empty payload and a cut body. `vo-postgres/src/link.vo`: split `receive` into the head read and `fn body_of(c, head, ms)`; add `export fn receive_idle[E: effects](c: tcp.Conn[uses E], ms: int, body_ms: int) -> result[option[Message]] uses E`: head by `tcp.read_exact(c, 5, ms)`, `timed_out` → `ok(none)`, other errors through `failed`; body by `body_of(c, head, body_ms)`. `vo-postgres/src/client.vo` `wait_notification`, checks in the order of research R6 (closed; then read): loop on `link.receive_idle(db.conn, ms, db.statement_ms)`: `none` → `ok(none)`; kind 65 → `ok(some(...))`; 78 or 83 → again (`# ponytail:` the limit starts again, research R4); for now any other kind and any `err` → `shut(db)` and the `err` (`protocol: an unexpected message while waiting for a notification` for a kind). Run `--group notify`, `--server --group listen`, `--group docs`, `--group unit`: pass.

**Checkpoint**: the feature works on a connection used only for listening.

## Phase 4: User Story 2 - Wait without hanging (P1)

**Goal**: a wait ends at its limit with `none` and the connection stays usable; a broken message
never leaves a connection that misreads.

**Independent Test**: `--group notify` (slow head, stalled body, range) and `--server --group listen`
(200 ms waits).

- [X] T008 [US2] Tests first. Peer scripts in `vo-postgres/tests/postgres_server.py`: `notify-slow-head` (after the first answer: 3 bytes of a notification, sleep 400 ms, the rest) and `notify-stalls-body` (head and half the body, then nothing). `group_notify` cases: slow head: wait 200 ms prints `none`, wait 2,000 ms prints the whole notification, then a statement works; stalled body with `statement_ms` 300: the wait is `timeout: the server did not answer within the time limit` and the next call is `connection: closed`; `ms` of 0, -1 and 600001 are each `error: the time limit must be 1 to 600000 milliseconds` and a statement after them works; SC-005: with `--capture`, the capture file's length is the same before and after ten 50 ms waits that print `none`. `group_listen` cases: a 200 ms wait on a quiet listening connection returns `none` after 200 ms within 50 ms (measured in the program with `std.time`), 1,000 times in a row (allow the suite's `SLOW` factor on the 50 ms), then a notification is received and a statement works. Run: the range cases and the stalled-body text fail.
- [X] T009 [US2] `vo-postgres/src/client.vo` `wait_notification`: add the range check (after closed and the transaction check's place, research R6 step 3). Confirm in `vo-postgres/src/link.vo` that a body timeout comes back as `timeout:` and the caller shuts the connection. Run `--group notify` and `--server --group listen`: pass.

**Checkpoint**: US1 and US2 together are what the stream loop needs.

## Phase 5: User Story 3 - Nothing is lost quietly (P2)

**Goal**: notifications that come with a statement's answer are kept, bounded, and a transaction
cannot wait.

**Independent Test**: `--group notify` (in-answer, flood) and `--server --group listen` (notify, run
a statement, then wait; wait inside `transaction`).

- [X] T010 [US3] Tests first. Peer scripts in `vo-postgres/tests/postgres_server.py`: `notify-in-answer` (three notifications `c|1`, `c|2`, `c|3` before each answer's ReadyForQuery) and `notify-flood` (1,001 notifications in the first answer; 1,000 with `--seed 1000`, to test the bound from both sides). `group_notify` cases: in-answer: one statement, then three waits of 50 ms return the three in order and a fourth prints `none`; two statements then six waits: in order; flood: the statement returns its row, then `wait_notification` and `exec` are both `connection: closed: more than 1000 notifications were not read (call wait_notification)`; with exactly 1,000: the statement works, 1,000 waits return them in order, the connection is still open. `group_listen` cases: `b` notifies, `a` runs `select 1`, then `a` waits 50 ms: the notification; SC-003: 1,000 sent while `a` runs statements are all received after; inside `client.transaction(a, ...)` a wait is `error: a transaction cannot wait for notifications: the server sends none until it ends` and the transaction returns that `err` (rolled back; a statement after it works). Run: the new cases fail.
- [X] T011 [US3] `vo-postgres/src/exchange.vo`: add `notified: list[wire.Notified]` to `Answer` (doc and example updated; `round_trip` sets `new list[wire.Notified]`); in `take`, kind 65 pushes `try wire.notification(m.body)` instead of being skipped. `vo-postgres/src/client.vo`: in `run`, after `round_trip` returns `ok(o)` (before looking at `o.problem`), push each of `o.notified` to `db.waiting`; when `len(db.waiting) > 1000`, `shut(db)` and still return the statement's result. At the top of `run` and of `wait_notification`, a closed connection with `len(db.waiting) > 1000` answers the "not read" text (one helper `fn closed_text(db)`). In `wait_notification`: the transaction check (research R6 step 2), then when `waiting` is not empty return its first and remove it (`# ponytail:` shifts the list, 1,000 at most). Run `--group notify`, `--server --group listen`, `--group unit`, `--group replay`, `--group fuzz`: pass.

## Phase 6: User Story 4 - The server speaks while the service waits (P2)

**Goal**: a close, a failure or a stray message during a wait ends it at once with the right `err`.

**Independent Test**: `--group notify` with the three idle scripts.

- [X] T012 [US4] Tests first. Peer scripts in `vo-postgres/tests/postgres_server.py`: `closes-idle` (closes 100 ms after the first answer), `error-idle` (100 ms after the first answer sends ErrorResponse `57P01` "terminating connection due to administrator command", then closes), `row-idle` (100 ms after the first answer sends a DataRow). `group_notify` cases, each waiting with a limit of 10,000 ms and required to return in under 2 s: closes-idle → an `err` starting `connection:`; error-idle → an `err` that contains the server's message and starts with one of the package's kinds; row-idle → `protocol: an unexpected message while waiting for a notification`; after each, the next call is `connection: closed`; a wait after `client.close(db)` is `connection: closed`. `group_listen` case (SC-006 stand-in): `b` runs `select pg_terminate_backend(?)` with `a`'s process (`a` reads it first with `select pg_backend_pid()`): `a`'s wait returns an `err` within 1 s. Run: error-idle fails (its text is the generic protocol one).
- [X] T013 [US4] `vo-postgres/src/client.vo` `wait_notification`: kind 69 → `shut(db)` and `err(wire.failure_text(try wire.failure(m.body), 0))`. Run `--group notify` and `--server --group listen`: pass.

## Phase 7: Polish

- [X] T014 [P] Write `vo-postgres/tests/notify-stream/main.vo` (with `vo.effects` and the package pinned as `tests/notes-api` does it): `GET /events` and `POST /notes` as in research R9 and the contract's loop; the database from `VO_PG_TEST`-style settings as `notes-api` reads them; port 18433. At most 30 lines for the two handlers and the loop (SC-001); say so in results if more.
- [X] T015 `vo-postgres/tests/postgres.py`: in `group_notify`, `vo check` of `tests/notify-stream/main.vo` in a project with the package pinned; in `group_listen`, run it, hold `GET /events` open (Python `http.client`), `POST /notes` with `hello`, and require `data: hello` on the stream within 1 s (SC-001, SC-002 end to end); stop the service by its PID.
- [X] T016 [P] `vo-postgres/README.md`: a "Notifications" section: listening and notifying are statements; the loop from `tests/notify-stream/main.vo`; the limits of FR-014 (one connection and one worker per open stream; `max_open` at most 63, under the worker count and under `max_connections`; the server stores nothing for a connection that was not listening: load the state on connect; notifications arrive at the sender's commit); the 1,000 bound. In the tests section: the `notify` and `listen` groups. In "Releases": 0.3.0 with the two new items and the line "a program that builds a `Database` with `new` adds `waiting: new list[Notification]`".
- [X] T017 Run the whole script once: `VO=... VOLANG=$HOME/dev/priv/volang python3 tests/postgres.py --server` in `vo-postgres`. Every group passes; `git diff --stat -- tests/notes-api` shows the one line (SC-007).
- [X] T018 Write `specs/069-postgres-notifications/results.md` in volang (each success criterion: measured or not, with the number; deviations from plan and contract, with the example's real line count and the final `err` texts), set the spec's status to Implemented, and correct `contracts/postgres-client.md` where the built code differs.

## Dependencies

- T001, T002 → everything. T003 → T004, T005 → the stories.
- US1 (T006, T007) → US2, US3, US4 (all extend `wait_notification`; same file, so in order).
- US2, US3, US4 are independent of each other in behavior; done in that order because they edit the
  same function.
- T014 needs US1 and US2; T015 needs T014; T017 needs everything; T018 last.

## Parallel Opportunities

- T002 with T001 (different files). T004 with T005 after T003.
- T014 and T016 with each other once US2 is done.
- Within a story the test task and the code task are sequential by design (test first).

## Implementation Strategy

MVP: Setup, Foundational, US1 and US2 (T001–T009): a dedicated listening connection with a time limit,
which is what kvittra's stream needs. US3 and US4 make it safe to misuse and to operate; the release
is cut only after T017.
