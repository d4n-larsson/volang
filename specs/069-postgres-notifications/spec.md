# Feature Specification: A service waits for a Postgres notification

**Feature Branch**: `069-postgres-notifications`

**Created**: 2026-11-29

**Status**: Implemented

**Input**: User description: "Postgres notifications for the vo-postgres package (~/dev/priv/vo-postgres,
version 0.3.0): a service can wait for a NOTIFY on a connection, so it can push changes to browsers over
std.sse without polling. Today sending already works (exec of `listen CHANNEL`, `select pg_notify(?, ?)`
are ordinary statements) but the client has no way to receive: nothing waits on an idle connection, and a
NotificationResponse (message kind 65) that arrives inside a statement's answer is accepted and dropped in
exchange.take. Add to postgres.client: record Notification { channel: str; payload: str; } and
wait_notification(db, ms) -> result[option[Notification]], none on timeout so an SSE loop can send
keep_alive and wait again; a timeout must leave the connection usable (no half-read message).
Notifications that arrive during a statement on the same connection must not be lost silently: either
kept and returned by the next wait_notification, or the limit documented. Listening inside transaction()
is refused or documented. Limits to state: one Postgres connection and one worker per open event stream
(max_open under the worker count and under max_connections); no shared listener fanning out to many
streams; no connection pool. Out of scope: any change to the vo toolchain or std, reconnect/resubscribe on
a lost connection (the caller's loop does it), COPY, replication. Tests run against a real Postgres as the
package's existing tests do. Motivating app: kvittra (~/dev/priv/kvittra) wants SSE notifications; the
feedback was "postgres client lacks LISTEN/NOTIFY". Spec 049 (postgres package) listed LISTEN/NOTIFY as
out of scope."

Background: kvittra wants to tell a signed-in browser "you have a new reply" when it happens. The browser
side exists (`std.sse` answers a request with an event stream), and so does the database side (Postgres
tells every connection that listens on a channel when another connection notifies it). The piece between
them is missing in the `postgres` package:

- **Saying it works.** `listen replies` and `select pg_notify(?, ?)` are ordinary statements; `exec` and
  `query` run them today.
- **Hearing it does not.** The package reads from the server only while it waits for a statement's
  answer. No function waits on a connection that has nothing to answer, so a notification sits unread
  until the next statement, and then it is thrown away: the package accepts it among the answer's
  messages and keeps nothing of it.

Without it, the service polls: a query per open stream every few seconds, late by that interval and
paid for whether anything happened or not.

Where the work lands: the `postgres` package (its own repository, `vo-postgres`), released as 0.3.0. The
vo toolchain and its standard library do not change; this spec is kept here beside spec 049, which made
the package and left `LISTEN`/`NOTIFY` out.

What this spec must keep:
- **Every existing program that uses the package** behaves as before, and compiles unchanged (but see
  FR-013 for one that builds a `Database` by hand).
- **The package's failure rule**: every failure is an `err` whose first word says its kind; a connection
  is never left in a state where a later call misreads the server.
- **Principle V**: the smallest surface that covers the need.

## User Scenarios & Testing *(mandatory)*

The users: AI coding agents writing a vo service on Postgres that pushes events to its clients, the
people who review that service, and the people who operate it.

### User Story 1 - Hear a notification (Priority: P1)

An agent writing kvittra's "new reply" stream opens a connection for the stream, runs `listen replies`
on it, and then waits. When another connection of the service inserts a reply and notifies the channel,
the wait returns the channel's name and the text that was sent, and the agent sends it on as an event.

**Why this priority**: it is the whole missing piece; with it alone the feature is usable.

**Independent Test**: two connections to a real server; the first listens and waits, the second
notifies; the first's wait returns the channel and the payload.

**Acceptance Scenarios**:

1. **Given** a connection that ran `listen replies`, **When** another connection runs
   `select pg_notify('replies', '42')` and the first then waits, **Then** the wait returns a
   notification with channel `replies` and payload `42`.
2. **Given** a connection that listens on two channels, **When** each is notified once, **Then** two
   waits return the two notifications in the order the server sent them, each with its own channel.
3. **Given** 10,000 notifications sent to a channel while a connection waits in a loop, **When** the
   loop has run, **Then** it received all 10,000, in order, each once.
4. **Given** a payload of 7,999 bytes of text with characters outside ASCII (the server's limit),
   **When** it is received, **Then** the payload equals what was sent.
5. **Given** a connection that listens to nothing, **When** it waits, **Then** the wait ends with
   "nothing arrived" at its time limit; it is not an error to wait without listening.

---

### User Story 2 - Wait without hanging, and keep the stream alive (Priority: P1)

The agent's stream loop must also notice that the browser went away and keep proxies from closing a
quiet stream. So it waits for at most 20 seconds; when nothing arrived it sends a keep-alive (which
fails when the browser is gone) and waits again, on the same connection.

**Why this priority**: a wait with no limit holds a worker and a database connection for a browser that
left hours ago; a limit that breaks the connection makes every quiet stream reconnect.

**Independent Test**: wait 200 ms on a quiet listening connection, see "nothing arrived" after about
200 ms, then notify and wait again on the same connection and receive it; run a statement on it after.

**Acceptance Scenarios**:

1. **Given** a listening connection and no notification, **When** the agent waits with a limit of
   200 ms, **Then** the wait returns "nothing arrived" (not an `err`) after 200 ms, within 50 ms.
2. **Given** that wait returned "nothing arrived", **When** a notification is then sent and the agent
   waits again on the same connection, **Then** it is received; a statement run on the connection
   afterwards also works.
3. **Given** a notification of which the server has sent only a part when the time limit passes,
   **When** the wait ends, **Then** either the next wait returns the whole notification, or the
   connection is closed and the wait is a `timeout:` `err`: never a later call that reads the rest as
   something else.
4. **Given** a time limit outside 1 to 600,000 ms, **When** the agent waits, **Then** it is an `err`
   that names the range, and nothing was read.

---

### User Story 3 - Nothing is lost quietly (Priority: P2)

A reviewer reads a service that, on its listening connection, also runs a query now and then (to load
the reply a notification names). They need to know that a notification the server sent while that query
was answered is not gone.

**Why this priority**: the dedicated listening connection of Story 1 works without it; but a silent
loss is the kind of fault found in production a month later, and today's behavior is exactly that.

**Independent Test**: on a listening connection, have a second connection notify, then run a statement
on the first (the notification arrives with its answer), then wait: the notification is returned.

**Acceptance Scenarios**:

1. **Given** a listening connection and three notifications that arrive while it runs statements,
   **When** it then waits three times, **Then** it gets the three, in order, at once (without waiting
   for the server), before any that arrive later.
2. **Given** a connection that listens and runs statements but never waits, **When** more notifications
   have arrived than the package keeps (a fixed, documented number), **Then** the connection is closed
   and the next call on it is a `connection:` `err` that says notifications were not read: the same
   path the service already has for a lost connection (connect again, listen again, load the state).
3. **Given** a function running inside `transaction`, **When** it waits for a notification on that
   connection, **Then** it is an `err` that says a transaction cannot wait for notifications (the
   server delivers none until the transaction ends), and the transaction's own outcome is as for any
   other `err` of its function.

---

### User Story 4 - The server speaks while the service waits (Priority: P2)

An operator restarts the database, or its administrator ends the connection, while forty streams wait.
Each wait must end promptly with an `err` the service can act on, and other things the server may send
to an idle connection must not confuse the wait.

**Why this priority**: a wait is the first place where the package reads without having asked for
something; what arrives there is not only notifications.

**Independent Test**: with the scripted peer of the package's tests, send a notice, a parameter change,
then a notification: the wait returns the notification. Close the peer during a wait: `connection:`.

**Acceptance Scenarios**:

1. **Given** a wait in progress, **When** the server closes the connection, **Then** the wait returns a
   `connection:` `err` at once (not at its time limit) and every later call on the connection is the
   package's usual "closed" `err`.
2. **Given** a wait in progress, **When** the server sends a failure (as for an administrator's
   shutdown), **Then** the wait returns an `err` with the server's message, and the connection is
   closed.
3. **Given** a wait in progress, **When** the server sends a notice or a changed setting, **Then** the
   wait goes on within its time limit and returns what comes after.
4. **Given** a wait in progress, **When** the server sends a message that belongs to a statement's
   answer, **Then** the wait returns a `protocol:` `err` and the connection is closed.
5. **Given** a connection closed by `close`, **When** the agent waits on it, **Then** the usual
   "closed" `err`, at once.

---

### Edge Cases

- A connection notifies a channel it listens on itself: it receives its own notification, as the
  server sends it. The package does not filter.
- A notification sent inside a transaction of the sender arrives only when that transaction commits,
  and never when it rolls back: the server's rule, stated in the documentation because it is the
  reason to notify from inside the transaction that made the change.
- The server folds equal notifications (same channel and payload) of one transaction into one: the
  server's rule, not the package's.
- An empty payload is a notification with payload `""`.
- A channel name with capital letters or spaces, listened to with a quoted name, is returned exactly
  as the server sends it.
- A wait on a connection where a statement failed inside an open transaction: covered by "inside
  `transaction`" above; outside a transaction no such state exists.
- A wait that is interrupted by a worker's own time limit (the server stops a handler that runs too
  long): the connection ends with the worker's request, as any other connection opened in a handler.
- `concurrent_map` over one listening connection: not supported, as for every other call of the
  package on one connection.

## Requirements *(mandatory)*

### Functional Requirements

**Waiting**

- **FR-001**: The package MUST have a function that waits on an open connection, for at most a given
  time, for the next notification, and answers either the notification or that none arrived.
- **FR-002**: A notification MUST carry the channel's name and the payload text, both exactly as the
  server sent them.
- **FR-003**: Notifications MUST be returned in the order the server sent them, each exactly once.
- **FR-004**: "None arrived within the time" MUST be a normal result, distinct from every `err`, and
  MUST leave the connection usable for further waits and for statements.
- **FR-005**: The time limit MUST be 1 to 600,000 ms; a value outside it MUST be an `err` before
  anything is read.
- **FR-006**: The function MUST need no effect beyond the connection's own (as `exec` and `query`).

**Not losing them**

- **FR-007**: A notification that arrives while a statement is answered on the same connection MUST be
  kept and returned by later waits, before notifications read later, without waiting on the server.
- **FR-008**: The number kept MUST have a fixed, documented bound of at least 1,000. When one more
  arrives, the connection MUST be closed, and the next call on it MUST be a `connection:` `err` that
  says unread notifications were the reason.
- **FR-009**: A wait inside `transaction` on the transaction's connection MUST be an `err` that says
  so, with nothing read.

**What else arrives**

- **FR-010**: During a wait, notices and setting changes from the server MUST be skipped; a failure
  from the server MUST end the wait with an `err` carrying its message and close the connection; a
  closed connection MUST end the wait at once with a `connection:` `err`; any other message MUST be a
  `protocol:` `err` and close the connection.
- **FR-011**: When the time limit passes while a message is partly read, the package MUST either keep
  what was read for the next call or close the connection and return a `timeout:` `err`. No later call
  may interpret the remainder as a new message.
- **FR-012**: Every `err` of the function MUST start with one of the package's existing kinds
  (`timeout`, `connection`, `protocol`, `error`); no new kind is added.

**The rest of the package**

- **FR-013**: `exec`, `query`, `transaction` and the column readers MUST behave as in 0.2.0 for every
  program that does not wait for notifications. A program written for 0.2.0 MUST compile unchanged,
  except one that builds a `Database` value itself (a test stand-in): it adds the one field that holds
  the kept notifications (plan, research R2), and the release notes say so.
- **FR-014**: The package's documentation (`vo doc` and the README) MUST show the stream loop (listen,
  wait, keep-alive on "none", event on a notification, connect again on an `err`) and MUST state the
  limits: one database connection and one worker per open stream, so the stream route's limit on open
  streams stays under the worker count and under the server's connection limit; notifications are not
  stored by the server, so a service that was not listening loads the current state when it connects.
- **FR-015**: The release MUST be version 0.3.0 with a changelog entry in the README's release notes.

### Key Entities

- **Notification**: what one connection told a channel: the channel's name and a payload text of at
  most 7,999 bytes (the server's limit).
- **Listening connection**: a database connection on which `listen` ran; it holds the notifications
  that arrived and were not yet returned (bounded, FR-008).
- **Stream loop**: the service's code for one open event stream: one listening connection, one worker,
  alternating waits and sends until the browser leaves or an `err` ends it.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: An agent that has only the package's `vo doc` and README writes a working event stream
  (a browser receives an event when another request changes the data) in at most 30 lines of its own
  code, with no polling query.
- **SC-002**: On one machine, a notification reaches a waiting service in under 50 ms from the
  statement that sent it (polling every 5 s: 2.5 s on average).
- **SC-003**: 10,000 notifications sent to a waiting connection are all received, in order, none
  twice; and 1,000 sent while the connection runs statements are all received by the waits that
  follow.
- **SC-004**: A wait with a 200 ms limit on a quiet connection returns after 200 ms within 50 ms, 1,000
  times in a row on one connection, and a statement on that connection then works.
- **SC-005**: An idle stream costs the database no statements: over 10 minutes with no notification, a
  listening connection sends the server nothing.
- **SC-006**: When the database is stopped, every waiting stream's wait returns an `err` within
  1 second.
- **SC-007**: Every existing test of the package (the scripted peer groups and the real-server groups)
  passes unchanged, and `tests/notes-api` differs by the one line of FR-013.

## Assumptions

- **Names** (to be fixed in planning): in `postgres.client`, a record `Notification { channel, payload }`
  and `wait_notification(db, ms) -> result[option[Notification]]`. The spec fixes what they do.
- **Listening is a statement.** `exec(db, sql("listen replies"))` starts it and `unlisten` or `close`
  ends it; the package adds no `listen` function. A channel name chosen at run time (one per user) is
  the service's own text, built as any other statement text; the simpler design is one channel with
  the user in the payload.
- **Sending is a statement.** `select pg_notify(?, ?)` with parameters; nothing is added.
- **The sender's process number**, which the server sends with each notification, is not exposed; no
  use in the motivating service needs it. Adding a field later is a compatible change only if
  planning says so; planning decides whether to include it now for that reason.
- **The bound of FR-008** is 1,000 (plan, research R3). At 8 KB a payload that is at most 8 MB held by
  a connection that never waits.
- **Scale**: one connection and one worker per open stream suits a service with tens of open streams
  (kvittra). A service with thousands needs one listener shared by many streams, which needs a way for
  one worker to feed streams held by others: not something vo has today, and not this spec.
- **Tests**: the scripted peer (`tests/postgres_server.py`) for what a real server cannot be made to
  send on demand (partial messages, unexpected messages, a close during a wait), and the real-server
  group (`--server`) for the rest.
- **vo version**: the package's current minimum (0.7.0) is enough; `std.tcp` reads with a time limit
  today.

## Out of Scope

- Any change to the vo toolchain or its standard library.
- Connecting again and listening again after a lost connection: the service's loop does it (the
  documentation shows how).
- A listener shared by several streams, a connection pool, `listen`/`unlisten`/`notify` functions.
- `COPY`, replication, and the other items spec 049 left out.
- Changing kvittra: it adopts 0.3.0 in its own repository.
