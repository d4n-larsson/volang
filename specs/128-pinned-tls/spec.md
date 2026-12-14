# Feature Specification: TLS to a server pinned by its certificate

**Feature Branch**: `128-pinned-tls`

**Created**: 2026-12-14

**Status**: Implemented (2026-12-14; not released)

**Input**: svorm (the voswarm experiment) sends file data between peers in the clear, and its shares
(spec 126) make that matter. A peer can serve TLS (`tcp.listen` with an `http.tls(...)` address). But
`tcp.connect_tls` always verifies the server against the trust store, and peers have only self-signed
certificates. `--ca-file` is global and can't list every peer. svorm asked for X25519 and an AEAD to
build its own handshake. The user chose TLS with a pinned certificate instead: a vetted handshake with
forward secrecy, and no hand-made protocol in the application. This is the model of Syncthing, whose
device ID is its certificate's hash.

## Decisions

- **D1. `tcp.connect_pinned(host, port, pin, timeout_ms) -> result[Conn[uses net], TcpError]`.**
  - It works like `connect_tls`, but the handshake succeeds only when the SHA-256 of the server's own
    certificate (its DER bytes, the leaf) is `pin`.
  - The pin is 64 hex digits, in either case, and colons are allowed (as `openssl x509 -fingerprint
    -sha256` prints them). Anything else is `invalid`.
  - It is a new function, not an option on `connect_tls`, because vo has no optional parameters, and
    because the different trust decision should be visible at the call.
- **D2. What is checked: everything `connect_tls` checks, with the pinned certificate as the only root.**
  - Spec 019's FR-006 holds: verification stays required, and `make test` still refuses
    `VERIFY_NONE`, `VERIFY_OPTIONAL` and any write to the verify flags in `src/tls.c`. A first version
    used optional verification. It was replaced before release, at the user's choice, so that the guard
    stays exactly as it was.
  - The leaf's SHA-256 must be the pin. The certificate with that hash is the connection's only trust
    anchor, so it must be self-signed with the CA bit (basicConstraints CA:TRUE, as `self_signed` and
    `openssl req -x509` make it), its signature good and its dates current.
  - The certificate must be the leaf itself: a pinned CA above another leaf doesn't count.
  - The server proves it holds the key, in TLS 1.3 (CertificateVerify) and 1.2 (ServerKeyExchange), so
    a copied certificate is not enough.
  - The trust store and the host name are not consulted. The pin is the identity, and whoever hands it
    out vouches for the server.
  - The versions and cipher suites are `connect_tls`'s.
  - No application byte is sent before the pin is checked.
  - A different certificate is `tls("the certificate of HOST:PORT does not have the pinned
    fingerprint")`. A pinned certificate that can't be a root (no CA bit, or issued by another) is "the
    pinned certificate of HOST:PORT is not self-signed with the CA bit (as tcp.self_signed and openssl
    req -x509 make it)". An expired one is "has expired", as for `connect_tls`.
- **D3. `tcp.fingerprint(pem) -> result[str, TcpError]`.** It returns the pin of the first certificate in
  a PEM text, so that a peer can publish its own: 64 lower-case hex digits. It is written in vo (base64
  and `crypto.sha256`). A text without a certificate is `invalid`. std.tcp now imports std.bytes and
  std.crypto.
- **D4. Making a certificate: `tcp.self_signed(name) -> result[Identity, TcpError] uses entropy`.**
  First the plan was openssl, once per peer. svorm answered that this was a real obstacle: it ships as one
  static binary with nothing else to install, and shelling out would add a process grant and a dependency
  that scratch images lack.
  - `Identity` is `{ certificate, key, pin }`: the certificate and the key as PEM texts, for `http.tls`'s
    two files, and the certificate's pin.
  - The key is P-256, taken from 32 bytes of `random_bytes`. A value of 0, or one past the group order,
    is hashed again (about 1 in 2^32). The serial is 16 more bytes.
  - The subject and the issuer are `CN=name`. The name is 1 to 64 letters, digits, dots, dashes and
    underscores, so it can't break the DN syntax.
  - The validity is fixed, 2000-01-01 to 9999-12-31: RFC 5280's "no well-defined expiration".
  - The signature is deterministic ECDSA (RFC 6979). So the same entropy gives the same certificate:
    `vo test`, where `random_bytes` repeats, and a replay both give the same pin.
  - It returns texts and writes no file, so std.tcp gains no file effect. `fs.write_private(path, b)` is
    new for the key: `write_atomic` with mode 600 from the start, the private write `fs.copy` already
    used (`__fsb(5)`).
  - Mbed TLS 4.1.2 gains five of its own files, from the same pinned archive and unmodified:
    `library/x509_create.c`, `x509write.c`, `x509write_crt.c`, `tf-psa-crypto/extras/pkwrite.c` and
    `drivers/builtin/src/hmac_drbg.c` (for RFC 6979).
  - Their switches are `MBEDTLS_X509_CREATE_C`, `MBEDTLS_X509_CRT_WRITE_C`, `MBEDTLS_PK_WRITE_C`,
    `MBEDTLS_PEM_WRITE_C` and `PSA_WANT_ALG_DETERMINISTIC_ECDSA`.
  - The writer needs `strncpy` (src/tls_libc.c). The builtin is `__self_signed(name, seed)`, id 155, in
    `src/tls.c`.
- **D5. One-sided.** Only the dialing side checks the other: vo's TLS servers take no client
  certificates. A peer that accepts a connection learns who dialed from what the dialer says over the
  encrypted connection, for example a message signed with `crypto.ed25519_sign` (spec 126).
- **D6. In C.** The pin travels as `__tcp(9, port, "HOST HEX")`, and the checker gives op 9 the effect
  `net`.
  - `tls_open` takes the 32-byte pin. With a pin, verification stays `MBEDTLS_SSL_VERIFY_REQUIRED`.
    Instead of the trust store's chain, a trusted-CA callback (`tls_pin_ca`,
    `MBEDTLS_X509_TRUSTED_CERTIFICATE_CALLBACK`) offers a copy of any certificate whose hash is the pin as
    its own root. There is no host name.
  - The verify callback notes whether the leaf at depth 0 has the pin, and it leaves the flags alone.
    After the handshake the leaf must have it.
  - Without a pin, nothing changes.
  - A recording notes the connection as `connect_tls` does, and a replay doesn't check the pin again.

## Scenarios (tests/tcp.py --group pinned)

1. With no `--ca-file`, a pinned connection succeeds to a server (Python's OpenSSL) with a certificate
   from `self_signed`. Pinning the test certificates `self-signed.pem` (no CA bit), `a.test.pem` (issued
   by the test CA) and `expired.pem` is refused with the CA-bit message.
2. The pin can be written as openssl prints it (upper case with colons).
3. Pinning another certificate is the "does not have the pinned fingerprint" err.
4. `connect_tls` still refuses the self-signed server.
5. A silent server hits the handshake time limit.
6. A pinned connection records and replays.
7. `fingerprint` of every certificate in tests/tls/certs equals Python's SHA-256 of its first DER
   certificate.
8. A malformed pin and a text with no certificate are `invalid` (doc examples).
9. (`--group identity`) `self_signed`:
   - its pin is its certificate's SHA-256, and the key file `write_private` wrote is 600;
   - Python's OpenSSL serves the certificate and key, and a vo client pins them;
   - a vo TLS server on `listen(http.tls(...))` presents the certificate with that hash;
   - two runs of `vo test` give the same pin.
10. A name with a space is `invalid` (doc example).

## Requirements

- **FR-001**: D1, D3, D4 in `std/tcp.vo` and `std/fs.vo`; D2, D4, D6 in `src/tls.c`, `src/tcp.c` and
  `src/check_effects.c`; D4's vendored files and configuration.
- **FR-002**: CHANGELOG and the std.tcp section of the site's standard library guide. That section's stale
  line "TLS for accepted connections: not there yet" is replaced: `tcp.listen` has taken `tls(...)`
  addresses since spec 083.

## Results (2026-12-14)

- Scenarios 1 to 10 pass. `fingerprint` agrees with `openssl x509 -fingerprint -sha256`. openssl reads
  a `self_signed` certificate as CN=peer-1, ecdsa-with-SHA256, valid until 9999-12-31.
