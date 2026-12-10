# Results: Serving HTTP on a port the system picks

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-10

`tcp.serve_address(l)` (one line of vo in `std/tcp.vo`) gives `"listener:ID"`. `io_serve_listen`
(`src/replay.c`) handles that address as follows:
- It looks up the listener and checks the `serve` grant against the address the listener was opened
  with.
- It takes the socket from `src/tcp.c` (`tcp_listener_label`, `tcp_listener_take`). The entry is freed
  without closing the socket, so to `std.tcp` the listener is closed from then on.
- It serves on the socket through `rt_serve_on`, the part of `rt_serve_listen` that runs after
  `listen`.

Every serve function and form works unchanged, because they all go through `__serve_listen`.

| Criterion | Result |
|---|---|
| SC-001 | `tests/serve_listener.py` `pairs`: two runs of the guide's test at once, 20 times. 40 of 40 pass natively, and 40 of 40 under qemu ARM64 (about 0.14 s a run). `make test` runs 3 pairs. |
| SC-002 | The prototype helper (`e2e.start(setup, app)`, `e2e.stop`) is 28 lines, down from 45 (62%). It has no polling loop and no port number, and `start` needs `serve("0")` but no longer `net` or `clock`. The `vo init web` project's tests pass with it. |
| SC-003 | Golden and step changes: `web/upload_routes.out` (the new refusal) and 7 record/replay step cases whose `rec.jsonl` changed only in the program fingerprint, which covers the std files changed here (all 10 differing lines were fingerprints alone). 13 std doc examples show the new refusal. The reference is at 15200 tokens. `make test` passes: 1656 golden cases, 315 steps, 94 scripts, `diff_engines` with 0 disagreements. |

Deviations from the plan:
- **Serving flushes the program's output before it starts** (`out_flush` in `rt_serve_on`), as
  `tcp.accept` already did. Without it, a program that printed its port and then served showed nothing
  until it exited (User Story 2). This applies to every server.
- **`serve_closed` and `serve_forged` became one golden case, `serve_refused`.** It covers a closed
  listener, `"listener:999"`, `"listener:x"`, `"listener:"` and `"0"`. Its `main` has an unscoped
  `serve`, because the checker reads a literal address as a scope (E0503 against `serve("0")`).
  `serve_tls` is a step case, for its certificate files.
- **Closed and taken are one refusal**, "the listener is closed, or a server took it". The spec was
  amended before the plan.
- **`tcp.accept` on a taken listener** gives `TcpError.closed`, whose text is "the connection is
  closed".
- **The 13 std doc examples** were 13, not 12.
- **The reference** gains one sentence in the `serve_workers` bullet, not an entry in the `std.tcp` row.
  To stay within the budget, "as each arrives complete" left the `serve` bullet and "Requests share no
  memory." left `serve_workers` (each worker is a process, which already says so).

Long tests: not run for this change. The ones run today for spec 096 (in its results) cover the code
before this spec. `serve_listener.py` passes in full under qemu ARM64.
