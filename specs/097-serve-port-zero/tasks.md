---

description: "Task list for vo-lang spec 097: serving HTTP on a port the system picks"
---

# Tasks: Serving HTTP on a port the system picks

## Phase 1: Setup

- [X] T001 Write `tests/serve_listener.py` as a skeleton: the groups `pairs`, `prints`, `forms`, `taken`
  and `replay`, `--quick`, `--group NAME`, `SLOW` under qemu, and a temporary directory per group.
  Model it on `tests/held_ws.py`'s structure, and reuse `events.VoServer` where it fits.

## Phase 2: User Story 1 - A test serves its app on a free port (Priority: P1) 🎯 MVP

- [X] T002 [US1] Write the guide's test program for the `pairs` group: a small `std.web` app with
  `/health`, and a test that does the following:
  1. `tcp.listen("0")`
  2. starts a worker serving `tcp.serve_address(l)`
  3. sends one `http.get` of `/health` with no retry and expects 200
  4. `stop_worker`, then `close_listener`

  The grants are `serve("0")`, `net("localhost")` and the app's own effects. Then the `pairs` group:
  two `vo test` runs at once, 20 times (3 with `--quick`). Run it and confirm it fails, because
  `serve_address` does not exist.
- [X] T003 [US1] `std/tcp.vo`: `serve_address(l)` with its doc comment and an example
  (two listeners give different addresses).
- [X] T004 [US1] `src/tcp.c`: `tcp_listener_label(id)` and `tcp_listener_take(id)` as in the plan
  (the entry is freed with `fd` -1, so the socket stays open). Declare both in `src/vo.h`.
- [X] T005 [US1] `src/serve.c`: move what follows a successful `listen` into `sv_serving(fd)`, and add
  `rt_serve_on(fd)`. `rt_serve_listen` behaves as before.
- [X] T006 [US1] `src/replay.c` `io_serve_listen`: for a `listener:ID` address, look up the label,
  check `serve` against it, take the socket and serve on it. Record and replay as now, keyed by the
  address. Refuse a TLS listener and `tls(serve_address(l), ...)`.
- [X] T007 [US1] The `pairs` group passes. So do `make quick`, `tests/tcp.py` and
  `tests/serve_workers.py --quick`.

## Phase 3: User Story 2 - A program serves on a free port and says which (Priority: P2)

- [X] T008 [US2] The `prints` group: on `"0"` and on `"0.0.0.0:0"`, the program prints the port,
  answers a GET, and exits 0 on SIGTERM. Confirm it passes. It should need no code beyond Phase 2.

## Phase 4: User Story 3 - Every serve function accepts it (Priority: P1)

- [X] T009 [US3] The `forms` group: `http.serve`, `http.serve_workers`, `web.serve_app`,
  `web.serve_app_background` and `websocket.serve_held` each answer on a listener. Confirm it passes.
- [X] T010 [US3] The `replay` group: record two requests to the `prints` program, then replay them with
  the recorded port held by another socket. The output is the same and no port is opened. Confirm it
  passes.

## Phase 5: User Story 4 - Refusals (Priority: P1)

- [X] T011 [P] [US4] Golden cases in `tests/cases/tcp/` (`serve_tls` is a step case, for its certificate files):
  - `serve_refused` (folds the planned `serve_closed` and `serve_forged`): serving on a listener closed
    with `close_listener`; `"listener:999"` gives the closed refusal; `"listener:x"` and `"listener:`"
    give "not an address from `tcp.serve_address`"; `"0"` gives the new refusal
  - `serve_tls`: a listener on a `tls(...)` address, using the test certificates already in
    `tests/cases/https`
  - `serve_grant`: a function granted `serve("8080")` serves a listener opened on `"0"`; R0010

  Write them, confirm they fail before T006 (or show the current refusals), then accept them.
- [X] T012 [US4] The `taken` group: after SIGTERM ends a serve on `l`, serving on `l` again prints the
  closed refusal, and `tcp.accept(l)` gives `err(closed)`.
- [X] T013 [US4] The refusal of `"0"`: the new message in `src/serve.c`. Then update its expected text in
  the 12 std doc examples (`std/http.vo`, `std/websocket.vo`, `std/web.vo`) and in
  `tests/cases/web/upload_routes.out`. `doc_conformance.py` and `tests/run.sh tests/cases/web` pass,
  and so does `message_style.py`.

## Phase 6: Polish

- [X] T014 [P] `docs/reference.md`: `serve_address(l)` in the `std.tcp` row, and one sentence in the
  `serve_workers` bullet. `ref_examples.py` stays at or under 15200 tokens.
- [X] T015 [P] `site/docs/guide/apis.md`: a "Serving on a free port" section under "Serving and
  testing", with the test of T002 as its `vo-test` example, and a sentence on closing the program's
  copy of the listener. `site_examples.py` passes.
- [X] T016 [P] The `Makefile`: add `serve_listener.py --quick` to `make test`'s script list. In
  `tools/quick.sh`, add the `serve_listener` area and its file mappings, as in the plan.
- [X] T017 [P] `CHANGELOG.md` (Unreleased): `tcp.serve_address`, and the refusal message of `"0"`.
- [X] T018 Rewrite the 2026-12-10 prototype helper on this feature and record its length in
  `results.md` (SC-002).
- [X] T019 Run, in order:
  1. `make quick`
  2. `tests/run.sh tests/cases/tcp tests/cases/web`
  3. `tests/serve_listener.py` in full
  4. `make test` once
  5. `serve_listener.py` under qemu ARM64 (SC-001)

  Then write `results.md`, set the status and commit.

## Dependencies

- T001 → T002 → T003-T006 (T003, T004 and T005 in parallel; T006 needs T004 and T005) → T007.
- Phases 3, 4 and 5 need Phase 2. T011 and T013 can be written in parallel with Phases 3 and 4.
- Phase 6 needs every earlier phase; T014-T017 in parallel.
