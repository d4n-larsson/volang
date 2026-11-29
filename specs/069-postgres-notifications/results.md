# Results: A service waits for a Postgres notification

Built in `~/dev/priv/vo-postgres` (working tree, not committed, not tagged) with volang's `bin/vo` at
d1b11178, on x86-64. Tests against PostgreSQL 17 in a throwaway container on port 54331
(`VO_PG_TEST=127.0.0.1:54331:vo:vo:secret`), stopped afterwards.

## What changed

| File | Change |
|---|---|
| `src/wire.vo` | `Notified`, `notification(body)`, a test |
| `src/link.vo` | `receive_idle`; `receive` shares `body_of` |
| `src/exchange.vo` | `Answer.notified`; `take` keeps message 65 |
| `src/client.vo` | `Notification`, `Database.waiting`, `wait_notification`, `closed_text`; `run` moves an answer's notifications over and closes at 1,001 |
| `tests/postgres_server.py` | hooks `in_answer`, `after_answer`; eight scripts |
| `tests/postgres.py` | groups `notify` (15 cases) and `listen` (6 cases); `run` takes a longer limit |
| `tests/notify-stream/main.vo` | the example service |
| `tests/notes-api/api.vo` | the one `waiting:` line |
| `README.md` | "Notifications", test notes, release note 0.3.0 |

`src/`: 179 lines added, 15 removed (the plan guessed 90; the rest is doc comments, examples and the
unit test).

## Tests run

| Run | Result |
|---|---|
| `postgres.py` (unit, connect, auth, failures, fuzz 300, replay, parity, docs, notify) | 9 groups, 75 cases, 0 failures |
| `--server --group listen` | 6 cases, 0 failures |
| `--server --group query`, `types`, `hostile`, `tx` | 1, 1, 3, 3 cases, 0 failures |
| `vo check` of `tests/notes-api` with the package pinned | 0 errors |
| `--server --group move` | **not run**, see below |

## Success criteria

| | Result |
|---|---|
| SC-001 (a stream in at most 30 lines, no polling) | **partly**: the example works end to end (a held `GET /events` gets `data: hello` after `POST /notes`), with no polling; its two handlers and the loop are 37 formatted lines, not 30 |
| SC-002 (under 50 ms) | met: slowest of 100 notify-then-wait round trips 1 ms |
| SC-003 (10,000 in order; 1,000 kept across statements) | met: `in order: 10000`, `kept: 1000` |
| SC-004 (200 ms waits within 50 ms, 1,000 times, then a statement) | met: at most 1 ms late and 1 ms early (199 ms by the program's millisecond clock); the statement works |
| SC-005 (an idle wait sends nothing) | met: the peer received the same number of bytes with and without ten waits |
| SC-006 (every wait ends within 1 s when the database stops) | **stand-in**: `pg_terminate_backend` on the waiting connection ends its wait with `error: 57P01 ...`; the peer scripts cover a close, a failure and a stray message, each well inside the 10 s limit. Stopping a database under forty streams was not done |
| SC-007 (existing tests unchanged) | met for every group run; `move` not run; `tests/notes-api` differs by one line |

## Not run

- **The `move` group.** `tests/notes-api/api.vo` connects to `127.0.0.1:54329` whatever `VO_PG_TEST` says,
  ends the user's other connections and drops the table `notes`. On this machine that port is the
  container `voledger-pg`, which is not a test database. The README now says so. Its code was checked
  with `vo check` only.
- ARM64 and RISC-V (the package is vo source; nothing in it depends on the platform).
- `fuzz --full` (10,000 seeds).

## Deviations from the plan and contract

- The result type is `result[option.Option[Notification]]` (`std.option`), not `result[option[...]]`.
- A wait can return 1 ms before its limit by the program's clock (millisecond rounding); the test
  allows 5.
- The example's handlers use plain `net`/`entropy` and an annotated route list; the contract's sketch
  did not compile as written (see below).
- `tests/postgres.py`'s `run` gives `vo run` a longer `--timeout` when the case asks for one (the
  1,000 waits take 200 s).
- No `vo.effects` for the example: `tests/notes-api` has none either.

## Found in volang while building this

`E0301` with identical "expected" and "found" texts: in the example, `let routes = [web.on_request(...,
events), web.on_request(..., add)]` (handlers with different effect sets) passed to `new web.App[int,
uses serve, net, entropy] { routes: routes, ... }` reports

```text
error[E0301]: Expected `list[web.Route[int, uses net, serve, entropy]]`, found `list[web.Route[int, uses net, serve, entropy]]`.
```

Annotating `routes` with that type compiles. The two types differ in something the message does not
print. Not fixed in this spec (it changes nothing in the toolchain); fixed after it in `src/types.c`,
with the case `tests/cases/generic/effect_arg_inferred`: an effect argument bound from a function
value's own set now has the form a written one has.

## Left for the user

Commit in `vo-postgres`, tag `v0.3.0`, push; then update kvittra's pin.
