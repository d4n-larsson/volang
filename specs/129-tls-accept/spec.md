# Feature Specification: a TLS listener's handshake belongs to the connection, not to accept

**Feature Branch**: `129-tls-accept`

**Created**: 2026-12-14

**Status**: Implemented (2026-12-14; not released)

**Input**: svorm (the voswarm experiment), trying spec 128. Its peers serve TLS with
`tcp.listen(http.tls(...))` and loop: `tcp.wait` on the connections and the listener, then `accept(l, 1)`
when the listener is ready. Since spec 083, `accept` on a TLS listener ran the whole server handshake
inside its own limit, which caused two problems:
- `accept(l, 1)` timed out on every client;
- with `accept(l, 2000)`, a client that connected and sent nothing held the loop for the full 2 s. An honest
  client behind it waited 1835 ms. Anyone on the network could stall a peer with one cheap connect every
  2 s.

## Decisions

- **D1. `accept` returns at once (svorm's option a).** On a TLS listener, `accept` returns as soon as TCP
  accepts. The connection's session is made then, non-blocking, and the handshake runs in the
  connection's first reads and writes, within their limits.
  - A read or write before the handshake is done waits for it within its own limit, and is `timed_out`
    ("the TLS handshake did not finish within the time limit") if the limit runs out first. The handshake
    goes on at the next call: a non-blocking Mbed TLS handshake can be resumed.
  - A failed handshake is `tls("the TLS handshake with the client failed")` on that read or write. The
    connection is then closed, and later reads are `closed`.
  - Once the handshake is done, the session reads and writes as before.
  - Rejected:
    - (b), handshakes in the background with `wait` reporting a listener ready only for a finished one,
      which needs a pool of sessions owned by the listener;
    - (c), a separate asynchronous accept, which is a new API that every server would have to adopt.
- **D2. `tcp.wait`** reports a connection in its handshake as ready when its socket is readable (the
  client sent something), as for any connection. The read that follows does the handshake.
- **D3. Recording.** A handshake's outcome in a read is recorded as that read's result, so a replay gives
  the same errs. `accept` records as before.
- **D4. What may change.** A plain-text client on a TLS listener used to be an `accept` err, and is now an
  err on the first read. That is listed in the CHANGELOG under "What may change".

## Scenarios (tests/tcp.py --group accept_tls)

1. A silent TCP client connects first, then an honest TLS client. The honest one is served at once (well
   under the old stall).
2. The silent client's read with a 300 ms limit is `timed_out`.
3. A client that sends plain HTTP gets `tls(...)` on the first read, and `closed` after.
4. The existing TLS server checks (`tcp.py --group server`, `https_serve.py --group tcp`, updated for D4)
   pass.

## Requirements

- **FR-001**: `src/tcp.c`: `tcp_accept` opens a non-blocking session. `finish_handshake` steps it from
  `receive` and `send_all`. `src/tls.c` gains `tls_server_blocking`.
- **FR-002**: `accept`'s doc, the site's std.tcp section and the CHANGELOG.
