# Performance sweep (2026-11-28)

A measured sweep at commit `cf66e79c` on x86-64 (12 cores), native `build/vo`: the runtime, `vo check`,
the HTTP server and `make test`. Vendored code was not profiled on its own.

**Result: 5 findings worth doing, 3 minor, 3 scaling limits that today's programs do not reach.**
See [Status](#status) for what is done.

The VM core needed nothing: the 10-million-iteration loop takes 38 ms, and the six `tests/speed` programs
run 2 to 15 times faster than Python.

## Method

- **Profiles**: a sampling profiler over ptrace (leaf functions only), since `perf` is not permitted on
  the machine.
- **Runtime scaling**: 48 small programs, each run at N and 4N. A time ratio well above 4 means more than
  linear.
- **Checker scaling**: generated programs (many functions, records, tests, locals, generic calls), `vo
  check` at N and 4N.
- **Server**: `http.serve` answering a fixed body, `ab -c 16`, and `strace -c` for the system calls.
- **`make test`**: one run with a timestamp on every output line.

The three scripts were written for the sweep and are not in the repository.

## Status

| # | Finding | Status |
|---|---|---|
| 1 | `make test` wall time | done as far as it goes: 282 s to 222 s; see below |
| 2 | One HTTP request per connection | done: server 2.3 times the requests per second; an HTTPS request on a kept connection 0.3 ms, not 49 ms |
| 3 | `for k, v in m` over a map | done: 3 to 5 times faster per element; the first-key loop is still O(n) |
| 4 | Ordered collections compare through the general path | done: 15 to 30% faster, not the 2 times first estimated |
| 5 | Memory primitives work a byte at a time | done: `find` 20 times faster, copy and compare 1.8 times |
| 6 | Reused pages | tried, not worth it |
| 7 | `sort` of sorted input | done |
| 8 | Clock reads | not worth it |
| 9, 11 | Scaling limits | open, not needed yet |
| 10 | Test names compared in pairs | done |

## Findings

### 1. `make test` wall time

Measured before: 282 s.

| Phase | Before | Cause |
|---|---|---|
| `tests/run.sh` | 15 s | |
| `tls-selftest` | 29 s | compiled Mbed TLS for three platforms, one after the other, on every run |
| `math-selftest` | 4 s | |
| `tests/run.sh --repeat 3` | 16 s | |
| scripts, side by side | 140 s | as long as its longest script, `steps.py` (140 s) |
| scripts that run alone | 68 s | `workers.py` 41 s, `stream.py` 18 s, `iteration.py` 9 s, `bits.py` 1 s |
| examples, `diff_engines.py` | 9 s | |

Done:

- **`tls-selftest`**: each platform's test program and its output are make targets, built with `-j3` and
  only when their sources change. 29 s to 0 s; 10 s after a change.
- **`steps.py --shard K/N`** runs every Nth case; `make test` runs four shards (16 to 53 s each).
- **`package_fetch.py`** runs once per group. Its `fuzz` group alone takes 115 s (2000 fetches in a
  row) and is now the longest script.
- **`run_scripts.py`**: the order of the slow scripts follows this run's measurements.

Measured after: 265 s, every check passing.

- **`events.py --quick`** started late and ended 36 s after every other script. It now starts first:
  222 s. Its case `client/a socket a test left open is closed when that test ends` failed 3 runs of 6
  on a loaded machine: it compares times recorded by two threads of the test's own peer, and the thread
  that sees the first socket end could run late. The peer now answers that case's handshakes 0.3 s late,
  so the end is recorded first: 0 failures in 10 runs under the same load.

Left:

- **The `fuzz` group of `package_fetch.py`**: its 2000 fetches depend on each other (one project), so it
  cannot be split as it is.
- **The scripts that run alone** (68 s) time themselves and need an idle machine. `iteration.py` failed
  its speed check once (60 ms against 64 ms) when it ran directly after the side-by-side phase instead of
  after `workers.py`; the order is back as it was.

### 2. One HTTP request per connection

The server always answers `Connection: close`, and the client sends it. A server answering a fixed body
gives 29,000 requests per second, each paying `accept4` and `close`. An HTTPS client pays a full TLS
handshake per request. Both are recorded as `ponytail:` in `src/serve.c` and `std/http.vo`.

**Fix**: keep-alive on both sides. The largest gain for servers and for clients of HTTPS APIs.

Done, the server (`src/serve.c`): a connection whose request is HTTP/1.1 without `Connection: close`
is kept for the next request, for up to 10 s between requests. Requests sent ahead (pipelined) are
answered in order.

| 16 connections, fixed body | Requests per second |
|---|---|
| a connection per request | 44,000 to 53,000 |
| kept connections | 113,000 |

- The response text still ends its head with `Connection: close`: that is what the handler layer
  builds and what a recording holds, so recordings and their fingerprints do not change. The line is
  left out on the wire when the connection is kept.
- The server holds 64 connections. A kept connection waiting for its next request gives way when a
  new one arrives and all are taken (the one that waited longest).
- Closed as before: HTTP/1.0 clients, a chunked request, a refused request (400, 408, 413, 431, 503),
  a stopping server.
- Case `serve/keep_alive`. 31 step cases lost the `Connection: close` line from their wire output and
  nothing else. Three test clients read until the server closed without ending their side; they now do
  (`web_fuzz.py`, `serve_workers.py`, `events.py`).

Done, the client (`src/net.c`, one exchange function for HTTP and HTTPS): a connection is kept for
up to 4 s and used for the next request to the same host and port; up to 4 are kept. Responses are
read to their end by length or chunks (before: until the server closed).

| 300 requests to a local server | A connection each | Kept |
|---|---|---|
| HTTP | 0.24 ms per request | 0.07 ms |
| HTTPS | 49 ms (a handshake each; the run hit the 10 s limit after 205) | 0.30 ms |

- The request text keeps its `Connection: close` line (recordings and fingerprints unchanged); it is
  left out on the wire. `std/http.vo` is not changed.
- A kept connection can have been closed by its server. A `GET` is then sent once more on a new
  connection. Another method is sent again only when the request did not reach the server's program:
  the connection was reset, or it ended before the server's TCP acknowledged the request
  (`TCP_INFO`). When the server took the request and closed without answering, it is an `err`.
- Servers that close after every response without saying so (the test servers do) made the first
  version fail 2 runs of 6 under load: a `POST` right after another request met the closing
  connection, and TCP cannot tell that case from a request that was read. So a method other than
  `GET` uses a kept connection only once it is proven: the server answered `Connection: keep-alive`,
  or the connection has carried two requests. 0 failures in 15 runs under the same load.
- Not kept: `HEAD`, a response without a length, `Connection: close` or HTTP/1.0 from the server,
  anything after an error. A forked worker or task starts without kept connections.
- Package fetches use the same function and keep their connections too.
- `tests/http_keep.py` (HTTP and HTTPS) checks each rule. Two step cases lost `connection: close`
  from a request echoed by the test server.

Left: a client that only sends `POST` to a server that does not answer `Connection: keep-alive`
(Go's `net/http`, for one) never proves a connection and gains nothing. Done in spec 080: a connection
is also proven when it stayed open 50 ms after its response, and a `POST` that finds an unproven one
waits for that (a server that closes after each response does so sooner, and the wait ends there).

### 3. `for k, v in m` over a map

The loop takes a copy of the keys first (spec 046), then looks each key up.

- About 57 ns per element, against about 3 ns for a list.
- Taking the first key and leaving the loop costs O(n): 20,000 such loops take 589 ms, 80,000 take
  10.9 s. The removed entries at the front of the entries array are also skipped one by one.

**Fix**: keep each key's entry index in the copy and read the value by index while the entry is still
that key. This fixes the cost per element. The first-key loop stays O(n) unless the copy is made lazily.

Done: the loop keeps where it expects the next key's entry (a slot after the map) and reads the value
there when the next live entry holds the same int, bool or str key. A removed key, a rebuilt map and a
record key are looked up as before (a record changed while it is a key must stay lost).

| Loop | Before | After |
|---|---|---|
| 1,000,000 int keys, 10 times | 654 ms | 139 ms |
| 200,000 str keys, a third removed, 10 times | 90 ms | 30 ms |
| 8 entries, 500,000 times | 95 ms | 72 to 83 ms |
| Inserting and removing in the loop | 45 to 47 ms | 44 to 54 ms |

The output of each is unchanged. `make test`, `make gc-check` and the RISC-V speed comparison (0.965)
pass.

Left: the copy of the keys at the start, so the first-key loop is still O(n). `deque` and
`ordered_map` (`first_key`) do that in constant or logarithmic time.

### 4. Ordered collections compare through the general path

| Operation | Cost |
|---|---|
| `ordered_map[int, int]` insert, 200,000 random keys | 580 ns each |
| `priority_queue[int]` push and pop, 200,000 items | 320 ns per pair |

More than half the time is `ccmp`, `value_cmp` and `rt_concrete`, called for every comparison.

**Fix**: in `ccmp` (`src/rt_coll.c`), compare int and str keys directly when the collection has no
comparison function.

Done: `ccmp` compares int, bool and str keys itself and is inlined into its callers.

| Operation | Before | After |
|---|---|---|
| `ordered_map` insert, 200,000 random keys | 116 ms | about 90 ms |
| `ordered_map` insert, 800,000 | 805 ms | about 695 ms |
| `ordered_map` insert then remove, 400,000 | 121 ms | 81 ms |
| `priority_queue` push and pop, 200,000 | 63 ms | 53 ms |

The first estimate (twice as fast) was wrong: the profile's time moved from the comparison functions to
the tree walk and the heap's sift itself. What is left is reading nodes that are not in the cache and
branches on random keys; a larger gain needs another structure (a B-tree), not a faster comparison.

### 5. Memory primitives work a byte at a time

`mem_copy`, `mem_eq` and `str_cmp` (`src/text.c`), and `memcpy`, `memmove`, `memset` and `memcmp`
(`src/vo_c.c`), which SQLite and Mbed TLS also use, are byte loops.

| Operation | vo | Python |
|---|---|---|
| Copy (concatenating 32 MB strings) | 3.4 GB/s | 9 GB/s |
| `find` without a match | 0.55 GB/s | 4.5 GB/s |
| Comparing equal 1 MB strings | 1.4 GB/s | |

`str_find_from` is 17% of `tests/speed/str_build.vo`.

**Fix**: loops over 8-byte words in C. In `str_find_from`, look for the first byte before comparing the
rest.

Done, measured against a build of the commit before, runs alternated:

| Operation | Before | After |
|---|---|---|
| `find` without a match, 32 MB, 20 times | 1371 ms | 60 ms |
| Concatenating 32 MB strings, 20 times | 220 ms | 125 ms |
| `==` and `<` on equal 4 MB strings | 323 ms | 179 ms |
| `slice` of one byte, 800,000 times | 35 ms | 25 ms |
| `tests/speed` programs | | 0.90 to 1.03 of before |

- `mem_copy`, `mem_eq`, `str_cmp`, `memcpy`, `memmove`, `memset` and `memcmp` work on 8-byte words
  (`LD8`, `ST8` in `src/vo.h`), then on the bytes left. `mem_copy` keeps the result of a byte-by-byte
  forward copy for overlapping ranges.
- `str_find_from` skips to the next occurrence of the first byte, 8 bytes at a time.
- A text whose every byte is the first byte of what is looked for gains nothing (the worst case is
  still the length of one times the other).
- `tests/cases/run/timeout_in_sort` relied on slow comparisons: its sort now finished in 1.5 s, before
  the 4 s limit. It sorts 2,097,152 references to strings with an 8 KiB prefix (10 s natively); the
  x86-64, ARM64 and RISC-V builds all stop within 0.2 s of the limit.
- RISC-V: `make gate`'s comparison with the assembly release, both under qemu, gives a geometric mean
  of 0.968 (limit 1.10); `str_build` 0.908. ARM64 was not compared with its earlier speed.
- SHA-256 is unchanged (200 ms for 32 MB): its time is in the vendored hash, not in copying.

### Minor

6. **Reused pages**: `new_small_page` links every slot of a page into a free list each time the page is
   reused: 7 to 9% of programs that allocate a lot (27% of a JSON round trip, which also pays the first
   touch of new memory).
   **Tried, not kept**: handing out a never-used page slot by slot, without the list. Programs that
   allocate a lot ran 0.96 to 1.02 of before, the `tests/speed` programs 0.96 to 1.01: the time in
   `new_small_page` is mostly the first read of the page's memory, which the allocations then pay
   instead. Not worth a second way to allocate in the collector.
7. **`sort` of sorted input**: no check, so a sorted list of 400,000 ints cost 17 ms.
   **Done**: one pass first; a list already in order is left as it is (under 1 ms). Case
   `run/sort_sorted`.
8. **Clock reads are system calls** (a static binary has no vDSO). The server makes three per request.
   **Not worth it**: one could go, which is well under 1% of a request (34 µs). Reading the vDSO from a
   freestanding binary is far more code than that pays for.

### Scaling limits

`vo check` takes 71 ms for 25,000 lines and grows faster than linearly above that. The largest file of
a real program so far has 493 lines.

9. **Effects**: the fixpoint in `fx_file_end` passes over every call once per level of a call chain, and
   `own_find` is a linear search: 20,000 functions take 511 ms.
10. **Test names**: `check_tests_unique` compared every pair: 12,000 tests took 413 ms.
    **Done**: the names go through a map. `vo check` of 12,000 tests: 430 ms to 20 ms. It was also 20% of
    `vo check` on the 1,000-test program of `tests/spec_speed.py`. On the same program, `str_eq_cstr`
    measured the C text's length before every comparison (17% of the time, mostly under `builtin_id`);
    it now compares as it goes. Together: 11 ms to about 7.5 ms.
11. **Locals**: `scope_find` is linear: 20,000 locals in one function take 1.8 s.

## Found by `make gate`

The gate was run for finding 5. Five things that were there before the sweep stopped it; each is fixed.

| What | Cause | Fix |
|---|---|---|
| `vo check` crashed on a variant case with fields and no name | `p_hidden_records` read the missing name | it skips the case (E0110 is reported); `parse/case_fields_without_name` |
| `vo check` crashed on an unknown effect with a scope in a type argument | `scoped_effect_arg_error` read a set without scopes | it allows none; `check/effect_arg_unknown_scoped` |
| R0014 in a replayed test read reclaimed memory (stress build: "64.1 GiB of live data") | `rp_mismatch` did not root one text while the next was allocated | rooted, and the same in `rp_mismatch_sent`; `recorded_tests_steps/mismatch` covers it |
| `spec_speed.py` failed about one run in four | the median over 31 pairs of ratios moved from -6% to +17% for one build, and `vo.spec` cost 11 to 15% of the binary's own time | the fifth fastest of 101 runs each (+5.0% to +6.6% over 12 runs); `src/spec.c` does less per requirement |
| The RISC-V speed comparison failed (ratio 26 for `closures_generics`) | the assembly release cannot read `fn(x) => ...` (spec 059), so its error exit was timed | `speed.py --baseline` skips a program the baseline cannot run, and says so |

The first two were found by the stress fuzzer; the second appeared only once the first one's new case
changed the fuzzer's inputs.

With these, every step of `make gate` passes (not in one run: `gate-step` in one, then `make test`,
`gc-check` and the three speed steps after the last fix).

## Checked, nothing found

- Startup: 1 ms.
- Console input and output: buffered, 29 `write` calls for 200,000 lines.
- Regular expressions: programs are cached, a search skips to a byte a match can start with.
- Linear, as they should be: JSON, `split`, `join`, records, variants, closures, the deque, map insert
  and remove, `text.replace`, `chars`.
