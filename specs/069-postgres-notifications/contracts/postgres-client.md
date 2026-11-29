# Contract: `postgres.client` 0.3.0, the additions (spec 069)

```text
export record Notification { channel: str; payload: str; }

export fn wait_notification[E: effects](db: Database[uses E], ms: int) -> result[option.Option[Notification]] uses E
```

`Database` gains the field `waiting: list[Notification]` (a program that builds one with `new` adds
`waiting: new list[Notification]`). Everything else is as in 0.2.0.

## `wait_notification`

Waits up to `ms` (1 to 600,000) for the next notification on a connection that ran `listen`.

- `ok(some(n))`: the next notification, in the server's order, each once. Notifications that came with
  the answers of earlier statements on this connection are returned first, without reading.
- `ok(none)`: nothing came within `ms`. The connection is as it was: wait again, or run a statement.
- `err(...)`: see below. After every `err` but the first three, the connection is closed.

Needs only the connection's effect. Sends nothing to the server.

| `err` | When | Connection |
|---|---|---|
| `connection: closed` | the connection is closed | closed |
| `error: a transaction cannot wait for notifications: the server sends none until it ends` | called inside `transaction` on its connection | open |
| `error: the time limit must be 1 to 600000 milliseconds` | `ms` out of range | open |
| `connection: ...` | the server or the network ended the connection | closed |
| the server's failure text (`error: 57P01 terminating connection due to administrator command`) | the server sent a failure, as at a shutdown | closed |
| `timeout: the server did not answer within the time limit` | a message began and did not finish within `statement_ms` | closed |
| `protocol: an unexpected message while waiting for a notification` | anything that is not a notification, a notice or a setting change | closed |
| `connection: closed: more than 1000 notifications were not read (call wait_notification)` | 1,001 notifications came with statements' answers and none was taken; said by every call on the connection | closed |

A notice or a setting change from the server starts the wait again with the full `ms`.

## Statements on a listening connection

`exec` and `query` behave as in 0.2.0. Notifications among an answer's messages are kept (at most
1,000) for `wait_notification`; with the 1,001st the statement still returns its own result and the
connection is closed.

## Listening and notifying

Ordinary statements, unchanged:

```text
try client.exec(db, client.sql("listen notes"), new list[client.Value]);
try client.query(other, client.sql("select pg_notify('notes', ?)"), [client.Value.text("42")]);
```

The server's rules, stated in the documentation: a notification sent in a transaction arrives when it
commits and never when it rolls back; equal notifications of one transaction arrive once; a
connection that listens to a channel also gets its own; the server stores nothing for a connection
that was not listening.

## The stream loop (README and `tests/notify-stream/main.vo`)

As built: `tests/notify-stream/main.vo` in `vo-postgres` (the README shows its `follow`). `send_event`
and `keep_alive` are mapped with `map_err(..., sse.stream_error_text)`; the handlers use plain `net`
and `entropy`, and `main` grants `net("127.0.0.1:54329")`.

Limits to state beside it: one database connection and one worker per open stream; `max_open` (at
most 63 in `std.sse`) under the worker count and under the server's `max_connections`; after an `err`
the browser's `EventSource` connects again and the service sends the current state first.
