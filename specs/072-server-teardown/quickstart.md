# Quickstart: checking teardown at the stop

Prerequisites: `make` built `build/vo`; Python 3 for the test driver. The interface is in
[contracts/teardown.md](contracts/teardown.md).

## 1. Each worker cleans up (story 1)

The program `tests/teardown.py` runs (inside it): `serve_workers` with 3 workers,
`http.with_teardown(setup, teardown)`, a setup that gives each worker its number and a teardown that
appends `bye N` to `out/teardowns.txt`.

```sh
python3 tests/teardown.py --demo     # starts it, prints its port and directory
curl localhost:PORT/x                # a few requests
kill -TERM PID
cat DIR/out/teardowns.txt            # three lines, bye 1 to bye 3 in any order
```

The server's last stderr line is the `stopped` record with `"teardowns":3`.

## 2. The driver (stories 1 to 5, the success criteria)

```sh
python3 tests/teardown.py --quick          # between edits and in make test
python3 tests/teardown.py                  # adds 100 stops under load (SC-001), 2,000 conversations (SC-002), 50 replays (SC-006)
python3 tests/teardown.py --group timing   # SC-003, SC-004, SC-005: stop times with and without a teardown
```

Groups: `workers` (one teardown each, after the last answer; failing, runtime error, `exit`; a crashed
worker; a setup that failed; no teardown → as today), `held` (one `stopping` end per conversation
before the teardowns; none without a teardown; waiting messages dropped; streams as today), `background`
(the sleep ends at the stop; returned / failed / ended; its own teardown; restarts run it too),
`limits` (the windows of `--drain 30`, `--drain 3`, `--drain 0`; a teardown that never returns; a second
signal), `record` (the `stopped` fields and levels, `teardown_failed`), `replay`.

## 3. Golden cases

```sh
make quick AREA=teardown          # tests/cases/teardown/: with_teardown under vo test, stopping and
                                  # scripted_stopping, a message function given Ending.stopping,
                                  # E0401 for a 0.14.0 match on Ending
```

## 4. The example (SC-007)

```sh
cd examples/match-lobby
../../bin/vo run src/main.vo &
python3 sim.py --players 100 --port 8093 --stop-after 2   # SIGTERM mid-match
sqlite3 data/lobby.db 'select count(*) from waiting; select count(*) from matches; select count(*) from interrupted'
# 0, 0, and one row per match that was being played
```

## 5. Everything else

`make test` once per change; `tests/run.sh --stress 1 tests/cases/teardown` and the stress build for the
new C; ARM64 and RISC-V for the golden cases and `tests/teardown.py --quick` at the end.
