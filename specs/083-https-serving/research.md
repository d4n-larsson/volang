# Research: Serving over HTTPS

## R1. The surface: an address that carries the pair

**Decision**: `http.tls(address, certificate_file, key_file) -> result[str] uses file.read`. It reads
both files under the caller's `file.read` grant, parses and checks them (R3), and on success returns
`"tls:N:ADDRESS"`, N a small number naming the loaded pair in this process. Every server form and
`tcp.listen` accept such an address where they take one: the `serve` grant is checked against ADDRESS,
the part after the second colon, exactly as for a plain address. An address starting `tls:` that names
no loaded pair is `err("not a TLS address from tls()")`.

**Rationale**: one function; every start mistake is the `err` of that call, before any server starts
(FR-007); the files are in the program's text and grant (review). No server function changes its
signature.

**Alternatives considered**: a `TlsFiles` parameter on every server function (about ten signatures and
std.web's, a breaking change, more reference); a "serve TLS next" call (hidden state, against principle
I); `vo run --tls-cert/--tls-key` (the roadmap puts the files under the program's grants; and a reviewer
would not see them).

## R2. Terminators beside the server

**Decision**: when `serve.c` opens a listener for a TLS address it forks T terminator processes
(T = min(the server's worker count for `serve_workers`, else 1; online CPUs; 4), at least 1). Each has the TCP listener, the loaded pair, and the sending end of one `SOCK_DGRAM` socket pair
shared by all terminators; the server keeps the receiving end as its "listener". A terminator:

1. accepts (non-blocking, all terminators on the same listener);
2. runs the handshake without blocking, many at once, each with a 10 s limit (the server's `READ_MS`);
3. on success makes a `SOCK_STREAM` socket pair, sends one end to the server with `SCM_RIGHTS` (the
   helper spec 063 uses for workers), and from then copies bytes both ways between the TLS session and
   its end, closing each side when the other closes (`close_notify` to the client);
4. on failure closes the TCP connection; nothing reaches the server.

The server's accept site (`serve.c`, the one `accept4`) receives a socket from the datagram end instead
when the listener is a TLS one; from there the connection is plain. Terminators die with the server
(parent-death signal, as workers do), hold no vo heap and run no vo code.

Limits: the TLS library's allocator zeroes its whole region when it starts, so a region is resident
memory, not reserved address space (spec 019's note in `src/tls.c`). A connection costs about 50 KiB
there (16 KiB records each way, the context, handshake buffers). Each terminator therefore gets a 16 MiB
region and holds at most 256 connections (handshaking or open); beyond that it stops accepting until one
closes, leaving them in the kernel's backlog, so a burst of broken handshakes cannot exhaust memory
(SC-005). T = min(the server's worker count or 1, online CPUs, 4): at most 64 MiB of TLS memory for a
server, 1,024 TLS connections at once. Each limit carries a `ponytail:` comment naming the ceiling and
the way up (a larger region, more terminators, smaller records with `MBEDTLS_SSL_IN_CONTENT_LEN`), as
constitution V requires; so do the 16 pairs per program (R1) and IPv4 only (as `serve`).
Resident memory per terminator is measured (T034) and stated in results.

**Rationale**: see the plan's Complexity Tracking. The key stays in terminators' TLS memory only.

**Alternatives considered**: TLS in serve.c's own loop (every socket path changes, and taken
connections cannot carry TLS state across processes); an abstract-namespace Unix listener instead of
passing sockets (any local process could connect to it and bypass TLS).

## R3. The TLS library's server side, and checking a pair

**Decision**: `src/tls_config.h` adds `MBEDTLS_SSL_SRV_C`; `src/tls_crypto_config.h` adds
`PSA_WANT_KEY_TYPE_RSA_KEY_PAIR_IMPORT` (ECC import is already on). Versions and key exchanges are the
client's: TLS 1.3 (ephemeral) and 1.2 (ECDHE-ECDSA, ECDHE-RSA with AEAD ciphers). No session tickets
(not in the config), no client certificates, ALPN `http/1.1` only for HTTP addresses.

`tls_server_load(cert_pem, key_pem)` checks, in this order, each a fixed `err` text naming the file:
`cannot read FILE` (from the read), `FILE is not a PEM certificate chain`, `FILE is not a private key`,
`FILE is an encrypted key: passphrases are not supported`, `FILE has an unsupported key type (RSA,
ECDSA P-256 and P-384 are)`, `the key in FILE does not belong to the certificate in FILE`
(`mbedtls_pk_check_pair`), `the certificate in FILE expired on DATE` / `is not valid before DATE`.
Parse errors never echo file content. The key's PEM text is wiped (`mbedtls_platform_zeroize`) after
parsing, in the program's buffer too.

## R4. Renewal

**Decision**: every 10 s each terminator `statx`-es both files (size, mtime, inode). On a change it
reads and checks them as in R3 (the paths were granted at `tls()`; the same paths are re-read). A good
pair becomes the config for new handshakes; sessions in progress keep theirs. A bad pair (including a
half-written file: it fails to parse) writes a log record `tls_reload_refused` with the file and the
reason, keeps the old pair, and is retried at the next change. Log records go through the server's
existing JSON writer (`rt_log_write`), from the first terminator only, so there is one record per event.

## R5. Warnings

**Decision**: at `tls()` and at each reload, a leaf expiring within 7 days writes `tls_expiring` (the
date) and then at most once a day (first terminator); a key file with any group or other permission bit
writes `tls_key_readable` (the mode) at `tls()`.

## R6. std.tcp

**Decision**: `tcp.listen` on a TLS address listens on ADDRESS; `tcp.accept` accepts and runs the server
handshake within its `timeout_ms`, in the program's process, using tcp.c's existing session code (its
read, write and close already go through a TLS session when there is one). A failed handshake is
`err(TcpError.tls(reason))` for that accept, and the listener goes on. No terminators here: a TCP server
reads its connections itself.

## R7. Recording and replay

**Decision**: a new event kind `tls`: `tls()`'s two file names (as the event's name, `CERT KEY`) and its
result text (`ok tls:N:ADDRESS` or `err TEXT`); never file contents. In a replay `tls()` returns the recorded result without reading. A replayed server opens
no listener (as today) and starts no terminators. `std.tcp`'s accept records as it does today; the
handshake's outcome is part of its recorded result.

## R8. Tests

**Decision**:

- `tests/cases/http/`: `tls_mistakes` (step case: `openssl` cannot run in golden cases, so the
  certificates are committed test fixtures made once, with a 100-year validity for the good ones and
  fixed past dates for the expired one): a missing file, a file outside the grant (R0010), a text file,
  a mismatched key, an expired certificate, an encrypted key: each `err` printed; `tls_bad_address`
  (`serve("tls:9:8000", ...)` is the err); `tls_replay` (step case: record a `tls()` call, replay with the
  files removed).
- `tests/https_serve.py`: a fresh local authority and leaf per run with `openssl`; groups `serve` (each
  server form answers curl and Python `ssl` over TLS 1.3 and 1.2, byte-identical to plain HTTP; SSE and
  WebSocket over TLS), `refuse` (plain HTTP to a TLS port, TLS 1.1, a client that never finishes: the
  server answers others meanwhile), `renew` (files replaced under 50 clients: new certificate within
  60 s, no failed request; a bad replacement keeps the old one and logs), `warn` (expiring, readable key),
  `secret` (1,000 runs' outputs and recordings searched for any 9-byte window of the key: SC-002),
  `speed` (kept-connection throughput vs plain; handshakes per second per core), `tcp` (a TLS echo
  server on std.tcp).
