# A test server's answer waits on its log pipe (2026-12-12)

Found while running kvitter's vo tests in parallel (`../kvitter`, a step per test file under voke,
8 at a time), with vo 0.25.0 (commit `7b67294f`). Under `vo test`, a server a test started writes its
log records up a pipe that the test process reads only when the test ends. When that pipe is full,
the server's main process blocks writing a record and does not send the answer it already has; the
test, waiting in its HTTP client for that answer, never reads the pipe. Deadlock, which the client's
time limit turns into "the request to localhost:PORT timed out".

The pipe is asked to hold 1 MB, enough for a test's records, but the kernel may refuse, and then it
holds 64 KB (about 380 requests' records). It refuses when the user's pipes already take
`fs.pipe-user-pages-soft` (16,384 pages, 64 MB): a desktop's applications take some of that, and each
`vo test` process, its servers and their workers ask for several 1 MB pipes, so a few test processes
at once use the rest. A single test run alone does not hit it, which is why it shows only in parallel,
and then only in the tests that log the most.

**Status: fixed** (proposal 1, in another form). The test's captured output is now in memory shared with
the processes the test starts, and their log records go straight into it, each taking its room atomically:
no record goes up a pipe, so none waits for the test to read one. Records keep their order with the
test's own output; a child's prints still go up its pipe and join it when the test reads that pipe. If the
shared memory cannot be had, records go up the pipes as before. Case: `tests/cases/log/worker_records_full`
(a worker logs 1.3 MB, then connects to the test, which waits in `accept`: it failed after 5 s, now passes
in 25 ms). The 600-request kvitter test above, with 36 pipes held, now passes; 0.25.0 still fails it.

## How it shows

In kvitter, 8 test files at once: in 4 of 7 full runs one test failed with status 0 and "the request
to localhost:44745 timed out", 5 s after a request every other run answers in 4 ms. Always a test with
many requests (the mutes test, at the same request). Never with 4 at once, and never in 20 runs of
the test alone. The server logs no record of the request, because it logs after the answer is sent.

`strace -f` of that test process during a failing run (pids: …459 the test, …507 the server's main
process, …508 its worker):

```text
…459 04.754876 sendto(9, "DELETE /api/users/tor/mute HTTP/1.1\r\n…")     the client sends
…507 04.755010 recvfrom(…) = "DELETE /api/users/tor/mute …"               the server reads it
…508 04.755242 read(…) = "DELETE /api/users/tor/mute …"                   the worker gets it
…508 04.756727 sendto(8, "… delete from mutes …")                         its SQL, 4 ms in all
…508 04.760858 write(15, "\1HTTP/1.1 204 No Content\r\n…") = 190          the answer, to the main process
…507 04.761011 read(14, "…HTTP/1.1 204 No Content…")                      the main process has it
…507 04.761517 write(12, "{\"time\":…,\"message\":\"request\",…"          the log record, up to the test
…459 04.755070 ppoll([{fd=9, events=POLLIN}], 1, {tv_sec=5, …})            the test waits on fd 9 only
…459 09.759324 <... ppoll resumed>) = 0 (Timeout)
…507 09.759845 <... write resumed>) = ?                                   still blocked when killed
```

The test process reads the server's records (its fd for the other end of 12) only after the test
ended. In a passing run of 600 requests alone, it reads them in two reads at the end, 65,536 and
35,264 bytes: the 1 MB pipe held them all.

## Reproducing it

Use up the pipe budget, then run one test that logs more than 64 KB. This program holds 1 MB pipes
until the kernel refuses another:

```python
import fcntl, os, signal
held = []
while True:
    r, w = os.pipe()
    try:
        fcntl.fcntl(w, 1031, 1 << 20)  # F_SETPIPE_SZ
    except OSError:
        break
    held.append((r, w))
print(len(held), "pipes of 1 MB held", flush=True)
signal.pause()
```

and in kvitter, a test whose server logs a record per request:

```vo
test "many requests" uses net("localhost"), clock, random, env("KVITTER_DB_ADMIN_PASSWORD", "KVITTER_DB_PASSWORD"), serve("0"), entropy, log {
    expect_eq(test_server.with_database("many", fn(s, db) {
        var first_failure = -1;
        for i in 0..600 {
            if first_failure < 0 and server.get(s, "/api/posts").status != 200 {
                set first_failure = i;
            }
        }
        expect_eq(first_failure, -1);
    }), ok());
}
```

With the pipes held (39 here), it fails after 7 s: `expected: -1, actual: 384`. Without, it passes in
3.2 s. Any `std.web` server started by a test (`e2e.server`'s `with_app_background`, or
`serve_workers_bytes` directly) that logs a record per request should do the same; 384 records of
about 170 bytes are the default 64 KB.

## Where

- `src/task.c:522`, `src/serve_workers.c:602`, `src/workers.c:922`: each pipe is asked for
  `PIPE_BYTES` (1 MB) with `sys_pipe_size`.
- `src/sys.c:489` `sys_pipe_size`: "Asks for a pipe buffer of bytes (the kernel may give less)"; the
  result of `fcntl(F_SETPIPE_SZ)` is not looked at.
- Spec 104 (0.23.0): "a process the test started writes its records up the pipe its prints already
  take, so they are captured with the test's output". The test process reads that pipe when the test
  ends, so the design needs every record of a test to fit in the pipe.
- The server's main process writes a request's record before the response it has (`…507` above), so
  a blocked record holds up the answer.

## Proposal

Any of these removes the deadlock; the first two do it whatever the pipe holds.

1. **Read the records while the test runs.** The test process drains its children's record pipes in
   every wait of its own (the HTTP client's `ppoll`, `sleep`, a worker's receive), or a separate reader
   copies them to a buffer.
2. **Never let a record hold up an answer.** The server's main process sends the response first, and
   writes records without blocking, keeping in memory what the pipe does not take now (with a cap, past
   which it counts what it dropped and says so in the test's output).
3. **Check `F_SETPIPE_SZ`.** At least say so (in the test's output, or as a runtime warning) when the
   kernel gives less than asked, so the failure is not a timeout 5 s away from its cause.

A regression case could run the 600-request test with the pipe deliberately small (a test-only
override of `PIPE_BYTES`, or holding the budget as above) and expect it to pass.

## Effect on kvitter

kvitter's vo tests take 181 s one after another and about 55 s as a step per file, 8 at a time
(voke); 4 at a time (about 77 s) stays under the pipe budget on the machine where this was found. The
parallel steps wait for this fix.
