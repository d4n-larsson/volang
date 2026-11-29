# Implementation Plan: A service waits for a Postgres notification

**Branch**: `069-postgres-notifications` (work on `main` of `vo-postgres`) | **Date**: 2026-11-29 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/069-postgres-notifications/spec.md`

## Summary

One function and one record in `postgres.client`, about 90 lines of vo in four files of the
`vo-postgres` repository, released as 0.3.0. Nothing in volang changes but these documents.

`wait_notification(db, ms)` first hands out notifications that came with earlier statements' answers
(kept on the connection, at most 1,000), then reads: the 5-byte message head with the caller's limit,
where "timed out" is the normal result `none` and loses nothing (`tcp.read_exact` leaves the bytes
that came for the next read, R1), then the body with the connection's own limit. A notification is
returned; a notice or a setting change is skipped; anything else closes the connection with an `err`
of an existing kind (R4).

One correction to the spec came out of the research and is made in it: `Database` gets a field, so a
program that builds a `Database` with `new` adds one line (R2; FR-013 and SC-007 said "unchanged").

| Part | File (in `vo-postgres`) | What |
|---|---|---|
| Wire | `src/wire.vo` | `Notified`, `notification(body)` (about 20 lines) |
| Link | `src/link.vo` | `receive_idle(c, ms, body_ms) -> result[option[Message]]`; `receive` shares its body reader (about 20 lines) |
| Exchange | `src/exchange.vo` | `Answer.notified`; `take` keeps message 65 (about 5 lines) |
| Client | `src/client.vo` | `Notification`, `Database.waiting`, `run` moves answers' notifications over and closes at 1,001, the "not read" text for a closed connection, `wait_notification` (about 45 lines) |
| Example | `tests/notify-stream/main.vo` | the stream service of R9 |
| Tests | `tests/postgres_server.py`, `tests/postgres.py` | eight peer scripts; groups `notify` (peer) and `listen` (real server); two names on the `parity` allow list; `ITEMS` for `docs` |
| Fix-up | `tests/notes-api/api.vo` | `waiting: new list[client.Notification]` in its stand-in `Database` |
| Docs | `README.md` | "Notifications" section with the loop and the limits; release notes 0.3.0 |

## Technical Context

**Language/Version**: vo (the package's minimum, 0.7.0, is enough); Python 3 for the test scripts.

**Primary Dependencies**: `std.tcp` (`read_exact` with a time limit), as today. The example also uses
`std.sse` and `std.web`. No new dependency.

**Storage**: none in the package. The tests use PostgreSQL 17 in Docker as today.

**Testing**: written first and seen to fail: the `notify` group against the scripted peer, the `listen`
group against a real server (`--server`). `python3 tests/postgres.py --group NAME` between edits, the
whole script with `--server` once at the end.

**Target Platform**: wherever vo runs (Linux x86-64, ARM64, RISC-V 64); the package is vo source.

**Project Type**: a vo package (library) in its own repository.

**Performance Goals**: a notification is returned in under 50 ms from the statement that sent it on
one machine (SC-002); a wait sends nothing (SC-005).

**Constraints**: no effect beyond the connection's; no new `err` kind; at most 1,000 unread
notifications (8 MB) per connection; a connection is never left where a later call misreads it.

**Scale/Scope**: one connection and one worker per open stream; at most 63 streams per route
(`std.sse`'s `max_open`). About 90 lines of package code, about 250 of tests.

## Constitution Check

The constitution governs the vo toolchain; this change is in a package written in vo. Checked where a
principle reaches it:

| Principle | Holds? | How |
|---|---|---|
| I. Agent-first | yes | one function with one obvious loop; the README shows it whole |
| II. Machine-readable feedback | yes | every failure is an `err` whose first word is one of the package's existing kinds |
| III. Determinism and defined behavior | yes | every message a wait can meet has a defined result (R4); a time limit never leaves a half-read message (R1) |
| IV. Test-first through the CLI | yes | both groups are written before the code and run `vo run` / `vo test` programs |
| V. Minimal surface | yes | two exported names; no `listen`/`notify` functions, no pool, no sender process; the reference does not change |
| VI. Backend network services | yes | pushing a database change to a client is a backend concern |
| Implementation constraints (freestanding C, vendored code, reference budget) | not touched | no toolchain file changes |

No violations. Re-checked after the design: the one compatibility cost (the `Database` field) is
recorded in the spec and the release notes, not a principle's matter.

## Project Structure

### Documentation (this feature)

```text
specs/069-postgres-notifications/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/postgres-client.md
└── tasks.md             # /speckit-tasks
```

### Source Code (`~/dev/priv/vo-postgres`)

```text
src/
├── wire.vo        # + Notified, notification
├── link.vo        # + receive_idle
├── exchange.vo    # Answer.notified
└── client.vo      # + Notification, wait_notification; Database.waiting
tests/
├── postgres_server.py   # + 8 scripts
├── postgres.py          # + groups notify, listen
├── notify-stream/main.vo  (and its vo.effects, vo.packages as notes-api has)
└── notes-api/api.vo     # one line
README.md
```

**Structure Decision**: the package's existing layout; no new module (the wait belongs with `exec` and
`query` in `client`, its parts with their peers in `wire` and `link`).

## Complexity Tracking

No violations to justify. Deliberate shortcuts, each marked `ponytail:` in the code:

| Shortcut | Ceiling | Upgrade |
|---|---|---|
| A skipped notice restarts the wait's limit (R4) | a server sending notices faster than the limit delays `none` | a deadline, once a wait may use a clock |
| Taking the first of `waiting` shifts the list | 1,000 items at most | an index, if the bound grows |
| One connection per stream | 63 streams a route | a shared listener, when vo can feed streams across workers |
