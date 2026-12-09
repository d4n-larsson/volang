# Data model: Serving over HTTPS

## TLS address (a `str`)

| Form | Meaning |
|---|---|
| `"tls:N:ADDRESS"` | the pair loaded by the Nth successful `tls()` call of this process, served on ADDRESS (`"PORT"` or `"0.0.0.0:PORT"`) |

Made only by `tls()`; the `serve` grant is checked against ADDRESS. An N this process did not load is an
error value where an address is used.

## Loaded pair (runtime, `src/tls.c`)

| Field | Meaning |
|---|---|
| certificate and key paths | as given to `tls()`, re-read on renewal |
| parsed chain, parsed key | inside the TLS library's memory; the key's text wiped after parsing |
| file identities | size, mtime, inode of both files at the last load |
| leaf `not_after` | for the expiry warning |

## Terminator (process)

States of one connection: **accepted** → (handshake within 10 s) **open**: a socket pair end given to
the server, bytes copied both ways → **closed** (either side closed, or a TLS error); **accepted** →
(handshake failed or timed out) **dropped**: closed, the server never sees it.

## Start mistakes (`tls()`'s err texts)

| Mistake | Text |
|---|---|
| unreadable | `cannot read FILE` |
| outside the grant | R0010, as any read |
| not a certificate | `FILE is not a PEM certificate chain` |
| not a key | `FILE is not a private key` |
| encrypted key | `FILE is an encrypted key: passphrases are not supported` |
| key type | `FILE has an unsupported key type (RSA, ECDSA P-256 and P-384 are)` |
| mismatch | `the key in FILE does not belong to the certificate in FILE` |
| expired / not yet valid | `the certificate in FILE expired on YYYY-MM-DD` / `is not valid before YYYY-MM-DD` |

## Log records (server log, `rt_log_write`)

| Record | Fields | When |
|---|---|---|
| `tls_reload_refused` | file, reason | a changed pair failed the checks |
| `tls_reloaded` | file, not_after | a changed pair is in use |
| `tls_expiring` | file, not_after | the leaf expires within 7 days; at start, then at most daily |
| `tls_key_readable` | file, mode | the key file has group or other permission bits |

## Recording

| Event | Kind | Value |
|---|---|---|
| `tls()` | `tls` | name: `CERT KEY` (the two paths); value: `ok tls:N:ADDRESS` or `err TEXT` |
