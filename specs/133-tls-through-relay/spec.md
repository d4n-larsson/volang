# Feature Specification: TLS through a relay

**Feature Branch**: `133-tls-through-relay`

**Created**: 2026-12-16

**Status**: Implemented (2026-12-16; not released)

**Input**: svorm (the voswarm experiment), on vo 0.38.0. Its user is behind carrier-grade NAT, so no one can
dial their peer. The plan is a relay on the tracker's server:
- two peers each dial the relay over plain TCP and send one line saying who they want;
- the relay then copies bytes between the two connections;
- the peers' TLS runs end to end over those connections, so the relay sees only ciphertext.

std.tcp could do neither side of that. A program could be a TLS server only on a connection it accepted, and
`start_tls` verifies the server against the trust store and the host name.

## Decisions

- **D1. `serve_tls(c, tls)`: the server side of TLS on a dialed connection.**
  - `tls` is what `std.http.tls(address, certificate_file, key_file)` returned. Its address is not used.
  - The pair is loaded once per program and serves every connection. A pair per call would run out: a
    program loads at most 16.
  - It sends nothing and waits for nothing. The handshake happens in the connection's first reads and
    writes, as on a connection accepted on a TLS listener (spec 129), and a write before the handshake is
    done is kept (spec 130 D2). A failed handshake is `tls(...)` on that read or write, and the connection
    is then closed.
  - The client is not asked for a certificate, as on a TLS listener.
- **D2. `start_tls_pinned(c, pin, timeout_ms)`: `start_tls` with `connect_pinned`'s check.**
  - The server's certificate must hash to `pin`, written as `connect_pinned` takes it. The trust store and
    the host name are not consulted.
  - It returns once the ClientHello is sent, within `timeout_ms`. The rest of the handshake happens in the
    connection's first reads and writes, as with `connect_pinned` (spec 130). So two peers that start TLS
    through the relay at the same moment don't wait on each other.
  - A wrong pin is `tls(...)` on the first read or write, with `connect_pinned`'s message, which names the
    connection's peer as dialed (the relay).
- **D3. Refusals, as `start_tls`'s.** Both are refused with `invalid` on a connection that is already TLS,
  on an accepted one, and when received bytes are waiting unread.
  - `serve_tls` is also refused with `invalid` when `tls` is not a text from `std.http.tls`.
  - `start_tls_pinned` is also refused with `invalid` when the pin is not 64 hex digits.
- **D4. Recording.** Each records its outcome as `start_tls` does, under the connection's name, and the
  handshake's outcome is that of the read or write it happens in. A replay opens no connection and loads
  no pair.
- **D5. `wait`'s limit stays at 256 connections and listeners.** It is also the most that can be open at
  once.
- Rejected: `serve_tls(c, certificate, key)` with PEM texts. It would load a pair per connection, and a key
  held in a vo string can't be wiped.
- Not done:
  - `serve_tls` on an accepted connection. A program that accepts can listen on a `tls()` address.
  - Client certificates. As on a TLS listener, the server learns who the client is in what it says, not in
    TLS.

## Scenarios (tests/tcp.py --group relay)

1. A relay in the test (Python) pairs two connections once each has sent its line, then copies bytes. One
   vo program dials it twice:
   - on the first connection it sends `LISTEN a`, reads `OK` and calls `serve_tls`;
   - on the second it sends `CONNECT a`, reads `OK`, calls `start_tls_pinned` and writes `hello`.
   - In one loop with reads of 20 ms on both ends, the server side gets `hello` and the client gets `back`.
   - The relay never sees `hello` or `back` in plain text.
2. With another identity's pin, `start_tls_pinned` and the write are `ok`, and the first read gives the pin
   error.
3. The refusals: already TLS, unread bytes, not a `tls()` text, a pin that is not 64 hex digits.
4. Scenario 1 replays from its recording with no relay running.

## Requirements

- **FR-001**: `src/tcp.c`: `tcp_start_tls` serves all three upgrades. An entry remembers which side of TLS
  it is (`tls_server`), and `finish_handshake` steps that side.
- **FR-002**: `std/tcp.vo`: `serve_tls` and `start_tls_pinned`, with docs. Their ops (14, 15) need `net`.
- **FR-003**: the site's std.tcp section and the CHANGELOG. The reference's std.tcp row lists the core
  functions only, as it leaves out `connect_pinned`.
