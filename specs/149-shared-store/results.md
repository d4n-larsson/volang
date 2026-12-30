# Results

2026-12-30. Rate limits (Story 1) are built. The cache (Story 2) is declined for now, after the measurement D1 asks
for, below.

## Story 1: what was built

- `std.shared`: `limit(name, count, window_ms)`, a plain value, and `take(limit, key) -> result[void, int]`.
- `std.web`: the step `rate_limit(prefix, limit, key)` (429 with `Retry-After` in whole seconds, rounded up) and
  `peer_address(r)`, since `r.peer` has the port, which differs for each connection.
- The effect `shared`, the fourteenth (the spec said thirteenth).
- One table of 16 MiB for all limits, 8,192 groups of 64 places, in `src/rt_shared.c`. It keeps a salted SHA-256 of the limit
  and key, never the key. A recording has the limit's name and the answer.
- The lock that outlives a dead worker, from the metrics registry, is now shared by both (`lock_shared` in `src/sys.c`).

Choices the spec left open:

- **A fixed window from a key's first use.** Up to twice the count can pass around a window's end. The documentation says so.
- **A limit is its name, count and window.** Two limits that agree on all three are one.
- **All limits share the room.** One limit flooded with keys can therefore refuse new callers of another; those counted stay.
- **A window is at most a year.**

## Success criteria

| | Result |
|---|---|
| SC-001 | 1,000 rounds of 100 requests at once, 4 workers: exactly 10 passed in each, on x86-64, and on aarch64 and riscv64 under qemu |
| SC-002 | 138.7 µs a request at the median without a limit, 140.8 with one (10,000 each, x86-64, one client). `take` itself: 0.64 µs |
| SC-003 | 1,000,000 keys: 524,288 counted, the rest refused, 16.0 MiB; the 100,000 counted first stayed counted |
| SC-004 | GC stress at interval 1 passes on the cases of `tests/cases/shared`. `make test` passes |

FR-004: the stress build's workers end themselves at each of four points while holding the table (`die_at`). The next request takes the
lock over, and the count is what was written before the death. Workers killed at random moments, 200 times, never let more than the limit through.

## D1: what a cache could save

kvitter at 0.43.0, from a private copy, with a PostgreSQL 17 of its own and made-up data (`prototype/`): 300 signed-in page
loads, with the requests the wide layout makes. Every page asks for the day's hashtags and for people to follow. One client.

| Users, posts a day | A page | People to follow | Hashtags |
|---|---|---|---|
| 20, 20 | 17 ms | 21% | 14% |
| 200, 500 | 29–48 ms | 47% | 12–13% |
| 2,000, 5,000 | 88–115 ms | 78–82% | 8–10% |
| 20,000, 50,000 | 741–772 ms | 91% | 7–8% |

- **By its letter, D1 is met**: people to follow takes over 15% at every size and may be a minute old. Hashtags alone do not reach 15%.
- **Hashtags need no shared cache.** The answer is the same for everybody, so each worker can keep it in its context, as
  kvitter keeps `used_ms`. Tried in the copy with two fields: the median request went from 3.8, 9.2 and 54.5 ms (the three larger
  sizes) to 1.8, 1.3 and 1.3 ms. The cost is one query a minute for each of 16 workers instead of one in all.
- **People to follow is one answer per person.** A shared cache saves only when the same person opens several pages
  within its time to live, and it must be emptied when they follow somebody. Its query counts followers for every user
  each time. One rewrite with the same answers took 107 ms instead of 635 at the largest size, but 198 instead of
  90 at 2,000 users, where PostgreSQL chose a poor plan (41 ms in the database with another plan). So the
  query can be improved, but that is not finished.
- **vopodium was not timed.** By its source, its fetches from other sites run in the background function and are stored, apart from
  signing in and an administrator's import, so no ordinary request waits for one.

The sizes are guesses. kvitter's `pg_stat_statements` in production has the real shares; it was not read.

**Recommendation: do not build Story 2 now.** The one answer that qualifies has a query to fix first, and the one
that suits a cache is served by what exists. Take it up again when a service has an answer that is dear, needed by many
callers, and either too dear to compute once per worker or has too many keys for each worker to keep.

**Decision (2026-12-30): declined for now**, for the reasons above.
