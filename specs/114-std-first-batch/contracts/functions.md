# Contract: new and changed std items

This is the public surface; each item gets a doc comment with runnable examples. The function
behaviour is defined in spec.md, and the decisions in research.md.

## std.text, HTML — story 1

```vo
export fn html_escape(s: str) -> str
export fn html_unescape(s: str) -> str
```

There is no `std.html` module (spec 053; research R3).

## std.text — story 2

```vo
export fn truncate(s: str, columns: int, ellipsis: str) -> str
export fn fit_columns(s: str, columns: int) -> str
export fn wrap(s: str, columns: int) -> list[str]          # R0012 when columns < 1
export fn align_left(s: str, width: int) -> str            # CHANGED: pads by columns
export fn align_right(s: str, width: int) -> str           # CHANGED: pads by columns
export fn is_letter(c: str) -> bool                        # R0012 unless exactly one character
export fn is_digit(c: str) -> bool                         # R0012 unless exactly one character
export fn is_space(c: str) -> bool                         # R0012 unless exactly one character
export fn has_control(s: str, allow_newline: bool) -> bool
export fn strip_control(s: str, keep_newline: bool) -> str
export fn squish(s: str) -> str
export fn slug(s: str) -> str
export fn distance(a: str, b: str) -> int
export fn closest(s: str, options: list[str], max_distance: int) -> option.Option[str]
```

There are also two builtins, internal (double-underscore names, not in the reference):
`__text_cells(s) -> list[str]` and `__text_letter(c: int) -> bool`. Story 5 adds none: `__fsb` gains
ops 4 and 5 (atomic writes) and `__fs` op 9 (`real_path`) (research R19).

## std.http and std.web — story 3

```vo
# std.http
export record Pair { name: str; value: str; }
export record Url { tls: bool; user: str; host: str; port: int; target: str; }   # CHANGED: user
export fn form_encode(pairs: list[Pair]) -> str
export fn with_query(path: str, pairs: list[Pair]) -> str
export fn header_in(headers: list[Header], name: str) -> option.Option[str]
export fn resolve_url(base: str, reference: str) -> result[str]
export fn parse_url(url: str) -> result[Url]              # CHANGED: user parts, [IPv6] hosts

# std.web
export fn bearer_token(value: str) -> option.Option[str]
export fn text_reply(status: int, content_type: str, body: str) -> http.Response
export fn with_response_header(resp: http.Response, name: str, value: str) -> http.Response
```

The clients `get`, `post`, `send` and their `_bytes` forms, and `send_stream`, refuse a URL with a
user part. They return `err("credentials in a URL are not sent: URL")`.

## std.path (new module) — story 4

```vo
export fn base(p: str) -> str
export fn dir(p: str) -> str
export fn stem(p: str) -> str
export fn ext(p: str) -> str
export fn clean(p: str) -> str
export fn join_path(a: str, b: str) -> str
export fn relative(root: str, p: str) -> result[str]
export fn glob_match(pattern: str, p: str) -> bool
```

## std.fs — story 5

```vo
export fn write_atomic(path: str, b: bytes) -> result[void] uses file.write
export fn delete_tree(path: str) -> result[void] uses file.read, file.delete
export fn copy(from: str, to: str) -> result[void] uses file.read, file.write
export fn copy_tree(from: str, to: str) -> result[void] uses file.read, file.write
export fn walk_relative[E: effects](dir: str, skip: fn(str) -> bool uses E) -> result[list[str]] uses file.read, E
export fn real_path(p: str) -> result[str] uses file.read
export fn set_mode(path: str, bits: str) -> result[void] uses file.write   # CHANGED: directories too
```

Static scope targets are added to `std_targets` in `src/check_effects.c`:

| Function | Argument | Effect | Kind |
|---|---|---|---|
| `write_atomic` | 0 | file.write | file |
| `delete_tree` | 0 | file.delete | dir |
| `delete_tree` | 0 | file.read | dir |
| `copy` | 0 | file.read | file |
| `copy` | 1 | file.write | file |
| `copy_tree` | 0 | file.read | dir |
| `copy_tree` | 1 | file.write | dir |
| `walk_relative` | 0 | file.read | dir |
| `real_path` | 0 | file.read | file |

**Recording.** There are two new event kinds, `write_atomic` and `real_path`.
- They are appended to the kind names, which is additive, within schema 1.
- `write_atomic` records the path and the result, as `write_file` does.
- `real_path` records the path and the resolved text. Replay returns that text and touches no file.

## std.workers — story 6

```vo
export record RetryOptions { attempts: int; base_ms: int; max_ms: int; within_ms: int; }
export fn backoff_ms(attempt: int, base_ms: int, max_ms: int) -> int
export fn retry[T, X, E: effects](options: RetryOptions, worth_retrying: fn(X) -> bool, f: fn() -> result[T, X] uses E) -> result[T, X] uses clock, random, E
export fn supervise[E: effects](f: fn() -> result[void] uses E, base_ms: int, max_ms: int, on_error: fn(str) uses E) -> result[void] uses clock, E
```

## Story 7

```vo
# std.collections
export record Interval { start: int; end: int; }
export fn interval(start: int, end: int) -> result[Interval]
export fn overlaps(a: Interval, b: Interval) -> bool
export fn in_interval(i: Interval, x: int) -> bool
export fn merge_intervals(xs: list[Interval]) -> list[Interval]
export fn subtract_intervals(xs: list[Interval], ys: list[Interval]) -> list[Interval]

# std.lists
export record Partition[T] { matching: list[T]; rest: list[T]; }
export fn top_k_by[T, C: ordered, E: effects](xs: list[T], k: int, key: fn(T) -> C uses E) -> list[T] uses E
export fn unique_by[T, K: key, E: effects](xs: list[T], key: fn(T) -> K uses E) -> list[T] uses E
export fn partition[T, E: effects](xs: list[T], f: fn(T) -> bool uses E) -> Partition[T] uses E
export fn chunks[T](xs: list[T], n: int) -> list[list[T]]

# std.time
export variant Period { day; week; month; year; }
export fn parse_duration(s: str) -> result[int]
export fn duration_text(ms: int) -> str
export fn start_of(ms: int, p: Period, z: Zone) -> int
export fn end_of(ms: int, p: Period, z: Zone) -> int
export fn add_business_days(date: int, n: int, holidays: list[int]) -> int
export fn business_days_between(a: int, b: int, holidays: list[int]) -> int
```

## Language reference

| Row | Change |
|---|---|
| std.path | new: `base`, `dir`, `ext`, `join_path`, `clean`, `relative`, `glob_match`: no effects |
| std.workers | `retry` added to the list |
| std.collections | `intervals` added |

These cost at most +15 words, offset by at least as many cut from item names in the longest rows
(research R2). No builtin, syntax, schema version or code changes, so the error catalogue is
unchanged.
