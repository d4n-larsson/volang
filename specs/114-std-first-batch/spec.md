# Feature Specification: First batch of shared std functions from the apps sweep

**Feature Branch**: `114-std-first-batch`

**Created**: 2026-12-13

**Status**: Implemented (2026-12-13; not released)

**Input**: the first batch of `docs/reports/feedback-std-sweep-2026-12-13.md` (finding 18, "The order"):
findings 1–5, retry (7, widened in 18), and the pure functions of 18. The vo programs in
`~/dev/priv` wrote this code by hand, most of it in two or more programs:

| Area | Written by hand in | Today in std |
|---|---|---|
| HTML escaping and entities | kvitter (3 places), veamo (3, one a 75-line entity decoder), vositegen | nothing |
| Truncate, wrap and fit by column; character classes; control characters | kvitter, veamo, voke, vositegen | `display_width` only; `align_*` count characters |
| Form and query encoding, header lookup, URL resolution | veamo, kvitter (6 header lookups), vorelay, vo-e2e, vositegen | form decoding is private; header lookups only on `Request` and `Response` |
| Paths | voke (150 lines), vositegen (`dirname` three times) | nothing |
| Atomic write, recursive delete, copy, walk options, real path | voke (shells out to `rm -rf`, `pwd -P`, `realpath`), vositegen, veamo (`chmod` on a directory) | `rename` refuses to replace; `set_mode` refuses directories |
| Retry with backoff | veamo, vorelay, kvitter | nothing |
| Intervals, list helpers, durations, period bounds, business days | no vo program yet; the generic candidates list (finding 18) | `lists.group_by`, `sort_by` |

Review (2026-12-13), decisions taken by default and open to change:
- **One spec, seven stories.** Each story ships on its own: the plan and the tasks may deliver them in
  any order, story by story.
- **HTML escaping and entities are `text.html_escape` and `text.html_unescape`, not a module.**
  Decided with the user on 2026-12-13: spec 053 removed a `std.html` (templates) and asserts that the
  module does not exist (`tests/cases/check/std_html_gone`), so the name is not reused. Constitution
  VI puts pages and templates outside the core. Escaping is a security primitive for what a service
  sends: HTML mail bodies, error pages, and text inside attributes. Decoding entities is for reading
  pages and feeds an integration fetched. No tokenizer, no templates, no HTML-to-text: those stay in
  packages.
- **No new functions where one already covers it:**
  - `delete_tree` on a missing path succeeds, and it deletes a lone file too, so there is no
    separate `delete_if_exists`;
  - `fs.info(p)` already says whether a path is a file, so there is no `is_file`;
  - `make_dir` already creates missing parents, so finding 5's "make_dir with parents" is dropped,
    and only directories in `set_mode` is new;
  - `real_path(".")` is the working directory, so there is no `working_dir`.
- **No overloading (constitution I).** Header lookup is one function over `list[Header]`, which
  covers `Request`, `BytesRequest` and `Response` alike through their `headers`.
- **The pure functions of story 7 have no vo user yet.** They are in on the user's decision of
  2026-12-13: the generic candidates list is better evidence of future need than eight programs.
  The plan's Constitution Check must answer V (YAGNI) for them.
- **Out of this spec:**
  - SHA-1, HMAC-SHA1 and base32 (finding 10);
  - state shared across workers (finding 18);
  - webhooks and bounded fetch (12, 13);
  - CSV, `text.fill` and terminal styling (14);
  - `std.args` (finding 6, a separate spec: a record of flags read like a JSON body needs a design
    of its own).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Escaping and reading HTML text (Priority: P1)

A developer puts user text into an HTML mail body or an attribute, or reads the title of a page an
integration fetched, without writing an escaper or an entity table.

**Why this priority**: three programs wrote it, one left `'` unescaped, and a wrong escaper is an
injection bug.

**Independent Test**: `tests/cases/library/html_text`.

**Acceptance Scenarios**:

1. `text.html_escape(s)` replaces `&`, `<`, `>`, `"` and `'` with `&amp;`, `&lt;`, `&gt;`, `&quot;` and
   `&#39;`, and leaves everything else as it is. The result is safe both as element text and inside
   a quoted attribute.
2. `text.html_unescape(s)` decodes:
   - the named references of HTML 4 plus `&apos;`, with HTML 5's code points for `&lang;` and
     `&rang;` (U+27E8, U+27E9, as browsers decode them);
   - decimal and hex numeric references (`&#233;`, `&#xE9;`).

   A reference it does not know is left as written. A numeric reference to 0, a surrogate or a
   value above U+10FFFF becomes U+FFFD.
3. `html_unescape(html_escape(s)) == s` for every text.

---

### User Story 2 - Text by columns, character classes and control characters (Priority: P1)

A developer cuts a title to fit a column, wraps a paragraph for a plain-text mail or a terminal,
checks what kind of character they have, and keeps control characters out of stored text, all
correct for wide characters and emoji.

**Why this priority**: four programs wrote these, and std's `align_*` miscount CJK and emoji.
veamo's `html.safe` is security work: it stops untrusted text from driving a terminal.

**Independent Test**: `tests/cases/library/text_columns`.

**Acceptance Scenarios**:

1. **Truncating:** `text.truncate(s, columns, ellipsis)`.
   - When `s` fits, it is unchanged.
   - Otherwise the result is the longest start of `s` that, followed by `ellipsis`, fits in
     `columns`, without its trailing white space, then `ellipsis`: `truncate("hello world", 7, "…")`
     is `"hello…"`.
   - It never splits a character or a sequence `display_width` counts as one (a combining mark, an
     emoji ZWJ sequence, a flag).
2. **Fitting:** `text.fit_columns(s, columns)` is `truncate(s, columns, "…")` padded with spaces to exactly
   `columns` columns.
3. **Wrapping:** `text.wrap(s, columns)` gives lines of at most `columns` columns.
   - Lines break at spaces, and the spaces at a break are dropped; a run of spaces between two words
     on one line becomes one.
   - A newline in `s` is a break.
   - A word wider than `columns` is split at character boundaries.
4. **Aligning:** `text.align_left` and `text.align_right` pad by columns, not characters. For ASCII
   the result is unchanged.
5. **Character classes:** `text.is_letter(c)`, `is_digit(c)` and `is_space(c)` each take one
   character.
   - `is_letter` is any Unicode letter (general category L).
   - `is_digit` is ASCII `0`–`9` only.
   - `is_space` is Unicode White_Space.
   - A string that is not exactly one character is R0012: a `requires` at the call.
6. **Control characters:** `text.has_control(s, allow_newline)` and
   `text.strip_control(s, keep_newline)` treat C0 (U+0000–U+001F), DEL and C1 (U+0080–U+009F) as
   control characters. `\n` is allowed or kept only when the flag says so.
7. **Collapsing white space:** `text.squish(s)` turns each run of Unicode white space into one space
   and trims both ends.
8. **Slugs:** `text.slug(s)` lower-cases letters, keeps letters and digits, and turns each run of
   anything else into one `-`, with none at either end.
   - `"Effects & Scopes!"` is `"effects-scopes"`.
   - `"Åsa går"` is `"åsa-går"`.
9. **Edit distance:**
   - `text.distance(a, b)` is the optimal-string-alignment distance over characters: insert,
     delete, substitute, or swap two neighbours.
   - `text.closest(s, options, max_distance)` gives the option nearest to `s` within
     `max_distance`, the first one on a tie, or none.

---

### User Story 3 - Building requests and reading headers and URLs (Priority: P1)

A developer builds a form body or a query string from values, finds a header in any header list,
resolves a `Location` against the URL it came from, reads a URL that has a user part or an IPv6
host, reads a bearer token, and answers with text, all without concatenating or parsing by hand.

**Why this priority**: kvitter's tests built a form body with no encoding at all, and header lookup
was written 6 times.

**Independent Test**: `tests/cases/library/http_helpers`.

**Acceptance Scenarios**:

1. **Encoding forms:** `http.form_encode(pairs)` encodes each name and value as `percent_encode`
   does, as `name=value` joined with `&`.
   - The pairs keep their order, and a name may repeat.
   - A space is `%20`, so the same text is a valid form body and a valid query.
   - What std.web's form decoding reads back is the original pairs.
2. **Adding a query:** `http.with_query(path, pairs)` appends `?` and the encoded pairs. When `path`
   already has a query, it appends `&` instead. No pairs means `path` unchanged.
3. **Finding a header:** `http.header_in(headers, name)` is the first header whose name equals
   `name` ignoring ASCII case, or none.
4. **Resolving a URL:** `http.resolve_url(base, ref)` resolves as RFC 3986 section 5 says:
   - an absolute URL is taken as it is;
   - `//host/p` keeps the base's scheme;
   - `/p` keeps the base's authority;
   - a relative path merges with the base's path and removes `.` and `..`;
   - `?q` keeps the base's path.

   A base that is not an http(s) URL is an error value.
5. **User parts:** `http.parse_url` accepts a user part, which the result now has in a `user`
   field: `""` when there is none, without the `@`.
6. **IPv6 hosts:** `http.parse_url` accepts `[IPv6]` hosts, with `host` holding the address without
   brackets.
7. **What the clients refuse:**
   - std.http's clients refuse a URL with a user part, with an error value saying credentials in a
     URL are not sent.
   - For an IPv6 host they answer as they do today when they cannot connect to it.
8. **Bearer tokens:** `web.bearer_token(value)` reads an `Authorization` value. It is the token when
   the value is `Bearer`, in any case, then spaces, then token68 characters, and none otherwise.
   `bearer_auth` uses it.
9. **Text replies:**
   - `web.text_reply(status, content_type, body)` is a response with that status, content type and
     text.
   - `web.with_response_header(resp, name, value)` adds a header to a response, as `with_header`
     does to a request.

---

### User Story 4 - Paths (Priority: P2)

A developer takes paths apart and puts them together (base name, directory, extension, join,
clean, relative, glob), as pure functions, on any machine.

**Why this priority**: voke wrote 150 lines of it, and vositegen wrote `dirname` three times.

**Independent Test**: `tests/cases/library/paths`.

**Acceptance Scenarios**:

1. **Taking a path apart:**
   - `path.base("a/b.txt")` is `"b.txt"`;
   - `path.dir("a/b.txt")` is `"a"`, `dir("b.txt")` is `"."` and `dir("/a")` is `"/"`;
   - `path.stem("a/b.tar.gz")` is `"b.tar"`;
   - `path.ext("a/b.tar.gz")` is `".gz"`;
   - `ext(".bashrc")` and `ext("Makefile")` are `""`.
2. **Normalizing:** `path.clean(p)` removes `.` segments, empty segments and `x/..` pairs.
   - A relative path keeps its leading `..`.
   - `/..` is `/`.
   - The empty path is `.`.
3. **Joining:** `path.join_path(a, b)` is `clean(a + "/" + b)`. An absolute `b` is joined under `a`,
   not taken instead of it, so a joined path never leaves `a` through a leading `/`.
4. **Relative paths:** `path.relative(root, p)` is the path from `root` to `p` and may start with
   `..`.
   - Both must be absolute or both relative; otherwise it is an error value.
   - `relative(r, join_path(r, q)) == clean(q)` when `q` is relative and does not start with `..`.
5. **Globs:** `path.glob_match(pattern, p)` matches:
   - `*` as any characters within one segment;
   - `?` as one character;
   - `**` as a whole segment matching zero or more segments;
   - anything else literally.

---

### User Story 5 - File operations that do not need a shell (Priority: P2)

A developer replaces a file atomically, deletes a tree, copies files and trees, walks a directory
with paths relative to it while skipping some directories, makes a directory private, and finds the
real path of a file, all inside the program's file scopes.

**Why this priority**: voke shells out for `rm -rf`, `pwd -P` and `realpath`, and its
delete-then-rename leaves a moment with no file. veamo runs `chmod` on its configuration directory.

**Independent Test**: the step cases `tests/cases/fs_steps/operations` and `operations_replay`.

**Acceptance Scenarios**:

1. **Atomic writes:** `fs.write_atomic(path, b: bytes)` replaces or creates `path` so that a reader
   sees either the old content or the new, never part of either.
   - A replaced file keeps its permission bits.
   - It needs `file.write`.
2. **Deleting a tree:** `fs.delete_tree(path)` deletes a file, a link (not its target) or a
   directory with everything under it.
   - A missing `path` is ok.
   - A scope directory itself stops the program with R0010 before anything is deleted, as `delete`
     does.
   - It never follows a link out of the tree.
   - It needs `file.delete`.
3. **Copying a file:** `fs.copy(from, to)` copies a file's content and permission bits to `to`,
   replacing a file there atomically. It needs `file.read` on `from` and `file.write` on `to`.
4. **Copying a tree:** `fs.copy_tree(from, to)` copies every file and directory under `from` into
   `to`.
   - It creates directories and replaces files that are already there.
   - A link in the tree is an error value naming it, and what was copied before stays.
   - A `to` inside `from`, as written and cleaned, is an error value.
5. **Walking:** `fs.walk_relative(dir, skip)` lists every file below `dir`, sorted, as paths
   relative to `dir`.
   - A directory for which `skip(relative path)` is true is not entered.
   - Links to directories are not followed, as in `walk`.
6. **Modes on directories:** `fs.set_mode` accepts a directory, so `make_dir(d)` then
   `set_mode(d, "700")` makes a private directory.
7. **Real paths:** `fs.real_path(p)` is the absolute path of `p` with every link resolved.
   - It is an error value when the result is outside the caller's scopes (spec 112).
   - `real_path(".")` is the working directory.
   - It needs `file.read`.

---

### User Story 6 - Retrying with backoff (Priority: P2)

A developer retries a call that can fail for a while (a network request, a busy database) with
capped exponential backoff and jitter, retrying only the errors worth retrying, within an overall
deadline. They also restart a worker loop that ended with an error.

**Why this priority**: three programs wrote backoff by hand, and the generic candidates list puts
retry first.

**Independent Test**: `tests/cases/library/retry`, under `vo test`'s clock and seed.

**Acceptance Scenarios**:

1. **Backoff:** `workers.backoff_ms(attempt, base_ms, max_ms)` is `min(max_ms, base_ms * 2^(attempt
   - 1))` for attempt 1 and up, without overflow at any attempt.
2. **Retrying:** `workers.retry(options, worth_retrying, f)` calls `f` until one of these happens:
   - it returns `ok`;
   - `worth_retrying(error)` is false;
   - `options.attempts` calls have been made;
   - the next wait would end more than `options.within_ms` after the first call began.

   The result is the last `ok` or the last error. `f` may return any error type, and
   `worth_retrying` takes that type.
3. **Retry waits:** between attempts `retry` sleeps a uniform random time from 0 to the attempt's
   backoff ("full jitter"), so that many clients failing at once do not retry at once.
4. **Retry effects:** `retry` needs `clock` and `random`, and every effect `f` needs. Under `vo test`
   and `--seed` the waits are the same every run.
5. **The deadline:** it is checked between attempts. To bound a single attempt, the caller wraps `f`
   in `with_deadline`.
6. **Supervising:** `workers.supervise(f, base_ms, max_ms, on_error)` calls `f` again each time it
   returns an error.
   - It first passes the error text to `on_error` and waits the backoff, with no jitter.
   - It returns when `f` returns `ok`.
   - The attempt count starts again after a run of `f` that lasted longer than `max_ms`.

---

### User Story 7 - Intervals, list helpers, durations, period bounds and business days (Priority: P3)

A developer building a booking, scheduling or billing service merges and subtracts time ranges,
takes the top items, deduplicates, partitions and batches lists, reads and writes durations like
`1h30m`, finds where a day, week, month or year starts in a time zone, and counts business days.

**Why this priority**: no vo program needs them yet. They are in for the generic evidence of
finding 18, and they are cheap because they are pure functions.

**Independent Test**: `tests/cases/library/intervals_lists_durations`, with property tests (`prop`)
for the algebraic rules.

**Acceptance Scenarios**:

1. **Intervals:** an interval is half-open: `start` is in it and `end` is not, and `start <= end`.
   Making one with `start > end` is an error value.
   - `overlaps(a, b)` is true when the intervals share at least one point. `[1, 3)` and `[3, 5)`
     do not overlap.
   - `in_interval(i, x)` is `i.start <= x < i.end`.
2. **Merging intervals:** `merge_intervals(xs)` gives the same points as sorted, non-overlapping,
   non-touching intervals, without empty ones. `[1, 3)` and `[3, 5)` merge into `[1, 5)`.
3. **Subtracting intervals:** `subtract_intervals(xs, ys)` gives the points of `xs` that are in no
   `ys`, merged as above.
4. **Lists:**
   - `lists.top_k_by(xs, k, key)` gives the `k` elements with the largest keys, largest first;
     equal keys keep their order. With `k >= len(xs)` it gives all of them sorted, and with
     `k <= 0` none.
   - `lists.unique_by(xs, key)` keeps the first element of each key, in order.
   - `lists.partition(xs, f)` gives two lists, the elements for which `f` is true and the rest,
     each in order.
   - `lists.chunks(xs, n)` gives lists of `n` elements, the last possibly shorter; an `n` below 1 is
     R0012.
5. **Reading durations:** `time.parse_duration(s)` reads one or more `<digits><unit>` parts with the
   units `d`, `h`, `m`, `s` and `ms`, each unit at most once and largest first, as milliseconds.
   `"1h30m"` is 5,400,000. Anything else is an error value naming the text.
6. **Writing durations:** `time.duration_text(ms)` writes the shortest such text: 0 is `"0s"`, and
   250 is `"250ms"`. `parse_duration(duration_text(x)) == ok(x)` for every `x >= 0`.
7. **Period bounds:** `time.start_of(ms, unit, zone)` and `time.end_of(ms, unit, zone)`, for the
   units day, week (starting on Monday), month and year.
   - They give the first instant of the period containing `ms` in `zone`, and the first instant of
     the next period (half-open, like intervals).
   - A period whose local start does not exist because of DST starts at the first instant that
     does.
8. **Business days:** `time.add_business_days(date, n, holidays)` and
   `time.business_days_between(a, b, holidays)` take dates as `time.date` gives them.
   - Saturday, Sunday and the caller's holidays are not business days.
   - Adding moves `n` business days forward, or backward when `n` is negative, and `n = 0` is the
     date itself.
   - Counting counts the business days in `[a, b)`, negative when `b < a`.

### Edge Cases

- **Truncating and wrapping:**
  - `truncate` with `columns` smaller than the ellipsis's width gives as much of the ellipsis as
    fits;
  - `truncate("", n, "…")` is `""`;
  - `wrap` of `""` is `[""]`, and a `columns` below 1 is R0012.
- **Slugs:** `slug` of text with no letters or digits is `""`.
- **HTML:** `unescape("&amp;lt;")` is `"&lt;"`: it decodes once.
- **Form encoding:** an empty name or value is kept (`a=&=b`).
- **Header lookup:** `header_in` on an empty list is none.
- **Resolving URLs:**
  - `resolve_url` drops the base's fragment and keeps the reference's;
  - `..` above the root stays at the root.
- **Normalizing paths:** `clean("a/../..")` is `".."`, and `clean("/a/../..")` is `"/"`.
- **Joining paths:** `join_path("a", "")` is `"a"`.
- **Globs:**
  - `glob_match("**", p)` is true for every path;
  - `*` does not match `/`;
  - a pattern segment `**x` is a `*` followed by `*x`, not a recursive match.
- **Atomic writes:** `write_atomic` into a directory that does not exist is an error value, and no
  temporary file is left behind.
- **Deleting and copying trees:**
  - `delete_tree` of the program's own scope directory stops with R0010, and nothing is deleted;
  - `copy_tree` into a directory inside `from` is an error value, not a copy that never ends.
- **Retrying:**
  - `retry` with `attempts` 1 calls `f` once;
  - the first attempt always runs, whatever the budget;
  - `attempts` or `within_ms` below 1 is R0012.
- **Intervals and durations:**
  - `merge_intervals([])` is `[]`;
  - an empty interval overlaps nothing and contains nothing;
  - `duration_text` of a negative value is R0012.
- **Period bounds:** `start_of` with unit week on a Monday at 00:00 is that instant.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: std.text gains `html_escape` and `html_unescape` as in User Story 1. Nothing renders
  pages or templates, and there is no `std.html` module (spec 053).
- **FR-002**: std.text gains:
  - `truncate`, `fit_columns` and `wrap`, measured in display columns;
  - column-aware `align_left` and `align_right`;
  - `is_letter`, `is_digit` and `is_space`;
  - `has_control` and `strip_control`;
  - `squish`, `slug`, `distance` and `closest`.

  All are as in User Story 2.
- **FR-003**: std.http and std.web gain the functions of User Story 3:
  - `parse_url`'s result gains a `user` field;
  - the clients refuse URLs with a user part.
- **FR-004**: A new module `std.path` exports `base`, `dir`, `stem`, `ext`, `clean`, `join_path`,
  `relative` and `glob_match`. These are pure functions over `/`-separated paths, with no effects.
- **FR-005**: std.fs gains:
  - `write_atomic`, `delete_tree`, `copy`, `copy_tree`, `walk_relative` and `real_path`;
  - `set_mode` that accepts directories.

  Each checks every path against the caller's scopes, as std.fs does today.
- **FR-006**: std.workers gains `backoff_ms`, `retry` and `supervise`. `retry` takes an options record
  (attempts, base and maximum delay, an overall time budget), a predicate over the error type, and
  the function. All are deterministic under `vo test` and `--seed`.
- **FR-007**: std gains the pure functions of User Story 7:
  - intervals, with their record, in one module the plan chooses (std.collections or std.time);
  - the list helpers in std.lists;
  - durations, period bounds and business days in std.time.
- **FR-008**: std's private copies are replaced by the exported functions, so one implementation
  remains:
  - the form encoding and decoding in std.web;
  - the bearer parser in `bearer_auth`.
- **FR-009**: Each function has a doc comment with examples that `vo test` runs. The language
  reference changes only where a new module needs a row, within its token budget.
- **FR-010**: Every changed behaviour is listed in the CHANGELOG with what to write instead:
  - `align_*` now count columns;
  - `parse_url` accepts user parts and IPv6, and `Url` has a new field;
  - `set_mode` accepts directories.

### Key Entities

- **Interval**: a half-open range of ints (start, end), start ≤ end.
- **Retry options**: attempts, base delay, maximum delay, overall time budget. Which errors to retry
  is a separate argument, because it depends on the error type.
- **Url**: gains `user` (the user part of the authority, `""` when there is none).
- **Name–value pairs**: the ordered list a form body or a query is built from, in which a name may
  repeat.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: Every hand-written function the feedback doc lists for findings 1–5 and 7 can be
  replaced by a std call, shown by a test case per function that reproduces the program's own
  examples. These include:
  - kvitter's `escaped`, `clean`, `summary`, `shortened`, `controls` and the four header lookups;
  - veamo's `from_text`, `entity.decode`, `clip`, `theme.fit`, `rich.wrap`, `html.safe`,
    `form_body` and `next_wait`;
  - voke's `paths.vo`, `walk_into`, `copy_file`, `write_whole` and `distance`;
  - vositegen's `escape`, `parent`, `resolve` and `heading_id`;
  - vorelay's `receive.header` and `after_attempt`.
- **SC-002**: Round trips hold for 10,000 random inputs each:
  - `unescape(escape(s))`;
  - form encoding then std.web's decoding;
  - `parse_duration(duration_text(x))`;
  - `relative(r, join_path(r, q))`.
- **SC-003**: The interval rules hold as property tests over random interval lists:
  - merging is idempotent;
  - subtracting what was merged leaves nothing;
  - the points covered before and after a merge are the same.
- **SC-004**: voke's three shell-outs (`rm -rf`, `pwd -P`, `realpath -m`) and veamo's `chmod 700`
  can each be replaced by a std.fs call.
- **SC-005**: Every existing golden case passes unchanged, apart from the three behaviours FR-010
  lists. Unchanged in particular: forms, cookies, bearer auth, HTTP clients on URLs without a user
  part, and `walk`, `delete` and `rename`.
- **SC-006**: The reference stays within its token budget.

## Assumptions

- **Entities:** the HTML 4 set (252 names) plus `&apos;`. The 2,231 names of HTML 5 would add a
  large table for names that are rare in the text a service reads. A name outside the set is left as
  written, so nothing is decoded wrongly.
- **Form encoding writes `%20` for a space**, not `+`, so one encoder serves bodies and queries.
  Every form decoder, std.web's included, reads `%20`.
- **`is_digit` is ASCII only**: what parsers and validators mean by a digit. `is_letter` and
  `is_space` follow Unicode, because they classify human text.
- **`slug` keeps non-ASCII letters**, lower-cased, rather than stripping their marks, which would
  need a transliteration table and is wrong for many languages. A caller that needs ASCII only
  checks the result with a regex.
- **The weekend is Saturday and Sunday.** Other weekends are out of scope until a program needs
  them, and holidays are the caller's list because std ships no calendars.
- **`retry` checks its deadline between attempts only.** Interrupting a running attempt would need
  `with_deadline`'s worker, whose changes the caller does not see. The caller chooses that
  explicitly.
- **`copy_tree` refuses links** rather than recreating them, because std.fs has no way to make one.
  It stops at the first error, leaving what was copied, as `cp -r` does.
- **`join_path` never escapes `a` through an absolute `b`.** This differs from Python, and matches what a
  service joining a root with user input needs. It is not a containment check: `..` in `b` can
  still climb out of `a`. A service that must stay inside a root checks that
  `relative(a, join_path(a, b))` does not start with `..`.
