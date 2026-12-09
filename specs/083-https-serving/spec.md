# Feature Specification: Serving over HTTPS

**Feature Branch**: `083-https-serving`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released)

**Input**: roadmap gap "Serving over HTTPS": "`std.http.serve` answers plain HTTP only; a public server
needs a proxy in front. Spec 019 follow-up: certificate and key under the program's grants." Spec 019
vendored a TLS implementation for the client (TLS 1.3 and 1.2, verified certificates, `--ca-file`) and
left serving out of scope. The gap applies to every server form: `serve`, `serve_workers`, std.web's
`serve_app` (and its `_background` and `_held` forms), held streams (server-sent events), WebSocket
conversations, and std.tcp's `listen`/`accept`.

Background: a vo service that must be reached over the internet today needs a second program in front
of it (nginx, Caddy, a cloud load balancer) to accept HTTPS and pass plain HTTP on. That program has its
own configuration, its own failure modes and its own logs, outside what the vo program's grants, review
record and recordings show; between it and the service, traffic travels unencrypted. For a small
service (a webhook receiver, an internal API on a private network that still requires encryption, an
agent-written tool on one machine) the proxy is most of the operational work.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A server that answers HTTPS (Priority: P1)

A developer gives a server a certificate chain and a private key, from files the program is granted to
read, and it answers HTTPS on its address. Everything a handler sees and does is as with plain HTTP.

**Why this priority**: it is the gap.

**Independent Test**: a server given a test certificate answers a request from a client that trusts
that certificate's authority, with the same response a plain-HTTP server gives; a client that does not
trust it refuses the connection.

**Acceptance Scenarios**:

1. **Given** a certificate chain file and a private key file inside the program's file-reading grant,
   **When** a server starts with them on an address inside its serving grant, **Then** it answers
   HTTPS requests there, and handlers receive the same requests as over plain HTTP.
2. **Given** each server form (`serve`, `serve_workers`, `serve_app` and its forms, held streams,
   WebSocket conversations), **When** started with a certificate, **Then** it works over HTTPS as it
   does over HTTP: responses, streaming responses, server-sent events and WebSocket conversations.
3. **Given** a plain-HTTP request to an HTTPS server's address, **When** it arrives, **Then** the
   connection is closed without a response and without disturbing other connections.
4. **Given** a client that offers only versions or algorithms below what spec 019 accepts (SSL 3, TLS
   1.0, TLS 1.1, unauthenticated or non-forward-secret ciphers), **When** it connects, **Then** the
   handshake fails and the server goes on.
5. **Given** a server without a certificate, **When** started, **Then** it is the plain-HTTP server of
   today, unchanged.

---

### User Story 2 - Mistakes are found at start, never later (Priority: P1)

A developer or operator who gives the wrong files learns it when the server starts, with an error
value that says what is wrong, and the private key is never shown anywhere.

**Why this priority**: a server that starts and then fails every handshake looks healthy to its
supervisor and fails every user.

**Independent Test**: starting with a missing file, a key that does not match the certificate, an
expired certificate, a certificate that is not yet valid, an encrypted key, and a file that is not a
certificate gives one distinct error value each, before the address is opened; a file outside the grant
stops the program with R0010, as any read does.

**Acceptance Scenarios**:

1. **Given** a file that cannot be read or is not in a certificate or key format, **When** the server
   starts, **Then** it returns an error value naming the file and the problem, and no address is
   opened. A file outside the program's grant stops it with R0010 before anything is read, as every read
   does.
2. **Given** a private key that does not belong to the certificate, **When** the server starts,
   **Then** the error value says so.
3. **Given** a certificate outside its validity period at start, **When** the server starts, **Then**
   the error value says expired (or not yet valid) with the date.
4. **Given** any error, log record, trace, recording or runtime error report, **When** produced,
   **Then** it never contains any part of the private key.

---

### User Story 3 - Renewing the certificate without a restart (Priority: P1)

An operator replaces the certificate and key files (as automated renewal does every 60 to 90 days), and
the running server uses the new ones for new connections without being restarted.

**Why this priority**: certificates from public authorities are short-lived; a server that must be
restarted to renew is a scheduled outage, and one that is forgotten serves an expired certificate.

**Independent Test**: while a server runs, its files are replaced by a second valid pair; within 60
seconds new connections see the new certificate, connections in progress finish, and no request fails.

**Acceptance Scenarios**:

1. **Given** a running server, **When** its certificate and key files are replaced by a valid matching
   pair, **Then** new connections present the new certificate within 60 seconds, and connections
   already open are not interrupted.
2. **Given** a replacement that is invalid (a mismatched key, a broken file, a half-written file),
   **When** the server notices it, **Then** it keeps the certificate it has, writes a log record saying
   why the new one was refused, and tries again when the files change again.
3. **Given** a certificate that will expire within 7 days, **When** the server starts or reloads it,
   **Then** it writes a warning log record with the date, once a day while it lasts.

---

### User Story 4 - TCP servers over TLS (Priority: P2)

A developer writing a server for another protocol over TCP (std.tcp `listen`/`accept`) accepts TLS
connections with the same certificate rules.

**Why this priority**: fewer programs need it than HTTPS; it shares everything with story 1.

**Independent Test**: a TLS echo server built on std.tcp answers a TLS client that trusts its
authority.

**Acceptance Scenarios**:

1. **Given** a listener created with a certificate, **When** a connection is accepted, **Then** reads
   and writes on it are encrypted, as `connect_tls` connections are on the client side.
2. **Given** a client whose handshake fails, **When** accepting, **Then** the accept gives an error
   value for that connection and the listener goes on.

---

### User Story 5 - Recorded, replayed, tested (Priority: P1)

A recorded run of an HTTPS server replays without the certificate, the key or a network, and the
documentation shows how to test one.

**Why this priority**: vo's promise; and the private key must not travel with recordings.

**Independent Test**: a recorded HTTPS server run replays on a machine without the key files to the
same output and exit status.

**Acceptance Scenarios**:

1. **Given** `vo run --record` of an HTTPS server, **When** recorded, **Then** the recording holds the
   requests and responses as the handlers saw them (decrypted) and which certificate files were loaded,
   and no key material.
2. **Given** that recording, **When** replayed, **Then** the program's output and status are those of
   the recorded run, without reading the certificate or key files.
3. **Given** the guide, **When** read, **Then** it shows how to make a certificate for local testing and
   how a test client trusts it (`--ca-file`, spec 019).

---

### User Story 6 - Documented, within budget (Priority: P2)

**Acceptance Scenarios**:

1. **Given** the reference, **When** read, **Then** it says how to serve HTTPS within its token budget.
2. **Given** the guide's operating page, **When** read, **Then** it shows serving HTTPS with renewal,
   and when a proxy in front is still the better choice.
3. **Given** `docs/security.md`, **When** read, **Then** it describes what serving TLS protects and what
   it does not (client certificates, key storage on disk).

### Edge Cases

- The key file readable by other users: the server starts and writes a warning log record naming the
  file's permissions (refusing would break common deployments).
- An encrypted (passphrase-protected) key: an error value at start saying it is encrypted; passphrases
  are not supported.
- A certificate chain file holding the leaf only: served as given (clients may fail to build a chain);
  the documentation says to give the full chain.
- RSA and ECDSA keys (P-256, P-384) are accepted; others are an error value at start.
- A client that opens a connection and never finishes the handshake: the handshake has the same time
  limit as reading a request, and it does not hold a worker.
- Thousands of handshakes at once (a burst or an attack): they are limited like connections are today;
  the server stays responsive to completed connections.
- Server name indication: one certificate per server; a client asking for another name gets it anyway
  (and its own verification decides).
- HTTP/2: not offered; clients use HTTP/1.1 over TLS.
- Serving HTTP and HTTPS from one program: not in this version (one server per program, as today); a
  redirect from HTTP to HTTPS needs a second program or the platform in front.
- Replaying a recording of an HTTPS run where the program was changed to plain HTTP (or the reverse):
  the replay notes the difference as it notes other changes.
- Under `vo test`, a server is not started (as today): handlers are tested directly; HTTPS changes
  nothing there.

## Requirements *(mandatory)*

### Functional Requirements

**Serving**

- **FR-001**: Every server form (`serve`, `serve_workers`, std.web's `serve_app` and its forms, held
  streams, WebSocket conversations) MUST be able to serve over TLS when given a certificate chain and a
  private key; without them it MUST behave exactly as today.
- **FR-002**: Handlers MUST see the same requests and produce the same responses over TLS as over
  plain HTTP, including streaming responses, server-sent events and WebSocket conversations.
- **FR-003**: The server MUST accept TLS 1.3 and TLS 1.2 with the same forward-secret, authenticated
  ciphers spec 019 accepts for the client, and nothing weaker.
- **FR-004**: A connection that is not TLS, or whose handshake fails or times out, MUST be closed
  without affecting other connections, without a handler being called, and without holding a worker.
- **FR-005**: std.tcp MUST be able to accept TLS connections on a listener given a certificate.

**Certificates and grants**

- **FR-006**: The certificate chain and the private key MUST be read from files named by the program,
  under its `file.read` grant; the address stays under its `serve` grant.
- **FR-007**: At start, an unreadable file, a file that is not a certificate, a file that is not a
  private key, an encrypted key, an unsupported key type, a key that does not match the certificate, and
  a certificate that has expired or is not yet valid MUST each give a distinct error value naming the
  file and the problem, before any address is opened. A file outside the `file.read` grant MUST stop
  the program with R0010, as any read outside it does.
- **FR-008**: No error value, log record, trace, recording, runtime error report or output MUST contain
  any part of the private key.
- **FR-009**: When the files change, the server MUST load the new pair for new connections within 60
  seconds without interrupting open ones; an invalid new pair MUST be refused with a log record and the
  old pair kept.
- **FR-010**: A certificate expiring within 7 days MUST produce a warning log record at start and at
  most once a day after; a key file readable by other users MUST produce a warning log record at start.

**Determinism, tests, cost**

- **FR-011**: `vo run --record` MUST record decrypted requests and responses and the certificate files'
  names, never key material; `vo replay` MUST reproduce the run without the files, the key or the
  network.
- **FR-012**: Serving over TLS MUST NOT need any new effect: `serve` for the address, `file.read` for the
  files.
- **FR-013**: The feature MUST work on x86-64, ARM64 and RISC-V, with the same behaviour.
- **FR-014**: Every new exported item MUST have a doc comment with an example that runs; the reference
  MUST stay within 15,200 tokens; the guide and `docs/security.md` are updated.

### Key Entities

- **Server certificate**: a certificate chain and its private key, read from two files, with the
  validity period and names of the leaf certificate.
- **TLS server**: any server form given a server certificate.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: Every server form answers over HTTPS a client that trusts the test authority (curl and
  Python's TLS client, TLS 1.3 and 1.2), and the responses are byte-identical to the same server over
  plain HTTP.
- **SC-002**: Each of the start mistakes of FR-007 gives its own error value, 8 of 8 (and R0010 for an
  ungranted file), with no address opened; none of the outputs of 1,000 runs (errors, logs, traces, recordings) contains a byte sequence
  of the private key longer than 8 bytes.
- **SC-003**: A certificate replaced while 50 clients send requests continuously is in use for new
  connections within 60 seconds, and none of their requests fails.
- **SC-004**: With keep-alive connections, a server's requests per second over TLS are at least 70% of
  the same server over plain HTTP; new connections complete at least 300 handshakes per second per core
  on the development machine.
- **SC-005**: 200 slow or broken handshakes at once (never finishing, plain HTTP, old versions) leave
  the server answering completed connections within its usual latency, and no worker is held by them.
- **SC-006**: A recording of an HTTPS server replays to the same output and status on a machine without
  the key; the reference stays within its budget; the full suite passes on x86-64 and the new cases on
  ARM64 and RISC-V.

## Assumptions

- **Files, not command-line options**: the program names its certificate and key files, as it names
  other files it reads, so the grant shows them and a reviewer sees them (unlike `--ca-file`, which
  describes where a client runs). An operator points the files at the renewed certificate's path.
- **No certificate issuance**: obtaining certificates (ACME, Let's Encrypt) is the platform's or a
  separate tool's job; the server reloads what it is given (story 3). A built-in ACME client could be a
  later spec.
- **No client certificates (mutual TLS)**, no server name indication with several certificates, no
  HTTP/2, no session resumption tickets across restarts: later specs if a program needs them.
- **One server per program**, as today; an HTTP-to-HTTPS redirect is the platform's or a second
  program's.
- **Same TLS implementation as spec 019**, built with its server side; no new third-party code.
- **Effects unchanged**: serving TLS is serving; reading the files is reading files.
- **A proxy in front stays a valid choice** for many servers behind one address or when the platform
  terminates TLS; the guide says when.
