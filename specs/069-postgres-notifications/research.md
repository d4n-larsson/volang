# Research: A service waits for a Postgres notification

Read for this: `vo-postgres/src/{client,exchange,link,wire}.vo` at 0.2.0, `tests/postgres.py`,
`tests/postgres_server.py`, `tests/notes-api/api.vo`, volang's `std/tcp.vo` and `std/sse.vo`, and the
PostgreSQL protocol's message formats (NotificationResponse, NoticeResponse, ParameterStatus,
ErrorResponse).

## R1. A time limit that passes: what is left on the connection

**Decision**: read the 5-byte message head with the caller's limit; "timed out" there is the normal
result `none`. Read the body with the connection's `statement_ms`; a timeout there closes the connection
and is a `timeout:` `err`.

**Rationale**: `tcp.read_exact` documents "on timed_out the bytes that came stay for the next read". So a
head of which 0 to 4 bytes came is read whole by the next call: nothing is lost and nothing is
misread. Once the head is taken, the body's bytes are already on their way (a notification is at most
about 8 KB and the server writes it at once); a body that does not come within `statement_ms` is a
broken connection, which is how every statement treats it today. This picks, per case, the cheaper of
the two outcomes FR-011 allows, and needs no buffer in the package.

**Alternatives considered**: keeping a partly read message in the `Database` (a buffer and a state for
a case that does not happen on a healthy connection); a 1-byte peek (same guarantee as the head read,
more calls).

## R2. Where unread notifications are kept

**Decision**: one new field on `Database`: `waiting: list[Notification]`. `exchange.Answer` gets
`notified: list[wire.Notified]`; `take` fills it for message 65 instead of skipping it; `run` moves
them to `db.waiting` after every answer, also a failed one.

**Rationale**: the connection is the only thing that lives from the statement to the later wait.

**Consequence, corrected in the spec (FR-013, SC-007)**: a program that writes `new Database { ... }`
itself must add `waiting: new list[Notification]`. The package's own doc examples do, and so does
`tests/notes-api/api.vo` (its "no server" stand-in). `vo edit add-field` makes the change. Programs
that only get a `Database` from `connect` compile unchanged. vo has no default field values, and no
other place can hold the list.

**Alternatives considered**: a separate `Listener` value wrapping the connection (statements run with
`exec(db, ...)` would not see it, so FR-007 could not hold); documenting the loss (the spec chose
keeping).

## R3. The bound, and what "closed for unread notifications" looks like

**Decision**: 1,000 kept. When an answer brings the 1,001st, the statement's own result is returned
as it was (it ran; calling it failed would be false), the connection is closed, and the list is left
over the bound. Every later call on a closed connection whose list is over the bound answers
`connection: closed: more than 1000 notifications were not read (call wait_notification)`; otherwise
the usual `connection: closed`.

**Rationale**: 1,000 payloads of 8 KB are 8 MB at most. The over-full list is its own marker: no
second new field. SC-003's 1,000 fit exactly.

**Alternatives considered**: dropping the oldest and reporting once (a new state and a new kind of
result); failing the statement that overflowed (it may have committed).

## R4. What a wait does with each message

| Message | Kind | Action |
|---|---|---|
| NotificationResponse | 65 `A` | parse (R5), return |
| NoticeResponse | 78 `N` | skip, wait again |
| ParameterStatus | 83 `S` | skip, wait again |
| ErrorResponse | 69 `E` | close; `err` with `wire.failure_text` (as a statement's failure) |
| anything else | | close; `protocol: an unexpected message while waiting for a notification` |
| connection closed | | close; `connection: ...` from `link.failed`, at once |

**Decision on the limit after a skipped message**: the wait starts again with the full limit.
`ponytail:` a server that sends notices faster than the limit keeps a wait from returning `none`; a
deadline needs a clock, and a clock is an effect the function must not need (FR-006). Notices on an
idle connection come with a configuration reload or a shutdown, not in streams.

## R5. The notification on the wire

`int32` sender process, then the channel and the payload, each text ended by a zero byte. Parsed with
the existing `wire.read32`, `wire.text_end`, `wire.text_at` into `wire.Notified { channel, payload }`.
A body that is short or not UTF-8 is `protocol:` and closes the connection, as for every other
message.

**Decision**: the sender's process is not exposed. To use it (skipping one's own notifications) a
program would also need its own connection's process number, which the package reads at sign-in and
does not keep. Both or neither; neither is needed by the motivating service.

## R6. Order of the checks in `wait_notification`

1. closed → `connection: closed` (or the R3 text).
2. inside `transaction` → `error: a transaction cannot wait for notifications: the server sends none until it ends`.
3. limit outside 1 to 600,000 → `error: the time limit must be 1 to 600000 milliseconds` (the wording `connect` uses).
4. `waiting` not empty → its first, removed; nothing is read.
5. read (R1, R4).

## R7. Names

`Notification { channel: str; payload: str; }` and `wait_notification` in `postgres.client`, as the
spec assumed. `std.sqlite` has no such items: both go on the allow list of the `parity` test group
(the package's items that SQLite has no counterpart for), beside `Options`.

## R8. Tests

**Decision**: a group `notify` against the scripted peer (runs everywhere, no database) and a group
`listen` against a real server (`--server`).

New peer scripts in `tests/postgres_server.py`:

| Script | After sign-in the peer |
|---|---|
| `notify-idle` | on the first statement answers, then sends a notice, a parameter status and two notifications |
| `notify-slow-head` | sends 3 bytes of a notification, sleeps 400 ms, sends the rest |
| `notify-stalls-body` | sends a head and half a body, then nothing |
| `notify-in-answer` | puts three notifications among each answer's messages |
| `notify-flood` | puts 1,001 notifications in the first answer |
| `closes-idle` | closes 100 ms after the first answer |
| `error-idle` | sends ErrorResponse `57P01` 100 ms after the first answer, then closes |
| `row-idle` | sends a DataRow 100 ms after the first answer |

`listen` (two connections of one vo program, or two programs): the acceptance scenarios of Stories 1
and 2, the transaction refusal, 10,000 in order, the 7,999-byte payload, 1,000 timeouts of 200 ms on
one connection, delivery time (SC-002), and the example service end to end (a request holds the
stream, a second request notifies, the first receives the event).

SC-005 (an idle wait sends nothing): the peer's `--capture` file has the same length before and after
ten waits that returned `none`.

## R9. The example

`tests/notify-stream/main.vo`: a `std.web` service with `GET /events` (`sse.serve_events`: connect,
`listen notes`, loop of `wait_notification(db, 20000)`; `none` → `sse.keep_alive`, a notification →
`sse.send_event`, an `err` → return) and `POST /notes` (`select pg_notify('notes', ?)`). Compiled by the
`notify` group, run by `listen`. The README shows its loop and states the limits of FR-014;
`max_open` in `std.sse` is at most 63, so 63 database connections is the most one such route holds.

## R10. Release

README release notes gain 0.3.0 (the two items; the `Database` field and the one-line change for
programs that build one by hand). The tag `v0.3.0` and the push are made when the user asks. kvittra's
pin is updated in kvittra.
