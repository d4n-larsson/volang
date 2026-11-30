# Quickstart: checking held streams

Prerequisites: `make` built `build/vo`; Python 3 for the test drivers. Examples serve on a port
other than 8080 on the development machine.

## 1. A stream that costs no worker (story 1)

A program with two routes on `web.serve_app`, 2 workers: `GET /live/{user}` subscribes to
`user:{user}` with one first event; `POST /tell/{user}` publishes and answers the count.

```sh
build/vo run --workers 2 tests/held/app.vo &
curl -N localhost:8091/live/7 &          # prints the first event at once
curl -X POST localhost:8091/tell/7       # prints 1; the first curl prints the event
curl -X POST localhost:8091/tell/8       # prints 0
```

Expected: both workers answer `/tell` while any number of `/live` streams are open.

## 2. The driver (stories 1 to 3, the success criteria)

```sh
python3 tests/held.py --quick        # between edits: order, counts, drops, bound, stop
python3 tests/held.py                # in make test: adds 1,000 streams, the 4-publisher run, replays
python3 tests/held.py --group speed  # outside CI: SC-002, SC-003, SC-006
```

Groups: `hold` (FR-001 to FR-004), `publish` (FR-005 to FR-008, SC-004), `care` (FR-009 to FR-015,
SC-005: clients that vanish, never read, read slowly; the log records; the gauge), `background`
(FR-016 to FR-019, SC-007), `single` (FR-020), `replay` (FR-022, SC-009), `hostile` (SC-010),
`speed`.

## 3. Tests without a network (story 4)

```sh
build/vo test tests/cases/held/        # golden cases: subscribed(), published(), every refusal
```

## 4. The background function (story 3)

`tests/held/ticker.vo` serves with a background function that publishes a counter every 100 ms; a
stream on its topic shows 1, 2, 3, …; `kill` of the background process shows `background_ended` in
the log and the counter starting again within 2 seconds.

## 5. All three architectures

```sh
make quick AREA=held
make test
tests/run.sh --stress 1 tests/cases/held      # the C changes under the collector at interval 1
```

and the feature's cases under qemu for ARM64 and RISC-V (the epoll and `prlimit64` numbers differ
per platform header).

## 6. Kvitter (SC-008, outside this repository)

Its live routes on `subscribe`, its writers on `pg_notify` as today, and a background function that
loops on `wait_notification` and publishes: 500 streams against one instance with 16 workers, no
page polling, one listening database connection.
