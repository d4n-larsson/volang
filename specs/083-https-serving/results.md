# Results: Serving over HTTPS

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

`http.tls(address, certificate_file, key_file)` reads and checks a pair under the caller's `file.read`
grant and returns `"tls:N:ADDRESS"`, which every server form and `tcp.listen` take as their address. An
HTTP server on such an address forks terminator processes (`src/tls_front.c`, named `vo-tls`): they
accept, run the handshakes, and pass the server one end of a socket pair per connection, then copy
bytes both ways; the server's accept site takes those sockets, and everything after it is unchanged.
std.tcp handshakes in `accept`, in the program's process. The vendored Mbed TLS 4.1.2 gained its two
server files (`ssl_tls12_server.c`, `ssl_tls13_server.c`, re-vendored with `tools/vendor_mbedtls.sh` from
the same checksummed release; no other file changed), `MBEDTLS_SSL_SRV_C` and RSA key import.

## Measured

| Criterion | Result |
|---|---|
| SC-001 every form | `tests/https_serve.py` `serve`: `http.serve`, `serve_workers` (4), `web.serve_app`, `serve_app_background` over TLS 1.3, TLS 1.2 and curl give the status, headers (but `Date`) and body of the same program over plain HTTP; an event stream (3 events) and a WebSocket (3 echoes) over TLS; terminators per server = min(workers, CPUs, 4), none from the background process; a `vo build` executable serves TLS. |
| SC-002 start mistakes, no key bytes | `tls_mistakes`: 8 of 8 distinct errs (unreadable, not a certificate, not a key, encrypted, P-521 key type, mismatch, expired, not yet valid) and R0010 outside the grant (`tls_grant`); `secret`: no 9-byte window of the key (DER or PEM) in the stdout, stderr, recording or trace of 1,000 TLS server runs (20 with `--quick`). |
| SC-003 renewal | `renew`: 50 clients on new connections; the pair replaced: the new certificate served within the 10 s check, no failed request; half a PEM file: `tls_reload_refused`, the old pair kept; a good pair again: `tls_reloaded`. |
| SC-004 speed | kept connections over TLS 78% of plain HTTP (4,839 against 6,175 requests per second, `serve_workers` 4, Python clients). Handshakes per terminator CPU-second: 301 with an ECDSA P-256 key (8 `openssl s_time` clients, 1,390 per second over 4 terminators), 79 with RSA-2048: the target is met with ECDSA only (the library runs without assembly; RSA signing dominates). The guide recommends ECDSA for the server's own key. Each terminator's resident memory under load: 14 MiB. |
| SC-005 broken handshakes | `refuse`: plain HTTP to the TLS port gets no response; TLS 1.1 and a non-forward-secret cipher are refused; with 200 idle TCP connections open, 100 requests each answered within 1 s. |
| SC-006 | A recorded TLS server replays to its output with `certs/` removed; the reference is 15,199 of 15,200 tokens; 534 doc examples, 0 failures; `make test`: 1,621 and 310 golden cases pass and every script but `held_ws.py`, which fails one or two close-code checks under the suite's load, as the previous commit does under the same load (measured: 3, 1 and a broken pipe for the previous commit; 3, 1, 1 for this one, with all CPUs busy); alone it passes 3 of 3. The new cases and every `https_serve.py` group pass on ARM64 and RISC-V under qemu, under the instrumented build (no sanitizer report from the terminators) and under GC stress. |

## Golden cases

`tests/cases/http/tls_mistakes/` (step), `tls_grant`, `tls_bad_address`, `tls_replay/` (step: replayed with the
files removed; then against the program changed to skip `tls()`: the replay prints the new program's output
with the note "the program differs from the recorded one"; the unused `tls` event is not reported). Seven
recordings of programs importing std.http changed their `fingerprint` line only (the fingerprint covers
std/http.vo, as at every earlier change to it). `tests/https_serve.py`: 7 groups, 23 checks.

## Decided while implementing

- **The key in the server's own process**: `tls()` parses the pair in the program; once a server starts its
  terminators, the program frees its copy (`tls_pair_free`), before workers are forked, so only the
  terminators hold it. A std.tcp server keeps it (it handshakes itself).
- **128 connections per terminator, 8 MiB of TLS memory**: terminators inherit the program's TLS region
  (`TLS_ARENA`, 8 MiB) rather than a new 16 MiB one (research R2): a fresh region would mean re-initialising
  the library after fork. Marked `ponytail:` with the way up.
- **The pair files are read outside the collector** (`perm_begin`): `read_whole_fd` gives a plain pointer the
  collector cannot see; GC stress at interval 1 showed the certificate text collected while the key was read.
- **No client certificates without the token**: the server keeps the library's default authentication mode
  instead of naming `MBEDTLS_SSL_VERIFY_NONE`, which `make test` forbids in `src/tls.c` (spec 019's guard).
- **A local variable `tls` in std/http.vo** was renamed `secure` (a module item and a local may not share a
  name); `http.tls` is at the end of the file so no golden trace's line numbers move.
- **std.tcp `accept` writes pending output before it waits**: a program that prints that it listens and then
  accepts showed nothing until later (found by `https_serve.py`'s TCP check).
- **Chrome and P-256 CAs**: Chrome announced (2026-12-03) it plans to stop trusting chains with a P-256 CA key
  from March 2027; the server's own key is not affected. The guide's advice (ECDSA P-256 for the server's
  key) says so.

## Not done

- `make gate` (T039): to be run when the user asks.
