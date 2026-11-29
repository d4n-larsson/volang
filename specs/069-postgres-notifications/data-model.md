# Data Model: A service waits for a Postgres notification

All in the `postgres` package (`vo-postgres/src/`).

## `client.Notification` (public record, new)

| Field | Type | Meaning |
|---|---|---|
| `channel` | `str` | the channel's name as the server sends it |
| `payload` | `str` | the text that was sent; `""` when none; at most 7,999 bytes (the server's limit) |

## `client.Database[E]` (public record, one field added)

| Field | Type | Meaning |
|---|---|---|
| `conn`, `statement_ms`, `in_transaction`, `failed`, `closed` | as in 0.2.0 | |
| `waiting` | `list[Notification]` | notifications that arrived with a statement's answer and were not yet returned, oldest first |

Rules:
- `len(waiting) <= 1000` while the connection is open.
- `closed and len(waiting) > 1000`: the connection was closed because they were not read (research R3).
- A program that writes `new Database { ... }` adds `waiting: new list[Notification]`.

## `wire.Notified` (package-internal record, new)

`{ channel: str; payload: str; }`: a parsed NotificationResponse; `client` copies it into a
`Notification` (`wire` cannot import `client`).

## `exchange.Answer` (package-internal record, one field added)

`notified: list[wire.Notified]`: the notifications among one answer's messages, in order.

## A listening connection's states

| State | `wait_notification` | `exec` / `query` |
|---|---|---|
| open, `waiting` empty | reads: a notification, `none` at the limit, or an `err` that closes | as in 0.2.0; notifications in the answer go to `waiting` |
| open, `waiting` not empty | returns the first, reads nothing | the same |
| inside `transaction` | `error:` `err`, reads nothing | as in 0.2.0 |
| closed | `connection: closed` | `connection: closed` |
| closed, `waiting` over 1,000 | `connection: closed: more than 1000 notifications were not read (call wait_notification)` | the same text |

Transitions to closed: `close`; any `err` of a wait except the three that read nothing (closed,
transaction, limit); the 1,001st unread notification; everything that closes a connection in 0.2.0.

## What a wait reads (research R4)

| Arrives | Result |
|---|---|
| nothing within the limit, or under 5 bytes | `ok(none)`; the bytes stay for the next call |
| a notification | `ok(some(Notification))` |
| a notice, a setting change | skipped; the wait starts again |
| a failure from the server | `err` with its text; closed |
| a head, then no whole body within `statement_ms` | `timeout:`; closed |
| the connection's end | `connection:`; closed |
| any other message | `protocol:`; closed |
