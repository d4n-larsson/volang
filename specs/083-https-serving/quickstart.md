# Quickstart: validating HTTPS serving

Prerequisites: `make` (builds `build/vo`), `openssl`, `curl`, Python 3.

## A local authority and a certificate

```sh
mkdir certs && cd certs
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -days 30 \
  -subj /CN=test-ca -keyout ca.key -out ca.pem
openssl req -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -subj /CN=localhost \
  -keyout key.pem -out leaf.csr
openssl x509 -req -in leaf.csr -CA ca.pem -CAkey ca.key -days 30 \
  -extfile <(printf 'subjectAltName=DNS:localhost') -out cert.pem
chmod 600 key.pem
```

## A server

`hello.vo`: `main` calls `http.tls("8443", "certs/cert.pem", "certs/key.pem")`, then
`http.serve(address, fn(r) => ...)` answering `hello`; `uses file.read("certs/"), serve("8443")`.

- `build/vo run hello.vo`, then `curl --cacert certs/ca.pem https://localhost:8443/` prints `hello`.
- `curl -k http://localhost:8443/` (plain HTTP): the connection closes; the server goes on.
- `curl --tlsv1.1 --tls-max 1.1 -k https://localhost:8443/`: the handshake fails; the server goes on.
- Replace `certs/cert.pem` and `certs/key.pem` with a new pair: within 60 s `curl -v` shows the new
  certificate's dates, without a restart.

## Mistakes at start

Swap `key.pem` for another key: `vo run` prints the err `the key in certs/key.pem does not belong to the
certificate in certs/cert.pem` and opens nothing.

## Record and replay

`build/vo run --record r.jsonl hello.vo`, a few `curl` requests, Ctrl-C; move `certs/` away;
`build/vo replay r.jsonl` gives the same output.

## Suites

- `make quick AREA=https_serve`
- `python3 tests/https_serve.py`
- `python3 tests/ref_examples.py`, `python3 tests/doc_conformance.py`
