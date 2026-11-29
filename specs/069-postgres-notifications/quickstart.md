# Quickstart: checking spec 069

In `~/dev/priv/vo-postgres`. Prerequisites: a vo binary (`VO`, here volang's `bin/vo`), Python 3, and
for steps 2 to 4 a PostgreSQL (the README's `docker run ... -p 127.0.0.1:54329:5432 postgres:17`).
Contract: [postgres-client.md](contracts/postgres-client.md).

## 1. Without a database

```sh
VO=$HOME/dev/priv/volang/bin/vo python3 tests/postgres.py --group notify
VO=$HOME/dev/priv/volang/bin/vo python3 tests/postgres.py
```

Expected: `notify` passes (the scripted peer: notices skipped, a slow head read whole by the next
wait, a stalled body is `timeout:`, notifications in answers kept in order, 1,001 unread close the
connection, close and failure and a stray row during a wait, nothing sent while waiting, the example
compiles). The second line: every group of 0.2.0 still passes.

## 2. With a database

```sh
VO=$HOME/dev/priv/volang/bin/vo VOLANG=$HOME/dev/priv/volang python3 tests/postgres.py --server --group listen
```

Expected: pass: one connection hears what another notifies; two channels in order; 10,000 in order;
a 7,999-byte payload; a 200 ms wait returns `none` after 200 ms within 50 ms, 1,000 times, and a
statement then works; a wait inside `transaction` is refused; delivery under 50 ms.

## 3. By hand

```sh
cd tests/notify-stream && $HOME/dev/priv/volang/bin/vo run main.vo &     # serves on 18433
curl -N localhost:18433/events &
curl -s -X POST -d 'hello' localhost:18433/notes
```

Expected: the first `curl` prints `data: hello` at once; every 20 seconds a comment line (the
keep-alive). `docker stop` on the database: the stream ends within a second.

## 4. Nothing else moved

```sh
VO=$HOME/dev/priv/volang/bin/vo VOLANG=$HOME/dev/priv/volang python3 tests/postgres.py --server
git diff v0.2.0 --stat -- tests/notes-api
```

Expected: all groups pass; `tests/notes-api/api.vo` differs by the one `waiting:` line.
