# Implementation Plan: Serving over HTTPS

**Branch**: `083-https-serving` (work on `main`, as for the specs before it) | **Date**: 2026-12-09 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/083-https-serving/spec.md`

## Summary

One library function, `http.tls(address, certificate_file, key_file) -> result[str]` (file.read). It
reads and checks the pair under the program's grants (every start mistake of FR-007 is its `err`) and
returns an address that every server form takes where it takes `address` today: `serve`,
`serve_workers` and its forms, std.web's `serve_app` and its forms, and std.tcp's `listen`. No server
signature changes (R1).

TLS is terminated beside the server, not inside it (R2): when a server starts on a TLS address it forks
**terminator** processes. They accept on the TCP listener, run the handshakes, and for each connection
hand the server a plain local socket (one end of a socket pair, passed over a datagram socket with
`SCM_RIGHTS`, as spec 063 already passes connections to workers), then copy bytes between the TLS
session and that socket. The server's single accept site (`serve.c`) takes these sockets instead of
`accept4`; everything after it (requests, workers, taken connections, held streams, WebSockets, rooms)
sees a plain connection and is unchanged. A failed or slow handshake never reaches the server (FR-004).

- **Mbed TLS server side** (R3): `MBEDTLS_SSL_SRV_C` and RSA key-pair import; the same versions and
  ciphers as the client (FR-003).
- **Renewal** (R4): each terminator checks the files every 10 s (size, mtime, inode) and loads a changed
  pair for new connections; a bad pair is refused with a log record.
- **Warnings** (R5): expiry within 7 days and a group/other-readable key file are log records.
- **std.tcp** (R6): `listen` on a TLS address does the handshake in `accept`, in the program's own
  process, with tcp.c's existing session code turned to the server side.
- **Replay** (R7): `tls()` records its result and the file names (never their bytes); a replay returns
  it without reading the files; the server's requests are recorded decrypted, as today.

| Part | File | What |
|---|---|---|
| TLS | `src/tls_config.h`, `src/tls_crypto_config.h`, `src/tls.c` | server side on; `tls_server_load` (pair, checks), `tls_server_session` (non-blocking handshake), key wiped after use |
| Terminators | `src/tls_front.c` (new) | fork, accept, handshakes, pass sockets, copy loop, reload, limits |
| Server | `src/serve.c` (accept site; listener on a TLS address), `src/serve_workers.c` (terminators end with the server) | |
| TCP | `src/tcp.c` | accept with a server handshake on a TLS listener |
| Library | `std/http.vo` (`tls`), `std/tcp.vo` (doc) | contracts/http-tls.md |
| Replay | `src/replay.c` (an event kind `tls`) | |
| Docs | `docs/reference.md` (the `std.http` row; words cut elsewhere), `site/docs/guide/operating.md` (a section), `docs/security.md`, `CHANGELOG.md`, `docs/roadmap.md` | |
| Tests | `tests/https_serve.py` (new: openssl-made certificates, curl and Python clients), `tests/cases/http/tls_*` (start mistakes, replay) | R8 |

## Technical Context

**Language/Version**: C11 (freestanding, no libc); vo for the library.

**Primary Dependencies**: Mbed TLS 4.1 LTS, already vendored (spec 019); no new third-party code. Its
server side is part of the vendored source.

**Storage**: none.

**Testing**: golden cases for `tls()` results and replay (no network); `tests/https_serve.py` for
handshakes, every server form over HTTPS against curl and Python's `ssl`, renewal under load, broken
handshakes, throughput. Certificates are made at test time with `openssl` (a local authority, a leaf,
an expired one, a mismatched key). `make quick AREA=https_serve` between edits, `make test` once.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64.

**Project Type**: compiler toolchain with its standard library.

**Performance Goals**: kept-connection throughput at least 70% of plain HTTP; at least 300 handshakes
per second per core (SC-004).

**Constraints**: no change without a TLS address (FR-001); the key never leaves the terminators'
TLS memory (FR-008); at most 4 terminators per server with a 16 MiB TLS region and 256 connections each
(the library's allocator makes the region resident: research R2), limits marked `ponytail:`; the
reference within 15,200 tokens (15,197 now: about 12 tokens must be cut); binary size growth measured
and stated.

**Scale/Scope**: about 600 lines of C (terminators 350, TLS 150, accept and tcp 100), 40 of vo, 500 of
Python, 8 golden cases, a guide section.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first, one form | One way to serve TLS: wrap the address with `tls(...)`; every server form takes it unchanged. No option, no configuration file. | Pass |
| II. Machine-readable feedback | No new code: start mistakes are `err` values of `tls()` with fixed texts; R0010 for an ungranted file as for any read. | Pass |
| III. Determinism | `tls()`'s result is recorded; a replay reads no file. Handshakes happen outside the program's process and never reach it; what reaches it is recorded as today. Byte-identical crypto behaviour on three platforms is the vendored library's, already gated by spec 019. | Pass |
| IV. Test-first | Golden cases and `tests/https_serve.py` before the code. | Pass |
| V. Minimal surface, budget | One function; the reference row grows by about 10 tokens, paid for by a cut. Vendored code: no new library, only its server side compiled in (constitution: vendored code under `third_party/`, unmodified). | Pass |
| VI. Backend services | **Operate**: removes the proxy a public vo service needed, with its own configuration and logs outside the program's grants and recordings; renewal without restart; start mistakes as values. **Review**: the certificate files are in the grant and in the code. **Write**: one call. | Pass |
| Workflow: C changes | Zero warnings, `make test`, instrumented and stress runs of the new cases; the gate when the user asks. | Pass (planned) |

Re-checked after Phase 1: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/083-https-serving/
├── plan.md
├── research.md          # R1–R8
├── data-model.md
├── quickstart.md
├── contracts/
│   └── http-tls.md
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
src/tls_front.c (new), src/tls.c, src/tls_config.h, src/tls_crypto_config.h, src/serve.c,
src/serve_workers.c, src/tcp.c, src/replay.c, src/vo.h
std/http.vo, std/tcp.vo
docs/reference.md, site/docs/guide/operating.md, docs/security.md, CHANGELOG.md, docs/roadmap.md
tests/https_serve.py (new), tests/cases/http/tls_* (new)
```

**Structure Decision**: one new C file for the terminators; the TLS calls stay in `src/tls.c` (spec
019's rule: every call into the library is in that file).

## Order of work

1. Certificates made by the test script; golden cases and `tests/https_serve.py` written and failing.
2. TLS server side compiled; `tls_server_load` and `http.tls()` with every start mistake.
3. Terminators and the accept site: `serve`, then `serve_workers` and std.web, held streams, WebSockets.
4. Renewal and warnings; broken and slow handshakes; limits.
5. std.tcp; recording and replay.
6. Throughput and handshake rate; docs and the budget; ARM64 and RISC-V; `make test`; results.

## Complexity Tracking

| Added | Why the simpler way was rejected |
|---|---|
| Terminator processes beside the server | TLS inside the server's own loop would need every path that touches a connection's socket to go through a TLS session: reading requests, writing responses, a connection taken by a worker (spec 063 passes the socket itself to another process, which cannot carry TLS state), held streams writing many sockets at once (spec 070), WebSocket conversations reading them (spec 071), rooms (spec 073). Terminating beside it keeps all of that unchanged and keeps the private key out of the process that runs the program's handlers. |
| An address string carrying the TLS pair (`tls()` returns it) | Changing the signature of every server function (about ten, plus std.web's) would break programs and grow the reference; a separate "use TLS" call before serving would be hidden state. |
| Renewal by checking files every 10 s | inotify would wake at once, but is another kernel interface and fd per terminator; 10 s is well inside FR-009's 60 s. |
