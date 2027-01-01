# Operating a Service

A service that runs somewhere else has to tell its operator what it is doing: log records a collector
can parse, metrics a scraper can read, health answers an orchestrator can act on, and a stop that ends
inside the platform's grace period. `std.log`, `std.metrics` and a few steps and routes of
[`std.web`](apis.md) cover all four. Writing a record or changing a metric needs the `log` effect, so
`vo.effects` shows which functions do.

## Log records

A record is one line of JSON on stderr: the time (UTC), the level, the message, the id of the request
being answered, then the fields in the order given. Field values keep their JSON form, so numbers stay
numbers:

```vo-test
import std.log;

test "a record" uses log {
    log.log_info("started", [log.field("port", 8080), log.field("ready", true)]);
    expect_eq(log.logged(), [`{"time":"1970-01-01T00:00:00.000Z","level":"info","message":"started","port":8080,"ready":true}`]);
}
```

```output
PASS a record (0ms)
1 passed, 0 failed
```

- The levels are `log_debug`, `log_info`, `log_warn` and `log_error`. `vo run --log-level warn` writes
  only the last two (default `info`; a built service takes `--vo-log-level`).
- Under `vo test` every record is kept. `logged()` gives the current test's records, and their time is
  the test clock. A failing test shows them with its output.
- A string longer than 4,096 bytes is cut and ends with `…[cut]`. A field named `time`, `level`,
  `message` or `request_id` is written `field_NAME`.

## The request id

`request_logs()` writes one record per request: `method`, `route` (the pattern, `/notes/{id}`, never the
raw path; `unmatched` when no route answered), `status`, `ms`, and `error` for an unmapped error. Put
`request_ids(random_id)` before it, and every record written while the request is answered, including
those the operation writes, carries its `request_id`, so one request's records can be found together. Probes of
`/health/...` and `/metrics` answered 200 are written at `debug`, 5xx at `error`.

## Secrets

A field, a member of an object at any depth, or the value of a `{name, value}` pair (a header) whose name
is secret-like is written `"[redacted]"`. A name is secret-like when one of its words (split at `_`,
`-`, `.` and case changes) is `password`, `passwd`, `secret`, `token`, `key`, `authorization`, `cookie`
or `session`. So `api_key`, `reset_token`, `Set-Cookie` and `Proxy-Authorization` are secret-like, and
`author` and `keyboard` are not. `redact_logs(["ssn"])` adds words for the process.

The checker adds W0506 when a field's value is a variable or field access with a secret-like name
(`field("pw", form.password)`); its fix removes the field. Secrets under other names are not detected,
so keep them out of fields. `redact_logs` hides values in log records written by the program; `vo test
--redact NAME` hides values in test recordings, which are files.

## Metrics

`counter`, `gauge` and `histogram` describe a metric (a name, a help line, label names); `add_to`, `set_to`
and `observe` change its series, one per tuple of label values. A name has one kind, help and label list
for the whole program (R0016 otherwise), and literal names are checked against the format's rules
(E0341). The registry is shared by `serve_workers`' worker processes, so any worker's answer shows the
totals. It holds 2,048 series.

`request_metrics()` counts `http_requests_total{method,route,status}` (status `2xx` to `5xx`, methods
outside the usual seven as `other`), times `http_request_duration_seconds{method,route}` and counts
`http_requests_in_flight` (a scrape counts itself). Labels come from route patterns, never from paths,
so 10,000 different note ids make no new series. `metrics_route([notes_created])` answers `GET /metrics`
in the text format 0.0.4 that Prometheus and compatible scrapers read; the listed metrics show before
their first update.

## Liveness and readiness

`health_routes(checks)` answers `GET /health/live` (200 while the process answers; no check runs) and
`GET /health/ready` (503 naming each check that fails). An orchestrator restarts a service whose
liveness fails and sends no traffic while readiness fails. A database that is down makes the service
unready, not dead. `health_route`'s `/health` stays as it was.

## Stopping

On SIGTERM or SIGINT a serving program stops accepting, answers the requests it has read, and ends with a
record:

```text
{"time":"2026-11-24T06:14:19.181Z","level":"info","message":"stopped","drain_s":30,"drained":12,"cut_off":0}
```

`vo run --drain SECONDS` (default 30, `--vo-drain` for a built service) bounds that. With
`serve_workers` or `serve_app`, requests still running at the limit are answered 503 and counted in
`cut_off` (the record is then `warn`). Keep the limit under the platform's grace period (Kubernetes
waits 30 s by default before it kills); `drain_s` shows the limit in force. Plain `serve` answers one
request at a time and checks the limit between requests, so a handler that never returns is not cut
off. A second signal stops at once.

### A server without HTTP

A program that serves with `std.tcp` (`listen` and `accept`) runs until it is stopped: `vo run` gives a
program whose `main` uses `serve` no default `--timeout`. To finish cleanly at SIGTERM, it asks
`http.stopping()`, usually as its loop's condition:

```vo
import std.bytes;
import std.http;
import std.tcp;

fn main() -> result[void] uses console, serve("7000") {
    let l = try map_err(tcp.listen("7000"), tcp.tcp_error_text);
    while not http.stopping() {
        match tcp.accept(l, 1000) {
            case ok(c) {
                match tcp.write_all(c, bytes.from_text("hello\n"), 1000) {
                    case ok() {
                    }
                    case err(_) {
                    }
                }
                tcp.close_conn(c);
            }
            case err(_) {
            }
        }
    }
    # stopping: tell whoever needs to know, close what is open, then return
    tcp.close_listener(l);
    print("stopped");
    return ok();
}
```

Once it has asked, the first signal makes `stopping()` true instead of ending the program. The wait in
progress (a tcp call, `time.sleep`, a `std.workers` wait) ends as at its time limit, and the program's
workers get the signal (those that asked `stopping()` too see it; the others end). The program then ends
with its own exit status. A second signal, or `--drain` seconds, ends it as the signal would (exit status
143 for SIGTERM). A program that never asks ends at the first signal, as any program does.

A program that serves nothing asks `time.stop_requested()`, which needs `clock` instead of `serve`
([Time](standard-library.md#stdtime)).

A server that keeps several connections open waits on all of them at once with `tcp.wait(conns,
[l], 60000)`, and at the stop the wait ends with nothing ready, so the loop ends at once.

### Cleaning up

Code after the serve call runs once, in the main process. What each worker opened in `setup` is closed
by a teardown. Wrap the setup with `http.with_teardown(setup, teardown)`, and every worker runs
`teardown(state)` once with its own setup's result, after its last request.

```vo
import std.http;
import std.log;

record Batch {
    lines: list[str];
}

fn open_batch() -> result[Batch] {
    return ok(new Batch { lines: new list[str] });
}

fn flush(b: Batch) -> result[void] uses log {
    log.log_info("worker closed", [log.field("unsent", len(b.lines))]);
    return ok();
}

fn handle(b: Batch, r: http.Request) -> http.Response {
    return new http.Response { status: 200, headers: new list[http.Header], body: "ok" };
}

fn main() -> result[void] uses log, serve("8000") {
    return http.serve_workers("8000", 4, http.with_teardown(open_batch, flush), handle);
}
```

A teardown also runs in the background process, for its own setup's result, whenever its function's
run ends. It does not run for a worker that crashed or was ended at a limit. One that fails is logged
(`teardown_failed`, with `worker` and `error`) and the others still run.

Giving a teardown turns on the rest of the cleanup: held conversations get their end call
(`Ending.stopping`), the background function is told (`http.stopping()`) and waited for, and the last
third of `--drain` (at most 10 s) is kept for all of it. With the default 30 s, requests already read
are answered for 20 s, end calls are made until 25 s, and teardowns run until 30 s; each step starts as
soon as the one before is done, and whatever still runs at 30 s is ended, so the stop stays within the
platform's grace period. The `stopped` record then says what each step did:

```text
{"time":"…","level":"info","message":"stopped","drain_s":30,"drained":12,"cut_off":0,"teardowns":4,"teardowns_failed":0,"teardowns_cut_off":0,"ends":180,"ends_cut_off":0,"cleanup_ms":412}
```

It is `warn` when a teardown failed or something was cut off. Without a teardown the stop is as above.

## Serving HTTPS

A server answers HTTPS itself when its address comes from `http.tls(address, certificate_file,
key_file)`. The files are a PEM certificate chain (the leaf first, then intermediates) and its private
key, read under the program's `file.read` grant. Every server takes such an address: `serve`,
`serve_workers`, `web.serve_app` and their forms, event streams and WebSockets, and `tcp.listen`.

```vo
import std.http;
import std.web;

fn hello(n: int, input: web.NoInput) -> result[http.Response] {
    return ok(new http.Response { status: 200, headers: new list[http.Header], body: "hello" });
}

fn main() uses console, file.read("certs/"), serve("0.0.0.0:8443") {
    let setup: fn() -> result[int] = fn() => ok(0);
    let app = web.web_app([web.on_get("/", hello)]);
    match http.tls("0.0.0.0:8443", "certs/fullchain.pem", "certs/privkey.pem") {
        case ok(address) {
            match web.serve_app(address, 4, setup, app) {
                case ok() {
                }
                case err(e) {
                    print(e);
                }
            }
        }
        case err(e) {
            print(e);
        }
    }
}
```

Problems with the files come back as `tls()`'s `err`, before anything is served: a file that cannot be read,
one that is not a certificate or a key, an encrypted key (passphrases are not supported), a key that
does not belong to the certificate, a certificate that has expired or is not valid yet. The server
speaks TLS 1.3 and 1.2, with the algorithms the HTTPS client accepts, and takes RSA and ECDSA (P-256,
P-384) keys. For the server's own key, prefer ECDSA P-256, because its handshakes cost about a quarter
of an RSA-2048 key's. (Browsers also judge the authority that issued the certificate. Chrome plans to
stop trusting chains with a P-256 CA key from March 2027, whatever the server's own key is.)

Renewing needs no restart. Replace the two files (write the new ones beside them and rename them over,
as certificate tools do), and within a minute new connections get the new certificate while open ones
go on. A replacement that does not load is refused with a `tls_reload_refused` log record, and the
server keeps the certificate it has. `tls_expiring` warns when the certificate ends within 7 days, and
`tls_key_readable` when the key file can be read by other users (give it mode 600).

The handshakes run in processes of their own beside the server. Those processes hold the key, so the
program's handlers never see it, and a slow or broken handshake never takes a worker. A recording holds which
files `tls()` loaded, never their contents, and a replay needs neither them nor the network.

For a local test, make an authority and a certificate with `openssl`, and give clients the authority:
`curl --cacert ca.pem https://localhost:8443/`, or `vo run --ca-file ca.pem` for a vo client. A proxy in
front stays the better choice when many services share one address, or when the platform already
terminates TLS.

## Replay

A record's time is an output, not a value the program reads, so it is not recorded, and a replay's
stderr can differ from the original run's in `time` only. The request steps read the clock (`now_ms`) for their
durations, as any code that reads the clock does, so adding them to an app changes its recordings.
Re-record the app's recorded tests once after adding them.
