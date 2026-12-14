# Feature Specification: the client's address on an HTTP request

**Feature Branch**: `124-request-peer`

**Created**: 2026-12-14

**Status**: Implemented (2026-12-14; not released)

**Input**: svorm (the voswarm experiment) is moving off 127.0.0.1. Its tracker, a std.web app on
"0.0.0.0:18480", must record the IP of each peer that announces and hand out ip:port pairs. BitTorrent
trackers take the IP from the connection, because a peer behind NAT doesn't know its public address.
`http.Request` has `method`, `path`, `query`, `headers` and `body`, and no address in a field or header.
`tcp.accept` already gives `Conn.peer` as "a.b.c.d:port".

## Decisions

- **D1. A field `peer: str` on `http.Request` and `http.BytesRequest`.** It holds the client's
  "a.b.c.d:port", the same name and format as `tcp.Conn.peer`. It is the TCP peer, never
  `X-Forwarded-For`: a server behind a proxy reads that header itself, and trusting it by default would let
  any client choose its address. A function (`http.client_address(req)`) was rejected, because a `Request`
  value has no link to its connection once it is built or copied.
- **D2. TLS too.** On a `tls(...)` address the terminator process accepts the connection (spec 083), so it
  sends the address along with the descriptor it passes to the server.
- **D3. Tests and hand-built requests.** `web.request` gives `""`. A test sets an address with
  `set req.peer = "10.0.0.2:6881"`. A request that didn't come from a connection has `""`.
- **D4. Recording.** The address travels inside the framed request text, on a first line `@a.b.c.d:port`.
  That line can't come from a client, since the runtime builds the framing. Recordings, replays and the
  hand-over to `serve_workers` workers carry it unchanged. A recording made before 0.32.0 has no such
  line, and its requests replay with `peer` `""`.
- **D5. A breaking change, with its fix.** Every `new http.Request { ... }` and `new http.BytesRequest { ... }`
  written by hand needs the new field (E0305). As for spec 114's `Url.user`, the error names the field
  added in 0.32.0, and its fix adds `peer: ""`, which keeps the old meaning. CHANGELOG: "What may change".

## User Scenarios & Testing

1. A server on "0" answers each request with `req.peer`. A client from 127.0.0.1 sees
   "127.0.0.1:" followed by its own port. This holds for `http.serve`, `serve_bytes`, `serve_workers` and
   `web.serve_app`.
2. Keep-alive: two requests on one connection have the same peer.
3. A TLS address gives the same as a plain one.
4. A recorded run replays with the same `peer`.
5. `web.request(...)` has `peer` `""`, and `set` changes it.
6. A hand-built `new http.Request { method, path, query, headers, body }` is E0305 with the fix
   `peer: ""`.

## Requirements

- **FR-001**: D1 to D4 in `src/serve.c` (the address of each accepted connection, and the first line of the
  framed request), `src/tls_front.c` with `src/serve_workers.c` (the address sent with the descriptor) and
  `std/http.vo` (parsed from that line, carried by every request std builds).
- **FR-002**: D5's LibChange rows, and CHANGELOG, the reference and the site's HTTP pages.

## Success Criteria

- **SC-001**: Scenarios 1 to 6 as step and golden cases.
- **SC-002**: svorm's tracker records the announcing peer's IP from `req.peer`.
- **SC-003**: Every existing case passes, with `peer: ""` added where a test builds a request by hand.

## Results (2026-12-14)

- `src/serve.c`: each accepted connection keeps its peer (`Conn.peer`, from `accept4`'s address, kept for a
  kept connection's next request). `sv_take_ready` puts `@peer` first in the framed request.
  `src/tcp.c`: `peer_text`, shared with `tcp_accept`. TLS: `fd_send`/`fd_receive` (`src/serve_workers.c`)
  carry the client's sockaddr with the descriptor, and `src/tls_front.c` sends it.
- `std/http.vo`: `parse_request` takes the `@` line off the head. Every `Request` and `BytesRequest` that
  std builds carries `peer` (http, web, websocket). `src/replay.c`'s `request_line` skips the line, so replay
  notes still name `GET /hello`.
- LibChange rows `Request.peer` and `BytesRequest.peer` (LC_ADDED, 0.32.0). `tests/libchange_rows.py`
  checks them.
- Cases:
  - `tests/cases/http/request_peer`: `http.serve` with two requests on one kept connection, recorded and
    replayed; `serve_workers`; a std.web app.
  - `tests/cases/web/request_peer`: `web.request`'s `""`, set by a test, kept by `with_header`.
  - `tests/cases/check/request_peer_added`: E0214 with the fix `peer: ""`.
- TLS, checked by hand: a `tls(...)` address answered `peer 127.0.0.1:54836` to a client whose port was 54836.
- Tests: `peer: ""` added to 25 hand-built requests (tests, the status-board example, the events guide).
  `tests/steps.py` masks a client's port (`127.0.0.1:{client}`), which runtime error traces now show.
  `tests/spec_identity.py` skips programs that use a std field its old build lacks.
