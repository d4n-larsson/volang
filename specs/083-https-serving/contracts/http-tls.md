# Contract: std.http.tls

```vo
# An address that serves TLS (HTTPS for the HTTP servers) with the certificate chain and private key in
# the two PEM files, read now under the caller's file.read grant: give it to `serve`, `serve_workers`,
# std.web's `serve_app` (and their forms) or `tcp.listen` in place of the address. An err says what is
# wrong with the files, before anything is served. The server loads changed files again within 60 s.
# TLS 1.3 and 1.2; RSA, ECDSA P-256 and P-384 keys; no passphrases, no client certificates.
#     tls("8443", "no-such-cert.pem", "no-such-key.pem") == err("cannot read no-such-cert.pem") is true
export fn tls(address: str, certificate_file: str, key_file: str) -> result[str] uses file.read
```

Use:

```vo
let address = try http.tls("0.0.0.0:8443", "certs/fullchain.pem", "certs/privkey.pem");
web.serve_app(address, 4, setup, app)
```

`uses file.read("certs/")` and `serve("0.0.0.0:8443")` are what the grant shows.

## Reference

The `std.http` row gains `tls(address, cert, key)` (file.read) after the servers; about ten tokens are
cut elsewhere to stay within 15,200.

## Recording format

New event kind `tls` (file names and the result). Recordings made before this change hold none and
replay as before.
