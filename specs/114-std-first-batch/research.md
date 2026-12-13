# Research: First batch of shared std functions

Each decision gives what was chosen, why, and what else was considered.

## R1. One spec, delivered story by story

**Decision.** The seven stories land as separate changes, in priority order:
- 1–3 (html, text, http);
- then 4–6 (path, fs, retry);
- then 7.

Each change has its own golden case and its own CHANGELOG line.

**Why.** The stories share no code except story 2's cell splitter, which story 1 does not need. A
change per story keeps each review small and lets the batch stop after any story.

**Considered.** One change for all seven: a review of about 2,000 lines, rejected.

## R2. The reference budget

**Facts.** `docs/reference.md` is at 11,693 words, and the budget is `int(words × 1.3) <= 15,200`
(`tests/ref_examples.py`). That is 15,200 today, with no slack.

**Decision.**
- One new row (the html functions went into std.text, R3):
  - `| std.path | `base`, `dir`, `ext`, `join_path`, `clean`, `relative`, `glob_match`: no effects |`
- One word each in existing rows: `retry` in std.workers, `intervals` in std.collections.
- That is about 15 words. The story-1 change cut 27 words from the std table's
  longest rows: argument lists and item names `vo doc` already lists (std.websocket's
  held-conversation names and argument lists, std.sse's, `workers.receive`'s, `security.policy`'s
  and `rule`'s, and `log_info`'s). The reference went from 11,693 to 11,666 words (~15,167 tokens),
  and `ref_examples.py` gates every later row.

**Why.** A module without a row is undiscoverable: the table is how an agent learns what exists.
Item names, on the other hand, are what `vo doc std.MODULE` is for, as the table's own header says.

**Considered.** Paths in std.fs, which costs no row. Rejected: path functions have no effects, and in
std.fs they would read as file operations.

## R3. HTML escaping in std.text, and constitution VI

**Decision.** `text.html_escape` and `text.html_unescape` only, in std.text (decided with the user,
2026-12-13). A `std.html` module was first planned; spec 053 removed a `std.html` (templates) and
`tests/cases/check/std_html_gone` asserts that the module does not exist, so the name stays free.
std.web was also considered: a program that only sends mail or reads a feed would have to import it.

**Why.** VI keeps pages and templates out of the core and keeps HTTP in.
- An escaper is the security primitive under every HTML a service sends: mail bodies, an error page,
  an attribute in a redirect page.
- An entity decoder is how an integration reads a fetched page's title or a feed's text.
- Neither renders anything.

**Considered.**
- A tokenizer: kvitter's tests and veamo's renderer have one, but it serves rendering and scraping.
  It goes in a package.
- Templates: excluded by VI.

## R4. The entity table

**Decision.**
- **The set:** the 252 entities of the HTML 4.01 DTD entity sets (`HTMLlat1`, `HTMLsymbol`,
  `HTMLspecial`) plus `apos`, with HTML 5's `lang` and `rang` (U+27E8, U+27E9): they are the only two names whose
  HTML 4 and HTML 5 code points differ, and browsers decode the HTML 5 ones.
- **Generation:** the table is written into `std/text.vo` as one `match` over string literals, by a
  developer script `tools/html_entities.py`, from the pinned W3C files, checked by SHA-256.
- **Licence:** the generated block names its source. Entity names and code points are facts, so no
  third-party code is vendored. This is the same pattern as the Unicode width table (spec 088).

**Why.** A `match` compiles to a lookup, and vo has no list or map constants (veamo finding 8,
declined), so a table built at run time would be rebuilt on every call.

**Considered.**
- The 2,231 HTML 5 names: about ten times the table, for names rare in what services read.
- A hand-typed list: no way to check or regenerate it.

## R5. Columns without splitting a character: one builtin

**Decision.** A new builtin `__text_cells(s) -> list[str]` in `src/text_width.c`. It splits `s` into
the units `rt_text_width` counts as one: a base character with its marks, VS15/VS16 and modifiers,
an emoji ZWJ sequence, a regional-indicator pair.
- It shares that function's rules (one loop, two outputs), so the width of a cell is exactly what
  `display_width` counts.
- `truncate`, `fit_columns`, `wrap`, `align_left` and `align_right` are vo over cells.

**Why.** veamo's 10-character re-measuring window (`width.vo:5`) shows what doing this from vo alone
costs. The rules already live in C, so a second copy in vo would drift.

**Considered.** Full UAX #29 grapheme segmentation: more than the cases `display_width` handles, and
the two must agree.

## R6. Character classes

**Decision.**
- **`is_letter`** uses Unicode 16 general category L (Lu, Ll, Lt, Lm, Lo), as ranges generated into
  `src/text_width_table.c` by extending `tools/unicode_width.py` (same pinned `UnicodeData.txt`).
  It is read through the builtin `__text_letter(c) -> bool`.
- **`is_space`** uses White_Space (25 code points), as a vo `match`.
- **`is_digit`** compares bytes in vo.

**Why.** Category L is about 650 ranges, which is too many for vo literals per call. The generator
and its hash pinning already exist.

## R7. `Url.user` and IPv6

**Decision.**
- **The record:** `Url` gains `user: str`.
- **Parsing:**
  - `parse_url` accepts `user@` (and `user:password@`). `user` is everything before the last `@` of
    the authority, percent-decoded no further.
  - It accepts `[IPv6]` hosts and stores the address without brackets, lower-cased.
- **The clients** (`get`, `post`, `send`, ...) refuse a URL whose `user` is not `""`.
- **IPv6 at connect time:** std.tcp has no IPv6 (no `AF_INET6` in `src/`), so a client given an
  IPv6 host answers the error parse_url gives today, `IPv6 addresses are not supported: ...`, at
  connect time.
- **Existing literals:** the 18 `new Url { ... }` literals in `tests/`, `std/` and `examples/` gain
  `user: ""`.
- **CHANGELOG:** "`Url` has a field `user`: add `user: ""` to a `new Url`."

**Why.** kvitter's `flags.vo:96-127` needs to see the user part (a deceptive link) and to parse
IPv6. A refusal is what it cannot work around today.

**Considered.** A separate `parse_authority`, which avoids the record change. Rejected because it
would be two URL parsers, and the record change is mechanical.

## R8. Form and query encoding

**Decision.**
- **The pair:** a new record `http.Pair { name: str; value: str }`.
- **Encoding:** `form_encode(pairs: list[Pair]) -> str` and `with_query(path: str, pairs:
  list[Pair]) -> str`, both through `percent_encode`.
- **Spaces** are written `%20`.
- **Decoding:** std.web's form decoding is unchanged; it already reads `%20` and `+`.

**Why.** One record serves bodies and queries. `map[str, str]` loses order and repeated names.

**Considered.**
- `list[Header]`, which needs no new type but names a header where none is meant.
- `+` for space: valid only in form bodies.

## R9. Header lookup

**Decision.** `http.header_in(headers: list[Header], name: str) -> Option[str]`.
`response_header` and `request_header` stay exported, and their bodies become one call to it.
std.web's own lookups switch to it.

**Why.** One function covers `BytesRequest` and every header list without overloading (constitution
I). Removing the two existing functions would break programs for no gain.

## R10. `std.path`

**Decision.** A new `std/path.vo`, pure vo, no effects, with `/` as the only separator. Rules as in
spec story 4. Glob:
- `*` and `?` stop at `/`;
- a segment that is exactly `**` matches zero or more segments;
- matching is segment by segment, backtracking only at `**`.

**Why.** Every target platform is Linux, so one separator suffices. voke's `paths.vo` is the tested
shape, so the rules follow it.

## R11. File operations: two native operations, the rest in vo

**Decision.**

| Function | How | Event kind |
|---|---|---|
| `write_atomic(path, b)` | new native op: a temporary file `.NAME.vo-tmp-RANDOM` beside `path`, opened `O_CREAT\|O_EXCL` with mode 0600, written, `fsync`, `fchmod` to the mode below, then `renameat2(..., 0)` over `path`. On any failure the temporary file is unlinked. | `write_atomic` (new) |
| `real_path(p)` | new native op: open `O_PATH` beneath the scope (as `rt_open_file` does), then read `/proc/self/fd/N`; outside every scope is an `err` (spec 112) | `real_path` (new) |
| `set_mode` on a directory | op 8 drops its regular-file check (op 7, `set_executable`, keeps it) | `set_mode` (existing) |
| `delete_tree` | vo: `list_dir` and `delete`, depth first; a link entry is deleted, never entered | existing `list_dir`, `delete` |
| `copy(from, to)` | vo: `read_bytes`, then the native atomic write with `mode(from)` | existing, plus `write_atomic` |
| `copy_tree` | vo: a walk over `list_dir`, `make_dir`, `copy`; a link entry is an `err` | existing |
| `walk_relative(dir, skip)` | vo over `list_dir` | existing `list_dir` |

- **The temporary file's mode:** the replaced file's mode, or `0666 & ~umask` for a new file. The
  internal operation takes an optional mode text, which `copy` uses so that a private source is
  never written readable.
- **Scope checks:** every new path argument is registered in `check_effects.c`'s `std_targets` for
  static scope checking.
- **Event names:** the two new event kinds are appended to `replay.c`'s names. That is an additive
  schema change (constitution II), and the record and replay contract documents gain them.
- `ponytail:` `write_atomic` syncs the file but not its directory. After a crash the rename may be
  lost while the old file stays whole. Add a directory `fsync` if a program needs the rename itself
  to be durable.

**Why.** Only an atomic replace and resolving links need the kernel. Everything else composes
existing operations, which already carry the scope, link and recording rules. voke shells out for
exactly these.

**Considered.**
- `O_TMPFILE` plus `linkat`: `linkat` cannot replace an existing file.
- A replacing `rename`: changing it breaks `rename`'s documented refusal. And `write_atomic` covers
  every place voke used delete-then-rename (`store.vo:109`, `:217`).

## R12. Retry

**Decision.**
- **The options:** a record `RetryOptions { attempts, base_ms, max_ms, within_ms }`.
- **The signatures:**
  - `retry[T, X, E: effects](options: RetryOptions, worth_retrying: fn(X) -> bool, f: fn() ->
    result[T, X] uses E) -> result[T, X] uses clock, random, E`;
  - `backoff_ms(attempt, base_ms, max_ms) -> int`, pure, saturating;
  - `supervise[E: effects](f: fn() -> result[void] uses E, base_ms: int, max_ms: int, on_error:
    fn(str) uses E) -> result[void] uses clock, E`.
- **Waiting** is `time.sleep`, which under `vo test` moves the fixed clock at once.

**Why.**
- Effects are static, so jitter cannot be optional without either a second function or `random` in
  every signature. Full jitter is the recommended default, so it is always on, and there is one
  function.
- The error type is generic, so typed errors (spec 032) retry by kind.
- A budget relative to the first call is clearer than an absolute deadline, and it is testable.

**Considered.**
- A `jitter: bool` field: it needs `random` regardless.
- Interrupting a running attempt at the deadline: that needs `with_deadline`'s separate worker, whose
  changes the caller does not see, so it is left to the caller.

## R13. Intervals in std.collections

**Decision.**
- **The type:** `Interval { start: int; end: int }` and `interval(start, end) -> result[Interval]`
  (`err` when `start > end`).
- **The functions:** `overlaps`, `in_interval`, `merge_intervals` and `subtract_intervals`.
- **Invalid literals:** an `Interval` built by a literal with `start >= end` is treated as empty by
  every function, so a direct `new Interval` cannot cause a wrong answer.
- **The algorithms:**
  - merging sorts by start, O(n log n);
  - subtracting merges both lists and sweeps them, O((n + m) log(n + m)).

**Why.** The std.collections row already covers "ranges", so a new module would cost a reference
row. The functions are generic over ints, ms included.

## R14. Durations, period bounds and business days in std.time

**Decision.**
- **Durations:**
  - `parse_duration(s) -> result[int]`, with the grammar `(<digits>(d|h|m|s|ms))+`, units in
    descending order, each at most once, and no sign or spaces;
  - `duration_text(ms) -> str`, the shortest text in that grammar.
- **Periods:** `variant Period { day; week; month; year; }`. `start_of(ms, p: Period, z: Zone) ->
  int` and `end_of(...) -> int`:
  - local fields come from `in_zone`;
  - the period's local start is converted back with `from_local`;
  - `skipped(t)` gives `t`, and `repeated` gives `first`.
- **Business days:** `add_business_days(date, n, holidays: list[int]) -> int` and
  `business_days_between(a, b, holidays) -> int`.
  - Dates are UTC midnights as `time.date` gives them, and the weekday comes from `from_ms`.
  - A date that is not a UTC midnight is R0012.
  - Both step day by day: O(days + holidays) per call. `ponytail:` add a weeks shortcut if a
    program counts across years.

## R15. List helpers

**Decision.**
- `top_k_by` sorts a copy with `sort_by_desc` and slices it: O(n log n), stable.
- `unique_by` uses a `set[K]`.
- `partition` returns `Partition[T] { matching: list[T]; rest: list[T] }`.
- `chunks(xs, n)` makes `slice`s, with R0012 for `n < 1`.

**Why.** These are the simplest correct versions. A heap-based top-k is only worth it for very large
lists.

## R16. Testing

**Decision.**
- **A golden case per story** under `tests/cases/library/`:
  - `html_text`, `text_columns`, `http_helpers`, `paths`; for fs, the step cases
    `fs_steps/operations` and `fs_steps/operations_replay` (files and links set up by steps);
  - `retry`, as `test {}` under the fixed clock and seed;
  - `intervals_lists_durations`, as `test {}` with `prop` cases for the rules of SC-002 and SC-003.
- **Each must fail before its change** (the names are E0201 today).
- **Doc examples** for every function, which `vo test` runs.
- **A script `tests/std_batch.py`** cross-checks against independent sources:
  - `text.html_unescape` against Python's `html.unescape`, restricted to the HTML 4 names;
  - `is_letter` against Python's `unicodedata`, limited to code points assigned in both versions;
  - 10,000 random round trips (SC-002).
- **New `tools/quick.sh` areas:** `html` and `path`. The existing areas `text`, `http`, `fs`,
  `workers`, `time` and `collections` gain the new case names.
- **A golden case per program function SC-001 names**, reproducing that program's examples, in the
  case of its story.

## R17. Misuse is R0012, from `requires`

**Decision.** An argument outside a function's domain (a `columns` below 1, a string that is not one
character, `chunks` below 1, a negative duration, retry options below 1, a date that is not a UTC
midnight) is a `requires` clause, so the program stops with R0012 at the call. The trace starts at the
caller, as std.decimal's and std.time's preconditions do.

**Why.** vo code in std cannot raise R0007: only builtins do. R0012 names the failed condition and the
function, and it points at the caller's line. Decided during implementation (2026-12-13); the plan
first said R0007.

## R18. Names that std or the builtins already use

**Decision.** `tests/std_names.py` (spec 056) forbids a name exported by two modules, and E0202 forbids
redefining a builtin. So `text.fit` is `fit_columns` (std.image has `fit`), `path.normalize` is
`clean` (std.decimal has `normalize`; Go's name), `path.join` is `join_path` (`join` is a builtin), and
`collections.contains` is `in_interval` (std.text has `contains`). Found during implementation
(2026-12-13).

## R19. File operations as built

**Decision.** The plan's `__fs_atomic` builtin is not needed: `__fsb` gains op 4 (an atomic write
keeping the replaced file's mode, else 644) and op 5 (the same at 600, for `copy`, which then sets
the source's bits, so a private source is never written readable). `real_path` is `__fs` op 9 over
`rt_check_path` and `rt_resolve`, the runtime's own scope and link rules, not a `/proc` read.
`delete_tree` calls `delete` first, which refuses a scope directory with R0010 before anything is
deleted. `copy_tree` compares the paths as written and cleaned: comparing real paths would need
`file.read` on the destination (`ponytail:` a destination reached through a link into the source is
not seen). Decided during implementation (2026-12-13).
