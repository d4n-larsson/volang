# Feature Specification: a pinned dial that doesn't wait for the handshake

**Feature Branch**: `130-pinned-dial`

**Created**: 2026-12-14

**Status**: Implemented (2026-12-14; not released)

**Input**: svorm (the voswarm experiment), on vo 0.35.0. Its peers each run one loop. Since spec 129, an
accepted TLS connection's handshake runs in that connection's first reads. `tcp.connect_pinned` still
ran the whole client handshake inside its own limit. So when peer A dialed B while B dialed A, each loop
sat in its own `connect_pinned`, neither reached the read that would answer the other's ClientHello, and
both timed out after the full limit (1502 ms per dial, once per file per pair of peers). The TCP connect
was never the problem: the kernel completes it while the peer's loop is busy.

## Decisions

- **D1. `connect_pinned` returns once the ClientHello is sent.** It connects within its limit, sends the
  ClientHello (waiting within the limit if the socket can't take it), and returns. The handshake goes on
  in the connection's first reads and writes, as spec 129's does on an accepted connection.
  - The ClientHello goes out inside `connect_pinned`, not at the first read or write. Otherwise a loop that
    waits for something to read before it writes would deadlock again: the peer would have nothing to
    answer.
  - A read before the handshake is done waits for it within its own limit, and is `timed_out` if the
    limit runs out first. The handshake goes on at the next call.
  - A wrong pin, a certificate without the CA bit, or a failed handshake is `tls(...)` on that read or
    write, with the message `connect_pinned` used to give. The connection is then closed, and later
    reads are `closed`.
  - `connect_tls` and `start_tls` keep their whole handshake inside the call. They talk to servers, which
    don't dial back.
- **D2. A write before the handshake is done doesn't wait for it.** Otherwise two peers that dial each
  other and speak first deadlock in their first writes instead of in `connect_pinned`. The write steps the
  handshake as far as it goes without waiting. If it isn't done, the bytes are kept, up to 64 KiB per
  connection, and sent when it is done, in the connection's next read or write. The write is `ok`: vo took
  the bytes, as a kernel buffer does. A write that would pass 64 KiB waits for the handshake within its
  own limit, as before. This applies to accepted connections too (spec 129), with the same code.
  - Closing the connection before the handshake is done drops the kept bytes.
  - If the kept bytes can't be sent once the handshake is done, the connection is closed (`closed`): they
    may be partly sent. 64 KiB fits a new connection's socket buffer, so only a broken peer does that.
- **D3. Recording.** `connect_pinned` records its opening as before. A handshake's outcome in a read is
  recorded as that read's result, and in a write as that write's (spec 129, D3).
- **D4. What may change.** A program that tested `connect_pinned`'s result for a wrong pin now gets the
  error from the first read or write. That is listed in the CHANGELOG.
- Rejected: a separate `connect_pinned_start`, as svorm suggested. `connect_pinned` is new in 0.35.0, with
  svorm as its only user, and a second function would leave the blocking one as a trap.
- Not done: a TCP connect that doesn't wait. A peer that can't be reached still costs up to the limit.

## Scenarios (tests/tcp.py --group dial_pinned, --group pinned)

1. One loop listens on its own TLS identity, dials it with `connect_pinned`, writes a line, then accepts:
   with reads of 20 ms on both ends, the server gets the line and the client gets the answer, well within
   3 s. Before, `connect_pinned` timed out: no one answered its ClientHello.
2. With a wrong pin, `connect_pinned` and the write are `ok`, the first read gives the pin error, and the
   next is `closed`.
3. The pinned group's refusals (another certificate, no CA bit, a silent server) come from the first read.

## Requirements

- **FR-001**: `src/tls.c`: a pinned `tls_open` returns after the ClientHello; `tls_client_step` steps the
  handshake and gives the same errs, through `client_verdict`, shared with `tls_open`. The session keeps
  its own copy of the pin, and the host and port for the errs.
- **FR-002**: `src/tcp.c`: `finish_handshake` steps either side, with or without waiting, and sends the
  kept bytes when it is done; `send_all` keeps a write that fits (`hold`).
- **FR-003**: `connect_pinned`'s and `accept`'s docs, the site's std.tcp section and the CHANGELOG.
