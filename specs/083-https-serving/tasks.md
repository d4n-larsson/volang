---

description: "Task list for vo-lang spec 083: Serving over HTTPS"
---

# Tasks: Serving over HTTPS

**Input**: Design documents from `specs/083-https-serving/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R8), data-model.md, contracts/http-tls.md,
quickstart.md

**Tests**: REQUIRED (constitution IV). Each story's golden cases and its group in
`tests/https_serve.py` land first and fail before its code.

**Organization**:
- Setup: fixtures, the test script, the quick area.
- Foundational: the TLS library's server side and `tls_server_load`; every story needs them.
- US2 (P1) start mistakes first (it is `tls()` itself), then US1 (P1) serving, US3 (P1) renewal, US5 (P1)
  recording, US4 (P2) std.tcp, US6 (P2) docs.
- Polish: speed, three architectures, stress, `make test`, results.

## Conventions

- **Surface**: exactly contracts/http-tls.md: `export fn tls(address: str, certificate_file: str,
  key_file: str) -> result[str] uses file.read` in `std/http.vo`, returning `"tls:N:ADDRESS"`. Err texts:
  data-model.md's "Start mistakes" table, verbatim. Log records: data-model.md's table, verbatim.
  Decisions: research.md R1–R8.
- **Every call into Mbed TLS stays in `src/tls.c`** (spec 019's rule). `src/tls_front.c` (the
  terminators) calls `tls.c` functions, never the library.
- **Fixtures**: `tests/tls/certs/` (spec 019): `a.test.pem`/`.key` (RSA chain for 127.0.0.1, valid to
  2120), `a.test-ecdsa.*` (P-256), `expired.*` (2020–2021), `future.*` (from 2100), `b.test.key` (a key of
  another pair: the mismatch), `test-ca.pem` (what clients trust). New: `encrypted.key` (T001).
- **Golden cases** in `tests/cases/http/` named `tls_*`; step cases as `tests/cases/https_steps/` lays
  them out (`main.vo`, `steps`, `expected/`, fixture files copied into the case directory).
- **Live checks** in `tests/https_serve.py`: servers on free ports other than 8080 (kvittra holds it),
  clients `curl --cacert tests/tls/certs/test-ca.pem` and Python `ssl` with that CA; every run with
  `--timeout` and a subprocess deadline. Helpers like `tests/workers.py`'s (`case`, `SLOW`, `EMULATED`).
- Between edits: `make quick AREA=https_serve`. Once at the end: `make test`. Never two suites at once.
- **No existing golden case may change.**

---

## Phase 1: Setup

- [X] T001 Make `tests/tls/certs/encrypted.key` once: `openssl pkey -in tests/tls/certs/a.test.key
  -aes256 -passout pass:vo-test -out tests/tls/certs/encrypted.key`; add a line for it to the docstring
  of `tests/tls/make_certs.py` ("encrypted.key: a.test.key under a passphrase, made with openssl, spec
  083").
- [X] T002 [P] Add an area to `tools/quick.sh`: `https_serve) echo "http https https_steps serve
  serve_concurrent replay" ;; # spec 083` and its script line `https_serve) printf '%s\n' ref_examples.py
  doc_conformance.py "https_serve.py --quick" ;;`, and map `src/tls_front.c|tests/https_serve.py` to it
  in the file-to-area table. Add `"https_serve.py --quick"` to the `make test` script list in `Makefile`
  after `https_interop.py` (or beside it).
- [X] T003 [P] Create `tests/https_serve.py` with its docstring (groups `serve`, `refuse`, `renew`,
  `warn`, `secret`, `speed`, `tcp`; `--quick` runs every group with fewer repetitions), helpers
  (`server(d, source, args)` writes `main.vo`, copies the fixtures into `d/certs/`, starts `bin/vo run`
  on a free port and waits until it accepts; `curl(url, *opts)`; `py_get(url, ...)` with `ssl` and the
  test CA, returning status, headers, body and the peer certificate's `notAfter`), `GROUPS`, `main()`.

---

## Phase 2: Foundational

- [X] T004 `src/tls_config.h`: add `#define MBEDTLS_SSL_SRV_C` (keep the comment saying what the config
  is: now "a TLS 1.2/1.3 client and server"). `src/tls_crypto_config.h`: add `#define
  PSA_WANT_KEY_TYPE_RSA_KEY_PAIR_IMPORT 1` beside the RSA key pair line. Build; record the binary size
  before and after in a note for results.md.
- [X] T005 `src/tls.c`: `typedef struct TlsPair` (parsed chain `mbedtls_x509_crt`, parsed key
  `mbedtls_pk_context`, `not_after` as a day number, the two paths, the two files' size, mtime and inode)
  and `Str *tls_server_load(TlsPair *p, Str *cert_text, Str *key_text, Str *cert_path, Str *key_path)`
  returning 0 on success or the err text, checks in research R3's order with data-model.md's texts
  verbatim; wipe `key_text`'s bytes with `mbedtls_platform_zeroize` before returning in every case.
  Declare in `src/vo.h`.

**Checkpoint**: `make` with zero warnings; `make quick AREA=http` unchanged.

---

## Phase 3: User Story 2 - Mistakes are found at start (P1)

**Goal**: `http.tls()` reads, checks and registers a pair; every mistake is its err.

**Independent Test**: `tests/cases/http/tls_mistakes/`.

### Tests for User Story 2

- [X] T006 [P] [US2] Step case `tests/cases/http/tls_mistakes/` (copies of `a.test.pem`, `a.test.key`,
  `b.test.key`, `expired.pem`, `expired.key`, `future.pem`, `future.key`, `encrypted.key`, and a
  `notes.txt` holding text): `main.vo` (`uses console, file.read("./")`) calls `http.tls("8443", C, K)`
  for each mistake and prints the result: missing file, `notes.txt` as the certificate, `notes.txt` as the
  key, `encrypted.key`, `a.test.pem` with `b.test.key`, `expired`, `future`, then the good pair (prints
  `ok tls:1:8443`). Expected texts from data-model.md.
- [X] T007 [P] [US2] Golden case `tests/cases/http/tls_grant.vo` + `.err` + `.code` (70): `tls()` with a
  file outside the caller's `file.read` scope stops with R0010, as any read.
- [X] T008 [P] [US2] Golden case `tests/cases/http/tls_bad_address.vo` + `.out` + `.code`:
  `http.serve("tls:9:8000", handler)` returns `err("not a TLS address from tls()")` without listening.
- [X] T009 [US2] `tests/https_serve.py` group `warn`: a key file with mode 0644 gives a
  `tls_key_readable` record (mode in it) on stderr; a leaf expiring in 3 days (made with `openssl` at test
  time, signed by a fresh CA) gives `tls_expiring` with its date.

### Implementation for User Story 2

- [X] T010 [US2] `src/tls.c`: a table of loaded pairs (at most 16 per process; the 17th `tls()` is
  `err("at most 16 TLS pairs per program")`), `long tls_server_add(TlsPair *p)` returning N, `TlsPair
  *tls_server_pair(long n)`. A new builtin `__tls_load(address, cert_path, key_path)`, registered
  at every point a builtin needs: `B_TLS_LOAD` in `src/vo.h` (132) with `B_LAST` moved to it; its name
  appended to `builtin_names` in `src/check_expr.c` (with its signature where `__serve_listen`'s is);
  `BU_TLS_LOAD` in `src/rt_call.c`'s enum, added to its `_Static_assert` chain and dispatched to
  `rt_tls_load`; `[B_TLS_LOAD] = EF_FREAD` in `src/check_effects.c`'s `builtin_effects`. It reads both files through `rt_open_file(EF_FREAD, ...)`
  (so the grant and R0010 apply), calls `tls_server_load`, writes the warnings of research R5 through
  `rt_log_write`, and returns `ok("tls:N:" + address)` or the err. The 16-pair limit gets a `ponytail:`
  comment (the ceiling and the way up).
- [X] T011 [US2] `std/http.vo`: `tls()` with the contract's doc comment and example, over `__tls_load`.
- [X] T012 [US2] `src/serve.c` `rt_serve_listen` and `src/tcp.c`'s listen: an address starting `tls:`
  is split into N and ADDRESS; an unknown N is `err("not a TLS address from tls()")`; the grant check
  (`io_serve_listen` in `src/replay.c`, and tcp's) uses ADDRESS.
- [X] T013 [US2] Run `tests/run.sh tests/cases/http` and `python3 tests/steps.py tests/cases/http/tls_mistakes`;
  accept T006–T008 after reading them; `python3 tests/https_serve.py --group warn`.

---

## Phase 4: User Story 1 - A server that answers HTTPS (P1) 🎯 MVP

**Goal**: every HTTP server form serves TLS through terminators.

**Independent Test**: `tests/https_serve.py --group serve` and `--group refuse`.

### Tests for User Story 1

- [X] T014 [US1] `tests/https_serve.py` group `serve`: for `serve`, `serve_workers` (4 workers),
  `web.serve_app`, a held SSE stream (`serve_app_held` or `sse` publish) and a WebSocket conversation
  (`ws_accept`): a TLS server and a plain one run the same program; curl and Python `ssl` (TLS 1.3, then
  TLS 1.2 forced) get byte-identical responses (bodies and status; headers but `Date`); an SSE stream
  delivers 3 events; a WebSocket echoes 3 messages (a minimal client written in the script, about 20 lines: the upgrade
  request as `tests/held_ws.py` sends it at its line 495, then masked text frames, opcode 0x81 with a
  4-byte mask, and unmasked frames read back), over `ssl` (SC-001). Also `web.serve_app_background`: it
  answers over TLS, and the server's process tree (`/proc/PID/task/PID/children`, recursively) holds
  exactly T terminators, none started by the background process.
- [X] T015 [US1] Group `refuse`: plain HTTP to the TLS port, a TLS 1.1-only client, a TLS 1.2 client offering only
  `AES128-SHA256` (not forward-secret), and 200 connections
  that open TCP and never send a byte, all at once; meanwhile 100 normal requests each answer within 1 s
  (× `SLOW`) and the server's workers count (from the request log records) shows none was used by the
  broken ones (SC-005).

### Implementation for User Story 1

- [X] T016 [US1] `src/tls.c`: the server-side session in non-blocking mode: `void *tls_accept_start(long
  fd, TlsPair *p, int alpn_http)` (a config for the pair, endpoint server, the client's versions and
  ciphers, ALPN `http/1.1` when `alpn_http`), `int tls_accept_step(void *s)` (1 done, 0 wants more —
  with `tls_want_write(s)` saying which direction —, -1 failed), and the existing `tls_read`, `tls_write`,
  `tls_close` working on such sessions in non-blocking mode (return -11 for "would block" as `sys_read`
  does). Declare in `src/vo.h`.
- [X] T017 [US1] `src/tls_front.c` (new): `long tls_front_start(long listener, TlsPair *p, long count)`
  forks `count` terminators (each: `sys_die_with_parent`, `term_forget`, `workers_forget`, closes what is
  not theirs) and returns the server's receiving end of a `SOCK_DGRAM` `socketpair` (close-on-exec,
  non-blocking). A terminator's loop (`ppoll` on the listener and every connection, both directions):
  accept up to the limit of research R2 (256 per terminator), handshake with a 10 s limit (`READ_MS`), then a
  `SOCK_STREAM` socketpair: one end sent with `SCM_RIGHTS` (move `sw_send_fd` from `src/serve_workers.c`
  into a shared helper in `src/sys.c`, used by both), the other kept; copy TLS→plain and plain→TLS with
  per-direction 64 KiB buffers, closing the other side on EOF or error (`close_notify` to the client).
  Its TLS memory region: 16 MiB (research R2: the allocator makes it resident), set before its first
  session. The 256-connection cap, the 16 MiB region and the 4-terminator cap each get a `ponytail:`
  comment naming the ceiling and the way up (constitution V).
- [X] T018 [US1] `src/serve.c`: a server whose listener came from a TLS address calls
  `tls_front_start(listener, pair, T)` once (T per research R2: min(the worker count from
  `src/serve_workers.c` or 1, online CPUs from `sched_getaffinity`, 4)), closes its own copy of the
  TCP listener, and at its single accept site (`SYS_accept4`, near line 622) receives one socket with
  `recvmsg` (`SCM_RIGHTS`) from the datagram end instead, in a loop until none is waiting. Terminators
  are ended (SIGKILL, waited for) where the server stops (`src/serve.c` at its stop, and
  `src/serve_workers.c`'s teardown path).
- [X] T019 [US1] Run `--group serve`, `--group refuse`, and the `serve`, `serve_concurrent`,
  `serve_workers_steps`, `held`, `held_ws`, `rooms` cases (no change without TLS).

**Checkpoint**: the quickstart's server sections behave as written.

---

## Phase 5: User Story 3 - Renewing without a restart (P1)

**Independent Test**: `--group renew`.

### Tests for User Story 3

- [X] T020 [US3] Group `renew`: 50 clients send requests in a loop over new connections; the pair files
  are replaced (written to a temporary name and renamed over) with a second pair made by `openssl` at test
  time; within 60 s new connections present the new certificate (`notAfter` differs), and no client
  request failed. Then a broken replacement (half a PEM file): a `tls_reload_refused` record, and the
  second pair still served. Then a third good pair: served (`tls_reloaded`).

### Implementation for User Story 3

- [X] T021 [US3] `src/tls_front.c`: every 10 s, `statx` both paths (size, mtime, inode); on a change, read
  both files (raw `openat`/`read`: the paths were granted at `tls()`) and `tls_server_load` into a new
  `TlsPair`; good → new handshakes use it, sessions keep theirs, the old pair is freed when its last
  session ends; bad → keep the old. The first terminator (index 0) writes `tls_reloaded` /
  `tls_reload_refused` / `tls_expiring` (at most daily) with `rt_log_write`.
- [X] T022 [US3] Run `--group renew` and `--group warn`.

---

## Phase 6: User Story 5 - Recorded, replayed, tested (P1)

### Tests for User Story 5

- [X] T023 [P] [US5] Step case `tests/cases/http/tls_replay/` (copies of `a.test.pem` and `a.test.key`):
  `main.vo` calls `tls("8443", "a.test.pem", "a.test.key")`, prints the result and returns (no server:
  a golden case has no client); `steps`: `vo run --record r.jsonl main.vo`, `rm a.test.pem a.test.key`,
  `vo replay r.jsonl`; then `cp plain.vo main.vo` (the case's second program, the same without `tls()`) and replay again:
  the replay notes the difference (the `tls` event unused); `expected/` holds the three outputs as they
  come, and results.md says which note it is. (Replaying a served TLS run is T024's.)
- [X] T024 [US5] `tests/https_serve.py` group `secret`: 1,000 runs (100 with `--quick`) of a TLS server
  answering 3 requests, with `--record` and `--trace`, and the start mistakes of T006; no output, log,
  trace or recording contains any 9-byte window of the key file's DER bytes or PEM text (SC-002). Also a
  recorded TLS server run (3 curl requests) replays to the same output with `certs/` removed (SC-006).

### Implementation for User Story 5

- [X] T025 [US5] `src/vo.h`: `EVK_TLS (47)`, `EVK_LAST (47)`; `src/replay.c`: `ev_names` `"tls"`,
  `d_table` `"loads the TLS pair `$1`"`, `n_table` `"a TLS pair `$1`"`, and its parse rule beside
  `EVK_TERMINAL`'s (a name, a value). `__tls_load` records both paths as the name (`CERT KEY`) and the result
  text (`ok tls:N:ADDRESS` or `err TEXT`) as the value; in a replay it returns that without reading files,
  and a replayed server that gets a `tls:N:` address registers N without a pair (it opens no listener).
- [X] T026 [US5] Run the case, `--group secret`; accept T023.

---

## Phase 7: User Story 4 - TCP servers over TLS (P2)

### Tests for User Story 4

- [X] T027 [US4] `tests/https_serve.py` group `tcp`: a std.tcp echo server on a `tls()` address answers a
  Python `ssl` client; a client that sends plain bytes gets nothing and the next TLS client is answered;
  the failed accept printed `err tls(...)`.

### Implementation for User Story 4

- [X] T028 [US4] `src/tcp.c`: a listener entry remembers its pair N; `accept` on it starts
  `tls_accept_start` on the accepted fd and steps it within the accept's `timeout_ms`, then the entry's
  session is the server session (its `tls` field); failure closes the fd and returns `err(tls(reason))`
  (`TcpError.tls`). `std/tcp.vo`: `listen`'s doc comment names `http.tls` for TLS listeners.
- [X] T029 [US4] Run `--group tcp` and `tests/cases/tcp`.

---

## Phase 8: User Story 6 - Documented, within budget (P2)

- [X] T030 [US6] `docs/reference.md`: the `std.http` row gains `` `tls(address, cert, key)` (file.read):
  HTTPS for any server `` after the servers; run `python3 tests/ref_examples.py` and cut words elsewhere
  until within 15,200 tokens; name the cuts in the commit.
- [X] T031 [P] [US6] `site/docs/guide/operating.md`: a section "Serving HTTPS": the quickstart's openssl
  commands for a local test, `tls()` with `serve_app`, the grant it needs, renewal by replacing the files,
  the log records, and when a proxy in front is still the better choice (many services on one address, a
  platform that terminates TLS). No development material.
- [X] T032 [P] [US6] `docs/security.md`: what serving TLS protects (traffic between clients and the
  service), what it does not (the key on disk: its file mode warning; no client certificates), and that
  handshakes run outside the program's process.
- [X] T033 [US6] `python3 tests/doc_conformance.py`, `python3 tests/site_examples.py`, `make site-check`;
  `CHANGELOG.md` under `## Unreleased`; `docs/roadmap.md`: a status row for 083, the "Serving over HTTPS"
  gap row removed.

---

## Phase 9: Polish & cross-cutting

- [X] T034 `tests/https_serve.py` group `speed`: kept-connection requests per second over TLS vs plain
  for `serve_workers` with 4 workers (at least 70%), and new-connection handshakes per second per
  terminator core (at least 300) (SC-004); each terminator's resident memory (`/proc/PID/status` VmRSS)
  under load, stated in results; reported always, checked on x86-64 outside emulation. Also a
  `vo build` executable of a TLS server answers curl (spec 034).
- [X] T035 `make lint`; zero warnings; the instrumented build passes the new cases and `--group serve`,
  `--group refuse`, `--group secret` (one group per call).
- [X] T036 `tests/run.sh --stress 1 tests/cases/http tests/cases/serve`.
- [X] T037 ARM64 and RISC-V under qemu: the new cases and `tests/https_serve.py --quick` with `VO_BIN`
  set to the cross build.
- [X] T038 `make test` once.
- [ ] T039 `make gate`, after asking the user. (Skipped on 2026-12-09 at the user's word; the instrumented build,
  GC stress and qemu ARM64/RISC-V passed the new cases and `tests/https_serve.py`.)
- [X] T040 `specs/083-https-serving/results.md` (SC-001–SC-006 measured, binary size change, cases
  added, files changed outside the plan) and the spec's status set to Implemented.

---

## Dependencies & execution order

- Setup (T001–T003) and Foundational (T004–T005) block everything.
- US2 (T006–T013) before US1: serving needs a registered pair.
- US1 (T014–T019) before US3 (T020–T022): renewal lives in the terminators.
- US5 (T023–T026) after US2; its replay of a served run (T024's second part) after US1.
- US4 (T027–T029) after T016 (the server session).
- US6 after the surface is complete. Polish last; T038 is the only full suite run, T039 asked first.

## Parallel examples

- Setup: T002 and T003 together after T001.
- US2 tests: T006, T007, T008 together; T009 alone.
- US6: T031 and T032 together, then T030 and T033.

## Implementation strategy

- **MVP**: Setup, Foundational, US2 and US1: an HTTPS server that refuses bad files at start.
- Then US3 (renewal: needed before anyone relies on it), US5 (replay and the secret check; required
  before release), US4 (TCP), US6 (docs).
- Commit after each story with its cases passing.
