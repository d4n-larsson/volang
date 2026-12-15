# Feature Specification: std.udp, datagrams for asking a router to forward a port

**Feature Branch**: `132-udp`

**Created**: 2026-12-15

**Status**: Implemented (2026-12-15; not released)

**Input**: svorm (the voswarm experiment). The user asked for automatic port forwarding, which is what
svorm still lacks to work across the internet. Home routers forward a port when asked over UPnP:
1. An SSDP M-SEARCH, a UDP datagram to the multicast address 239.255.255.250:1900, finds the router.
2. Replies come back as unicast datagrams over about 2 s.
3. The router's description and the SOAP calls (AddPortMapping) go over HTTP, which svorm writes with
   std.http.

AddPortMapping must name the internal client: this machine's own address on the way to the router.
vo exposes no local address today.

svorm needs:
- a UDP socket on a port the system chooses, under `net`;
- sending a datagram to a host and port, the multicast address included (the default TTL of 1 is
  enough, and there's no group to join, since replies come back unicast);
- receiving one datagram within a time limit, with its sender's `a.b.c.d:port`;
- closing.

It doesn't need: a fixed port, broadcast, receiving multicast, group membership or IPv6. NAT-PMP and
PCP (unicast to the gateway's port 5351) would use the same calls later. The user's router runs
OpenWrt with MiniUPnPd 2.3.1, so there's real hardware to try it against.

## Decisions

- **D1. A module `std.udp`**, IPv4 only:
  - `open_udp() -> result[UdpSocket, UdpError] uses net`: a socket bound to `0.0.0.0` on a port the system
    chooses, in `UdpSocket.port`.
  - `send_datagram(s, host, port, data) -> result[void, UdpError] uses net`: one datagram of at most 65,507
    bytes (`too_large` above). `host` is a name or an IPv4 address, resolved as `std.tcp` resolves it.
  - `receive_datagram(s, timeout_ms) -> result[Datagram, UdpError] uses net`: the next datagram,
    `Datagram { data, from }`, where `from` is the sender's `a.b.c.d:port`. It is `timed_out` when none
    comes within the limit (0 means 600,000 ms, as in std.tcp). A datagram longer than 65,536 bytes is
    `too_large`, and is dropped.
  - `close_udp(s)`: harmless to repeat; it needs no effect, as `close_conn` doesn't.
  - `local_address(host, port) -> result[str, UdpError] uses net`: this machine's address on the way to
    `host:port`, as `a.b.c.d`. It connects a UDP socket, which sends nothing, reads the address the
    system chose, and closes it.
  - `UdpError`: `invalid(what)`, `timed_out`, `closed`, `not_found` (unknown host), `unreachable`,
    `too_large`, `too_many`, `other(reason)`, with `udp_error_text`.
- **D2. Grants.** UDP is under `net`, like `std.tcp.connect`.
  - `send_datagram` and `local_address` check the destination against `net` scopes on every grant on the call
    path, as a TCP connection does (spec 039). So `net("239.255.255.250:1900", "192.168.1.1")` allows
    the discovery datagram and the router.
  - `open_udp` needs `net` but names no host.
  - `receive_datagram` takes datagrams from any sender: a socket receives whatever is sent to its port, and the
    program checks `from` when that matters.
- **D3. Recording.** Each outcome is recorded as std.tcp's are, under the socket's name
  `udp:<id>`, so a replay sends nothing and never waits:
  - `open`: its port;
  - `send`: its outcome;
  - `receive`: the datagram's sender and bytes, or the err;
  - `local_address`: its answer.
- **D4. Built into `src/tcp.c`.** A socket is an entry of std.tcp's table (256 in all), of a new kind, so
  the limits, ids, effects and recording are the same code. The primitives are `__tcp`'s and
  `__tcp_io`'s, with new op numbers and dispatched on the entry's kind. No new builtin is added.
- **D4a. Names.** Every std name is unique across modules (`tests/std_names.py`), and `Socket`, `open`,
  `close`, `send` and `receive` were taken (std.websocket, std.sqlite, std.http, std.workers). So:
  `UdpSocket`, `open_udp`, `close_udp`, `send_datagram`, `receive_datagram`, after `close_conn` and
  `ws_connect`.
- **D5. Not now:** binding a chosen port, broadcast, receiving multicast, `tcp.wait` on sockets, IPv6.

## Scenarios (tests/udp.py)

1. Python's socket echoes a datagram: `open`, `send` to `127.0.0.1:PORT`, `receive` gives the bytes back,
   with `from` = `127.0.0.1:PORT`.
2. `receive` with nothing sent is `timed_out` within its limit, 300 ms.
3. `send` of 65,508 bytes is `too_large`, and to an unknown host is `not_found`.
4. Grants: `send` to a host the grant's `net` scope doesn't name is R0010.
5. `send` to 239.255.255.250:1900 succeeds, the SSDP discovery datagram (nothing listens for it in
   the test).
6. `local_address("127.0.0.1", 9)` is `127.0.0.1`.
7. Record and replay: a run with `--record` replays with the same output, without a network.
8. A closed socket is `closed`, and a second `close` is harmless.

## Requirements

- **FR-001**: `std/udp.vo`, embedded and documented; `src/tcp.c` (`K_UDP`); `src/net.c` (`net_lookup`,
  the UDP socket); the event kinds and their names in `src/replay.c`; `fx_builtin_tcp` for the new ops.
- **FR-002**: the reference's std row, paid for by cuts; the site's std section; the CHANGELOG.
