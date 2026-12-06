# Contract: teardown at the stop

The user-facing surface of spec 072. New items only; every serve form keeps its signature.

## `std.http` (additions)

```vo
# Returns a setup for serve_workers and every serve form built on it: it runs `setup`, and when that
# succeeds, the server runs `teardown` with its result once in that process when the process ends in
# order: in each worker at the stop, after its last request, and in the background process when its
# function's run ended. Not when a process crashed or was ended at a limit. Giving a teardown also turns
# on the rest of the stop's cleanup: held conversations get their end call (Ending.stopping), the
# background function is told and waited for, and the last third of --drain (at most 10 s) is kept for
# that cleanup. Under vo test, outside a server, the returned setup runs `setup` only.
export fn with_teardown[S, F: effects, T: effects](
    setup: fn() -> result[S] uses F,
    teardown: fn(S) -> result[void] uses T
) -> fn() -> result[S] uses F, T, serve

# Whether the server this code runs in is stopping: true from the first SIGTERM or SIGINT on, in every
# worker, the background process and plain serve's handlers; false before, outside a server, and under
# vo test unless scripted_stopping(true) was called. Recorded and replayed.
export fn stopping() -> bool uses serve

# Under vo test: what stopping() answers for the rest of this test (each test starts with false).
export fn scripted_stopping(yes: bool) uses serve
```

Use:

```vo
fn open_db() -> result[Database[uses file.read("data/"), file.write("data/")]] uses file.read("data/"), file.write("data/") { ... }

fn close_db(db: Database[uses file.read("data/"), file.write("data/")]) -> result[void] uses log, file.write("data/") {
    try flush_batch(db);
    log.info("worker closed", []);
    return ok();
}

fn main() -> result[void] uses log, file.read("data/"), file.write("data/"), serve("8000") {
    return http.serve_workers("8000", 4, http.with_teardown(open_db, close_db), handle);
}
```

A background function that ends its step when told:

```vo
fn relay(db: Database[uses D]) -> result[void] uses serve, clock, D {
    while not http.stopping() {
        try relay_batch(db);
        time.sleep(5000);   # ends at once at the stop, in a server given a teardown
    }
    return ok();
}
```

## `std.websocket` (addition)

```vo
export variant Ending {
    ...                  # the five cases of spec 071, unchanged
    # The server stopped (closed with 1001). Only in a server given a teardown (http.with_teardown).
    stopping;
}
```

A `match` on `Ending` written for 0.14.0 that lists every case fails to check with E0401 ("This `match`
is missing cases: `stopping`.") and the fix that inserts the arm.

## The stop, as the operator sees it

With a teardown and `--drain D` (default 30), `S = min(D / 3, 10)` seconds:

| Time after the signal | |
|---|---|
| 0 | stop accepting; clients of held conversations get 1001; the background function is told |
| until D − S | requests already read are answered; end calls are made |
| D − S | requests still running or waiting: 503 (counted in `cut_off`) |
| until D − S/2 | end calls still not made are cut off |
| when nothing is outstanding | each worker runs its teardown and exits |
| D | anything still running is ended |

Without a teardown: as before this spec.

## Log records

| Message | Level | Fields |
|---|---|---|
| `teardown_failed` (new) | warn | `worker` (1-based; 0 the background process), `error` |
| `background_ended` | as spec 070 | as spec 070; at the stop also when the function failed |
| `stopped` | info, or warn when something failed or was cut off | spec 055's `drain_s`, `drained`, `cut_off`; with a teardown also `teardowns`, `teardowns_failed`, `teardowns_cut_off`, `ends` and `ends_cut_off` (with a message function), `background` (`returned`, `failed`, `ended`; with a background function), `cleanup_ms` |

Example:

```text
{"time":"…","level":"info","message":"stopped","drain_s":30,"drained":12,"cut_off":0,"teardowns":4,"teardowns_failed":0,"teardowns_cut_off":0,"ends":180,"ends_cut_off":0,"cleanup_ms":412}
```

## Runtime (internal)

- `__serve_teardown(f: fn() -> result[void])`: in a worker or the background process, the teardown of
  this process; elsewhere nothing.
- `__serve_stopping(op: int) -> bool`: 0 asks; 1 and 2 set the test's answer (true, false).
- Worker messages: `TW_READY` gains one byte (1: a teardown is registered); `TW_TEARDOWN {ok byte,
  text}` (new) before the worker exits.
- Recording events: 42 `serve_stopping` (the answer), 43 `teardown` (a worker's teardown block starts;
  its index), 44 `teardown_end` (its result). Additions; schema version unchanged.
