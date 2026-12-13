# Data model: First batch of shared std functions

There is no stored data. These are the records and variants the batch adds or changes;
signatures are in [contracts/functions.md](contracts/functions.md).

| Entity | Module | Fields | Rules |
|---|---|---|---|
| `Url` (changed) | std.http | `tls`, `user` (new), `host`, `port`, `target` | `user` is `""` when the URL has no user part. `host` is lower case, and an IPv6 address is stored without brackets. The clients refuse `user != ""`. |
| `Pair` | std.http | `name: str`, `value: str` | An ordered list of pairs builds a form body or a query. A name may repeat, and an empty name or value is kept. |
| `RetryOptions` | std.workers | `attempts`, `base_ms`, `max_ms`, `within_ms` | All must be at least 1, else R0012. Also `base_ms <= max_ms`. |
| `Interval` | std.collections | `start: int`, `end: int` | Half-open `[start, end)`. `interval()` refuses `start > end`, and the functions treat `start >= end` as empty. |
| `Partition[T]` | std.lists | `matching: list[T]`, `rest: list[T]` | Each list keeps the input's order. Together they hold every element once. |
| `Period` | std.time | variant: `day`, `week`, `month`, `year` | A week starts on Monday at 00:00 local time. |

**State transitions:** only in `retry`'s loop:

```text
attempt n → ok                                  → done(ok)
          → err e, not worth_retrying(e)        → done(err e)
          → err e, n = attempts                 → done(err e)
          → err e, elapsed + wait > within_ms   → done(err e)
          → err e, otherwise                    → sleep(random 0..backoff_ms(n)) → attempt n+1
```
