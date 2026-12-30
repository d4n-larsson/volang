# Results

2026-12-30. `http.fetch` is built as D1 to D9 say, with the additions below.

## Success criteria

| | Result |
|---|---|
| SC-001 | In a copy of kvitter, `src/previews.vo` went from 422 lines to 275: `fetchable`, `redirect_target`, `answer_of` and the old `read_page` became one call and a check of the status and content type. Its other preview tests pass; the five that tested those functions went with them |
| SC-002 | 10,000 random URLs, 60% of them around the ends of refused ranges, 30% with a redirect to another: 1,787 connections, none to a refused address, in the servers' notes and in `strace`'s list of `connect` calls. With the check taken out of the runtime, the same test finds hundreds |
| SC-003 | `make test` passes: 1,804 golden cases and 103 scripts, 0 failures |

FR-002: the first and last address of 15 ranges, and the 26 public ones beside them, by address and by name.
`tests/fetch.py` runs in a network of its own where every address is this machine, so a connection to a refused address would
succeed and be seen. It needs `unshare -rnm` and is left out where that is not allowed; `tests/cases/http/fetch_refused.vo` needs nothing.
The ranges, names, redirects and limits also pass on aarch64 and riscv64 under qemu, in the ASan and UBSan build, and
under GC stress at interval 1. That last found an unreleased root when a host was outside the scope; it is fixed.

### What differs in kvitter's copy

- A redirect to a relative path (`page2`) is followed; it was refused.
- A link to a public IPv4 address, or to a single name with a public address, is fetched; both were refused by their looks.
- A link that will be refused is queued as a job and refused there, not before it.

### An older bug: a TLS peer could outlast every limit

vo looked at the clock only when a read had to wait. A TLS 1.3 server that sends session tickets faster than they are
read never makes it wait, so neither `deadline_ms`, a call's own time limit nor `--timeout` ended the read. All
of std's TLS clients read through the same code. `tls_recv` now checks both limits before each read. With each of
the program's reads slowed by a millisecond, so that the server is always ahead, the old build was still reading when it was
killed after 10 seconds; the new one stops at the deadline of 2. `tests/fetch.py` has this as a test. The check
costs little: receiving 100 MiB took 2.14 s of processor time before and 2.16 s after, the best of 15 runs each, and single
runs vary by far more.

## Choices the spec left open

- **A first URL outside the `net` scope is an `err` too**, not only a redirect's (D8). An outsider chose that one as well.
- **`192.88.99.0/24`** (6to4 relays) is refused. IANA's registry calls it deprecated and doesn't say whether it is reachable.
  `192.0.0.0/24` is refused whole, with its two reachable anycast addresses.
- **A redirect's body is not read**, so a slow one costs nothing.
- **Dropped headers stay dropped** when a later redirect leads back to the first host.
- **`http` to `https`** counts as another scheme, so secret-like headers are dropped there as well.
- **`0177.0.0.1`** is read as `177.0.0.1`, as `std.http` always has. It is that address that is checked and connected to.
