# Implementation Plan: Serving HTTP on a port the system picks

**Branch**: `097-serve-port-zero` | **Date**: 2026-12-10 | **Spec**: [spec.md](spec.md)

## Summary

`tcp.serve_address(l)` is one line of vo in `std/tcp.vo`: it gives `"listener:ID"`. Every serve
function already passes its address to `__serve_listen`, which goes to `io_serve_listen` in
`src/replay.c`. There, an address of that form names a `std.tcp` listener:
- The grant is checked against the address the listener was opened with (`"0"`, `"0.0.0.0:0"`, or
  a fixed one).
- The server takes the listener's socket from `src/tcp.c`, which frees the entry without closing the
  socket.
- The server goes on as it does after its own `bind` and `listen`.

`rt_serve_listen` in `src/serve.c` is split so that the code after `listen` (the signal mask, the
signalfd, the deadline, `sv_listener`) runs for a taken socket as well. Workers fork after the
listen, so `serve_workers` and every form built on it need no change. Refusals are `err` results.
One new script, `tests/serve_listener.py`, covers the user stories that need a real network; golden
cases cover the refusals.

## Design decisions

- **The address text.** `"listener:ID"`, where ID is `Listener.id` as `tcp.listen` gave it. ID
  includes the entry's generation, so a stale ID names no entry. The text is internal, as
  `"tls:N:ADDRESS"` is. A text with the prefix but no live listener behind it gets the closed
  refusal; a text with the prefix and a malformed ID gets
  `err("not an address from tcp.serve_address")`.
- **`serve_address` is vo, not a builtin.** `export fn serve_address(l: Listener) -> str { return
  "listener:" + str(l.id); }`, pure, so no effect, no checker table entry and no C. Its doc example
  shows a property rather than the internal text: two listeners give different addresses.
- **`src/tcp.c` gains two functions**, declared in `vo.h`:
  - `Str *tcp_listener_label(long id)`: the address the listener was opened with (its `label`), or
    0 when there is no live listener with that ID. It is used for the grant check and takes nothing.
  - `long tcp_listener_take(long id)`: the socket (-1 in a replay). The entry is freed with its `fd`
    set to -1 first, so `entry_free` closes nothing. From then on `accept` and `port` say closed, and
    `close_listener` does nothing.

  A listener with `tls_pair` set is refused before the take:
  `err("a TLS listener cannot be served: give the tls(...) address to the serve function")`. The same
  refusal applies to `tls(serve_address(l), ...)`, which `io_serve_listen` sees as a TLS address
  whose plain part is a listener address.
- **`io_serve_listen` order.** Parse, then look up the label, then `rt_check_name(EF_SERVE, label)`,
  then take, then serve. An R0010 therefore takes nothing. In a recording, the `EVK_SERVE_LISTEN`
  event is written as now, keyed by the address text. IDs are given out in the same order in a
  replay, so the key matches. In a replay, the take still happens (it frees the replay's entry, whose
  `fd` is already -1), and the event's value is returned as now. `tcp.listen`'s own
  `EVK_TCP_LISTEN` event already gives the replay its recorded port (spec 039), so FR-005 needs no
  new event kind.
- **`rt_serve_listen` split.** The code after a successful `listen` becomes
  `static Variant *sv_serving(long fd)`, which sets the signal mask and the signalfd, resets the
  deadline and `sv_no_keep`, sets `sv_listener`, and returns `ok(fd)`. `rt_serve_listen` calls it
  after its bind, and the new `Variant *rt_serve_on(long fd)` calls it for a taken socket. The `tcp.c`
  socket already has `SOCK_NONBLOCK | SOCK_CLOEXEC` and a backlog of 64, as the server's own does.
- **The refusal of `"0"`.** One message for every bad address:
  ``"`$1` is not a serve address: write \"PORT\" or \"0.0.0.0:PORT\", or listen with tcp.listen(\"0\") and serve on tcp.serve_address(listener)"``.
  This changes the 12 std doc examples that use `"0"` (in `std/http.vo`, `std/websocket.vo` and
  `std/web.vo`) and the golden `tests/cases/web/upload_routes.out`. The examples keep `"0"`, and
  their expected text is updated.
- **Docs.**
  - the `std.tcp` row of the reference gains `serve_address(l)`
  - the `serve_workers` bullet gains one sentence: serving on a listener from `tcp.listen("0")` with
    `tcp.serve_address(l)`
  - the reference stays at or under 15200 tokens; if it doesn't, trim wording elsewhere as in
    spec 096
  - `site/docs/guide/apis.md`, under "Serving and testing", gets a new "Serving on a free port"
    section. Its `vo-test` example is User Story 1: listen, start a worker serving
    `tcp.serve_address(l)`, `http.get` `/health` once, `stop_worker`, `close_listener`.
    `site_examples.py` runs it.
  - `CHANGELOG.md`'s Unreleased section gets an entry
- **The script `tests/serve_listener.py`** (`--quick` runs fewer pairs):
  - `pairs`: two `vo test` runs of the guide's test at once, 20 times (3 with `--quick`), every run
    passing (SC-001)
  - `prints`: User Story 2. A `main` prints `listening on PORT`; the script reads the port from
    stdout, sends `GET /`, expects 200, sends SIGTERM and expects exit 0. Then the same on
    `0.0.0.0:0`.
  - `forms`: one small program each for `http.serve`, `http.serve_workers`, `web.serve_app`,
    `web.serve_app_background` and `websocket.serve_held`, each answering on a listener
  - `taken`: a program serves on `l`, and SIGTERM ends that serve; serving on `l` again prints the
    closed refusal, and `tcp.accept(l)` gives `err(closed)`
  - `replay`: `vo run --record` of the `prints` program with two requests, then `vo replay`. The
    output is the same, the port is the recorded one, and no port is opened (the replay succeeds while
    the recorded port is held by another socket).

  It honors `SLOW` under qemu, as `held_ws.py` does.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | A test can run a real server without choosing a port; refusals say what to write instead. | Pass |
| II. Machine-readable feedback | Refusals are `err` results with fixed text; R0010 as for any address. | Pass |
| III. Determinism | The port is an input, recorded by `tcp.listen` and replayed; the served requests are recorded as now. | Pass |
| IV. Test-first | The golden cases and `serve_listener.py` are written first and fail before `io_serve_listen` knows the form. | Pass |
| V. Minimal surface | One pure function; no new serve forms, arguments, event kinds or error codes. | Pass |
| VI. Backend services | End-to-end tests of services without fixed ports. | Pass |

## Project Structure

- New: `tests/serve_listener.py`, and the golden cases `tests/cases/tcp/serve_closed`,
  `serve_forged`, `serve_tls` and `serve_grant` (`.vo` and `.out`).
- Changed:
  - `std/tcp.vo` (`serve_address`)
  - `src/tcp.c` (`tcp_listener_label`, `tcp_listener_take`), `src/serve.c` (`sv_serving`,
    `rt_serve_on`, the message), `src/replay.c` (`io_serve_listen`), `src/vo.h`
  - the 12 doc examples in `std/http.vo`, `std/websocket.vo` and `std/web.vo`
  - `tests/cases/web/upload_routes.out`
  - `docs/reference.md`, `site/docs/guide/apis.md` and `CHANGELOG.md`
  - the `Makefile` (`serve_listener.py --quick` in `make test`'s script list)
  - `tools/quick.sh` (a `serve_listener` area: the cases `tcp serve web`, the scripts
    `serve_listener.py --quick`, `doc_conformance.py` and `ref_examples.py`; `src/tcp.c`,
    `src/serve.c`, `src/replay.c`, `std/tcp.vo` and `tests/serve_listener.py` map to it in addition to
    their current areas)

## Complexity Tracking

- ponytail: after `start_worker`, the program keeps its copy of the listener (a fork). Nothing closes
  it for the program. The guide closes it explicitly, and the spec documents the edge case. Closing
  the parent's copy automatically would need fork-aware ownership in `tcp.c`, for a mistake the docs
  already cover.
- ponytail: no TLS on a taken listener (out of scope in the spec). Adding it means
  `tls_front_note` takes the socket; that waits until an HTTPS end-to-end test needs it.
