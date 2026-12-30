# Feedback from reading the vo apps for shared code (2026-12-13)

The vo programs in `~/dev/priv` were read for code they wrote themselves that is generic, not about
their own domain: code that would belong in std or in a shared package. Read against vo 0.27.0
(commit `9b429368`):

| Program | What it is | App lines | Commit |
|---|---|---|---|
| kvitter | social network on PostgreSQL | 13,700 | `363797c` |
| voke | build tool | 6,500 | `172d5ec` |
| veamo | terminal chat client (Teams, Hacker News) | 6,300 | `4b1f39e` |
| vositegen | static site generator | 2,150 | (no git) |
| vorelay | webhook relay on SQLite | 1,500 | (no git) |
| voledger | ledger with CSV import and reports | 1,100 | (no git) |
| vochat, vochaos | small examples | 290 | (no git) |

The packages vo-postgres, vo-mail and vo-e2e were read too. Each finding gives what is missing,
where it was written by hand, and a proposal. All are open. Findings are ordered by how many
programs wrote the code, then by size. Paths are relative to `~/dev/priv`.

A generic list of "reusable backend standard-library candidates" (not taken from these programs) was
weighed against vo and against what the programs did. That is finding 18.

**Summary: 18 findings.**
- Findings 1–9 were written by hand in two or more programs: HTML escaping, text helpers, HTTP
  helpers, paths, file operations, command-line arguments, backoff, time formatting, and small crypto
  and bytes helpers.
- Finding 10 is hand-written SHA-1, HMAC-SHA1 and base32 in kvitter, the riskiest code found.
- Findings 11–14 are single-program gaps worth closing.
- Finding 15 is code that belongs in packages, not std.
- Finding 16 is code that rewrites what std already has. That is a discoverability problem, not
  missing functions.
- Finding 17 covers two programs that no longer check and one stale copy of a package.
- Finding 18 weighs the generic candidates list against these findings. It adds pure functions
  (intervals, list and time helpers) and a widened retry to the first batch. It also proposes one
  design spec for state shared across workers (caches, single-flight, rate limits), which vo
  programs cannot write today.

**First batch:** 1–5, retry (7 and 18), and the pure functions in 18. The order is at the end of
18.

## 1. HTML escaping and entities

**Problem.** std has no HTML escaping. Every program that writes or reads HTML writes its own.

**In the programs.**
- Escaping:
  - `kvitter/src/pages.vo:49` `escaped`;
  - `veamo/src/html.vo:355` `from_text` and `veamo/src/compose.vo:161` `escaped`;
  - `vositegen/text.vo:14` `escape`, which leaves `'` unescaped.
- Entity decoding:
  - `kvitter/src/previews.vo:175` `clean` and `kvitter/src/tests/languages.vo:192` `unescaped`;
  - `veamo/src/entity.vo`, 75 lines, with named and numeric entities.
- Tag and attribute parsing:
  - `veamo/src/html.vo:285-351` (65 lines);
  - `kvitter/src/tests/languages.vo:132-253` (75 lines, a small tokenizer);
  - `kvitter/src/previews.vo:108` reads `<meta>` tags with regexes.

**Proposal.** A new `std.html` with:
- `escape(s)`, which is safe both in text and in quoted attributes;
- `unescape(s)`, covering the HTML5 named entities, or a stated subset, plus numeric entities.

Possibly also a tokenizer giving tags, attributes, text and comments. The tokenizer would cover
veamo's and kvitter's parsers; HTML-to-text and Open Graph previews stay in the programs.

## 2. Text: truncate, wrap, character classes, control characters

**Problem.** std.text counts characters, but a terminal or a page needs columns. std.text also has no
character classes and no control-character check.

**In the programs.**
- Truncating with "…":
  - `kvitter/src/pages.vo:58` `summary` and `kvitter/src/previews.vo:191` `shortened`, which are the
    same code twice;
  - `veamo/src/util.vo:144` `clip`;
  - `veamo/src/theme.vo:77` `fit`, which cuts or pads to columns;
  - `voke/src/report.vo:266` `cut`;
  - `voke/src/report.vo:126` `keep`, which keeps the head and tail with a "[N bytes cut]" note.
- Wrapping by column width: `veamo/src/rich.vo:118-189`, 70 lines. veamo also measures each
  character by re-measuring a 10-character window (`veamo/src/width.vo:5`, marked `ponytail:`),
  because std has no width per character or grapheme cluster.
- Character classes:
  - `voke/src/syntax.vo:195-205` has `is_letter`, `is_digit` and `is_space`;
  - veamo tests letters with `lower(c) == upper(c)` (`compose.vo:38`), digits with
    `find("0123456789", c)` (`chatpane.vo:204`), and writes `is_space` twice (`rich.vo:216`,
    `html.vo:320`).
- Control characters: `kvitter/src/words.vo:80` `controls` rejects them, and `veamo/src/html.vo:98`
  `safe` strips C0, DEL and C1. veamo's version is security work: it stops untrusted text from
  driving the terminal.
- Collapsing white space: `regex.replace_matches(s, \s+, " ")` followed by `trim`, at
  `kvitter/src/pages.vo:59` and `kvitter/src/previews.vo:187`.
- Slugs: `vositegen/markdown.vo:14` `heading_id` and `vositegen/text.vo:34` `is_slug`.
- Edit distance for "did you mean": `voke/src/syntax.vo:98-140`. The compiler does the same in C.

**Proposal.** In std.text:
- `truncate(s, columns, ellipsis)`, and `fit(s, columns)` that cuts or pads;
- `wrap(s, columns) -> list[str]`, plus column-aware `align_left` and `align_right` (they count
  characters now);
- `is_letter`, `is_digit` and `is_space`, on one character;
- `has_control(s, allow_newline)` and `strip_control(s)`;
- `squish(s)`, which collapses white space and trims;
- `slug(s)`;
- `distance(a, b)`.

## 3. HTTP: form and query encoding, header lookup, URLs

**Problem.** std.http decodes forms (privately, in `std/web.vo:514`) but cannot encode them. Its
header lookups take only a `Request` or a `Response`. `parse_url` rejects user@ and IPv6 hosts, and
there is no way to resolve a relative URL.

**In the programs.**
- Form and query building:
  - `veamo/src/util.vo:9` `form_body`, which `trouter.vo:86` also uses for queries;
  - kvitter's tests build query strings with `"&before=" +` (`src/tests/posts.vo:270`,
    `src/tests/people.vo:88`) and a form body by concatenation with no encoding
    (`src/tests/settings.vo:223`).
- Case-insensitive lookup in a `list[Header]`, written 6 times:
  - kvitter: `images.vo:148`, `tests/test_server.vo:130`, `previews.vo:260` and `live.vo:66`;
  - `vorelay/src/receive.vo:8`, on a `BytesRequest`;
  - `vo-e2e/src/server.vo:222`.
- Resolving a URL against a base:
  - `kvitter/src/previews.vo:89` `redirect_target`, for a `Location` header;
  - `vositegen/inline.vo:148` `resolve`.
- URLs parsed by hand:
  - `kvitter/src/flags.vo:96-127`, because `parse_url` rejects user@ and IPv6;
  - `vorelay/src/rules.vo:40` `valid_url`;
  - `veamo/src/rich.vo:48` `linkable`, which allows only http, https and mailto.
- Other hand-written pieces:
  - `kvitter/src/twofactor.vo:90`: a `Bearer` header parsed by hand (std.web's parser is not
    exported);
  - kvitter: `Cache-Control` and `Content-Disposition` added to a response by hand
    (`avatars.vo:99`, `accounts.vo:399`, which notes "needs no quoting");
  - kvitter: text responses built by hand (`pages.vo:152`).

**Proposal.**
- In std.http:
  - `form_encode(pairs)` and `with_query(path, pairs)`;
  - `header_in(headers: list[Header], name) -> Option[str]`, with `request_header` accepting a
    `BytesRequest`;
  - `resolve_url(base, ref)`;
  - `parse_url` accepting user info and `[IPv6]`.
- In std.web: `bearer_token(header)`, `text_reply(status, type, body)`, and a `with_header` for a
  response.

## 4. Paths

**Problem.** There is no `std.path`.

**In the programs.**
- `voke/src/paths.vo`, about 150 lines:
  - `base`, `dir` and `stem`;
  - `valid`, a relative path with no `.` or `..`;
  - `project_path`, which normalizes and makes a path relative;
  - `glob_match`, with `*`, `?` and `**`.
- vositegen writes `dirname` three times: `main.vo:186`, `page.vo:153` and voke's
  `tests/harness.vo:10`. `vositegen/inline.vo:148` joins and normalizes a path.

**Proposal.** A new `std.path` with `base`, `dir`, `stem`, `ext`, `join`, `normalize`,
`relative(root, p)` and `glob_match(pattern, p)`. These are pure functions with no effects.

## 5. File operations

**Problem.** Several common file operations are missing, and the programs work around each one, some
by running a shell.

**In the programs.**
- `fs.rename` refuses to replace a file, so voke deletes and then renames, which leaves a moment with
  no file (`voke/src/store.vo:109`, `store.vo:217`). voke's `write_whole` and `store_blob`
  (`store.vo:213-240`) are atomic writes through a temporary file.
- No recursive delete: voke runs `rm -rf` through `sh` (`runner.vo:113`, `tests/harness.vo:77`).
  `vositegen/main.vo:214` `prune` removes empty directories by hand.
- No working directory and no realpath: voke runs `pwd -P` and `realpath -m` (`main.vo:111`,
  `main.vo:186`).
- `fs.walk` can neither skip a directory nor give relative paths, so voke has its own walker
  (`project.vo:11-64`).
- No copy: `voke/src/store.vo:320` `copy_file` keeps the mode, and `vositegen/main.vo:200`
  `copy_static` copies a tree.
- Small helpers written by hand:
  - delete-if-exists (`voke/src/store.vo:19`);
  - `is_file` (`voke/src/store.vo:41`, `tests/harness.vo:94`);
  - make the parent directory, then write (`vositegen/main.vo:191`).
- `fs.set_mode` works on regular files only, so veamo makes its configuration directory private with
  `process.run("chmod", ["700", dir])` (`veamo/src/auth.vo:335`). Writing a file and then setting its
  mode also leaves it readable for a moment.

**Proposal.** In std.fs:
- `write_atomic(path, data)`, or a `rename` that can replace;
- `delete_tree(path)` and `delete_if_exists(path)`;
- `copy(from, to)` and `copy_tree(from, to)`;
- `make_dir` with parents and a mode;
- `is_file(path)`;
- `walk` with a skip filter and relative paths;
- `working_dir()` and `real_path(p)`, perhaps through a new effect.

## 6. Command-line arguments

**Problem.** `args()` gives a list of strings, and every program parses it by hand.

**In the programs.**
- `voke/src/cli.vo:7-167`, 160 lines: flags with values, allowed flags per command, `--`,
  `NAME=VALUE` overrides, and usage per command.
- `vositegen/main.vo:51-108`, 60 lines: subcommands and `--flag VALUE`.
- `voledger/src/main.vo:14` `usage_ok`, 25 lines: counts arguments.

**Proposal.** A new `std.args`. A record of flags read from `args()`, as `from_json` reads a body,
would match how vo reads JSON and settings. It would cover subcommands, `--` and generated usage
text.

## 7. Backoff and a restart loop

**Problem.** Three programs wrote exponential backoff, and kvitter also wrote a loop that restarts a
worker.

**In the programs.**
- `veamo/src/trouter.vo:188` `next_wait`: capped, and reset after a connection that lasted.
- `vorelay/src/rules.vo:101` `after_attempt`: a maximum number of attempts, and 410 means the
  delivery is dead.
- `kvitter/src/jobs.vo`: retries after 2, 10 and 60 s. Its loop at `jobs.vo:40-54` restarts a worker
  forever, sleeping 5 s after an error.

**Proposal.** In std.workers or std.time: `backoff_ms(attempt, base, cap)`, with optional jitter
from `random`, and `supervise(f, backoff)`, which restarts a worker that ended with an error. See
also 18, which widens this into `workers.retry` and moves it into the first batch.

## 8. Time formatting

**Problem.** std.time formats ISO 8601 only. It has no format pattern, no weekday or month names, no
relative time and no RFC 1123 or 5322 dates.

**In the programs.**
- veamo hand-writes weekday and month tables:
  - `veamo/src/chatpane.vo:131` `ago` ("3h ago");
  - `chatpane.vo:241-287`: "Today", "Yesterday", "Monday 8 Dec" and "14:05".
- `vo-mail/src/smtp.vo:115` `date_of` builds an RFC 5322 date and computes the weekday itself.
  `DateTime` already has the weekday.
- HTTP `Expires` and `Last-Modified` need RFC 1123 dates, and nothing writes them yet.

**Proposal.** In std.time:
- `format_pattern(dt, "ddd d MMM HH:mm")`, in English only;
- `http_date(dt)` and `mail_date(dt)`;
- `ago(from_ms, to_ms)`;
- `same_day(a, b, zone)`.

## 9. Small crypto, bytes, math and JSON helpers

**Problem.** Small helpers, each written several times.

**In the programs.**
- SHA-256 of text, in hex:
  - kvitter, about 6 places: `recovery.vo:151`, `twofactor.vo:83`, `accounts.vo:125`, and others;
  - `voke/src/fingerprint.vo:41`.
- A random token: `bytes.to_hex(crypto.random_bytes(32))` at 5 places in kvitter (`operator.vo:44`,
  `invites.vo:127`, ...). `web.random_id` uses `random`, not `entropy`.
- Comparing two texts in constant time: `crypto.same_bytes(from_text(a), from_text(b))` in vorelay
  (`api.vo:120`, `rules.vo:85`).
- Decoding bytes that may not be valid UTF-8:
  - `kvitter/src/previews.vo:272` drops a character cut at a byte limit;
  - `voke/src/runner.vo:42-97` (55 lines) turns bad bytes into U+FFFD;
  - `voledger/src/statement.vo:15` strips a BOM and falls back to Latin-1.
- Floor division and modulo written as `(x % m + m) % m`: `voke/src/sched.vo:299`,
  `voke/src/fingerprint.vo:177` and `vorelay/src/rules.vo:115`. `std/time.vo:73` has a private
  `floor_div`.
- JSON to a string:
  - `write_json(json.to_json(x))` 7 times in kvitter's tests, and `veamo/src/util.vo:131` `quoted`;
  - JSON request bodies built by concatenation 22 times in kvitter's tests. `test_server.posted`
    says its text "must be JSON-escaped".

**Proposal.**
- In std.crypto: `sha256_hex(s: str)`, `random_token(n_bytes)` and `same_text(a, b)`.
- In std.bytes: `to_text_lossy(b)`, `to_text_prefix(b)` for a cut at a limit, and `from_latin1(b)`.
- In std.math: `floor_div` and `floor_mod`.
- In std.json: `encode[T](v) -> str` and a `quote(s) -> str` that cannot fail.

## 10. SHA-1, HMAC-SHA1 and base32, hand-written for TOTP

**Problem.** std.crypto has only the SHA-2 family. Two-factor codes (TOTP, RFC 6238) need
HMAC-SHA1, and authenticator apps need base32 secrets.

**In kvitter.** `src/totp.vo`, 270 lines:
- SHA-1 on `list[int]` (lines 16-121), and `hmac_sha1` (line 123);
- base32 encoding and decoding (lines 150-196);
- the TOTP code and the clock-drift check (lines 198-229).

`twofactor.vo:217` builds the `otpauth://` URI with no percent-encoding; that is safe only because
names are `a-z0-9_`. This is hand-written crypto in a sign-in path, the riskiest code in this
sweep.

**Proposal.**
- `crypto.sha1` (documented as fit only for HMAC and legacy formats) and `crypto.hmac_sha1`;
- `bytes.to_base32` and `bytes.from_base32`;
- then possibly `security.totp_code(secret, time_ms)`, `totp_check(secret, code, time_ms, drift)` and
  `otpauth_uri(issuer, account, secret)`.

## 11. Validating text input

**Problem.** "Trim, then 1 to N characters, else an error with the app's code" has to be written by
hand. `@size` does not trim, and its error cannot carry the app's code.

**In kvitter.** 8 functions, about 80 lines:
- in `words.vo`: lines 40, 52, 68 and 175;
- `images.vo:112`, `invites.vo:274`, `moderation.vo:90` and `questions.vo:112`.

`words.vo:28` `email_address` checks email syntax and guards against header injection.

**Proposal.** A `@trim` annotation, and an error code on `@size` and `@pattern`: for example
`@size(1, 500, "post_too_long")`.

## 12. Webhook signatures

**Problem.** There is no helper for signing or checking a webhook.

**In vorelay.** `src/rules.vo:66-90` `sign`, `verify` and `fresh`: HMAC-SHA256 over `TIMESTAMP.BODY`
as `sha256=hex`, compared in constant time, allowing 5 minutes of clock skew.

**Proposal.** `security.sign_webhook(secret, time_ms, body)` and
`security.check_webhook(secret, header, body, now_ms, skew_ms)`. The scheme varies between providers
(GitHub, Stripe), so it should be a stated one, or the function should take a format.

## 13. Bounded fetch and SSRF guards

**Problem.** std.http follows no redirects and has no checks for fetching a URL a user supplied.

**In kvitter.**
- `src/previews.vo:51` `fetchable`, 35 lines: https on port 443, a named host, not an IP address, not
  a local top-level domain.
- `previews.vo:203-258` `read_page`: redirects followed by hand with a hop limit, each checked
  again, under one deadline overall, with a byte cap and a content-type check.

**Proposal.** In std.http, a `fetch` option record: `max_redirects`, `max_bytes`, `deadline_ms`, and
a host check that is on by default (public hosts only). Every program that previews links or
fetches feeds needs this, and it is easy to get wrong.

## 14. Smaller single-program gaps

- **CSV:** `voledger/src/statement.vo:76` `split_quoted`, 37 lines of RFC 4180 quoting. Proposal: a
  `std.csv` with `parse(s, sep) -> result[list[list[str]]]` and `write`.
- **Graphs:** `voke/src/graph.vo:96-319` has a topological sort and a cycle finder that returns the
  path. Proposal: wait for a second program, then a `std.graph`.
- **Keyset pagination:** `kvitter/src/kvitter.vo:138-161` fetches limit+1 rows and returns a page and
  a cursor. About 10 `*Paging` records repeat `limit`, `before` and `X-Identity`. Proposal: a
  `web.Page[T]` and `keyset_page(rows, key, limit)`.
- **Rate limits:** `kvitter/src/store.vo:181-336` counts in a sliding window, in SQL. An in-memory
  limiter cannot work across `serve_workers` processes; see the shared store in 18.
- **Lists:**
  - `veamo/src/people.vo:50` `chunks` → `lists.chunks(xs, n)`;
  - `voke/src/graph.vo:203` `first_where` → `lists.find_first(xs, f) -> Option[T]`;
  - `vositegen/text.vo:68` sorts three times because there is no multi-key sort → `lists.sort_by_keys`
    or a comparison function.
- **Templates:**
  - `vositegen/template.vo` is a 250-line Mustache-like engine;
  - kvitter's mail texts are built with `+` (about 120 lines in `recovery.vo`, `invites.vo` and
    `notices.vo`).
  Proposal: `text.fill(template, values: map[str, str])` for the simple case; the engine is a
  package.
- **Terminal styling:**
  - `veamo/src/theme.vo` builds SGR colours and OSC 8 links, and `veamo/src/tui.vo` moves the cursor;
  - `voke/src/build.vo:50` writes a raw `\r\u{1b}[K`.
  Proposal: `terminal.style(s, fg, bg, bold)`, `terminal.link(url, s)`, `move_to`, `clear_line` and
  `clear_screen`.
- **Opening a URL in the desktop browser:** `veamo/src/opener.vo`, with `xdg-open` started detached.
  Spec 087 declined a `std.desktop`; this is noted, not proposed again.

## 15. Code for packages, not std

- **vo-postgres** (kvitter has everything here except the job queue's SQLite twin):
  - the durable job queue (`jobs.vo`: SKIP LOCKED, retries, LISTEN wake-up). vorelay has the same
    queue on SQLite (`jobs.vo` and `deliver.vo`, 260 lines), so a vo-jobs package over either
    database would serve both;
  - a session store for `security.Session` (`store.vo:340`);
  - a throwaway database per test (`tests/test_server.vo:66-122`);
  - `scalar_int` and `query_one` (`tests/test_server.vo:209`);
  - reconnect middleware (`api.vo:308`);
  - a column read as JSON (`kvitter.vo:205`).
- **vo-e2e:** `kvitter/src/tests/test_server.vo:140-260` has `with_bearer`, `post_json(path, value)`,
  `body_as[T]`, `field_of`, `problem_code`, and a browser's `Sec-Fetch-Site` (`tests/settings.vo:229`).
- **vo-markdown:**
  - `vositegen/markdown.vo` and `vositegen/inline.vo` (215 lines of block and inline parsing);
  - veamo's inline Markdown to HTML (`compose.vo:54-188`) and `[label](url)` links (`rich.vo:55`).
- **oauth2:** `veamo/src/auth.vo:45-255` has the device-code flow (RFC 8628) and refresh-token
  grants.
- **Site kit:** vositegen's JSON Feed and sitemap (`site.vo:208`), and kvitter's sitemap, robots.txt
  and Open Graph head (`pages.vo:83-232`).

## 16. Code that rewrites what std already has

**Problem.** These programs reimplement functions std already has, most of them added after the
program was written. That makes it a discoverability problem.

**In the programs.**
- **The `value_or` builtin**, written out as `match` blocks:
  - about 70 lines in veamo (`util.text_or`, `text_or_empty`, `member_or_null`, `rest.body_of`,
    `html.parse_or`, ...);
  - `voke/src/steps.vo:47`, `vorelay/src/api.vo:178` and `vositegen/text.vo:38`.
- **std.text:**
  - `find(x, p) == 0` instead of `text.starts_with`, at 9 places in kvitter;
  - `vositegen/text.vo:20` `find_from`;
  - `voke/src/project.vo:180` `starts`;
  - kvitter's `times` and `text_of`, and 6 test loops, instead of `text.repeat`.
- **std.lists:**
  - voke writes `lists_concat`, `lists_index`, `index_in` and `has_dep` (`eval.vo:160`,
    `graph.vo:116`, `build.vo:124`, `graph.vo:26`);
  - `kvitter/tools/timings.vo` writes `total`, `most_first` and `add` (`sum`, `sort_by_desc` and
    `group_by`).
- **std.web, std.decimal, std.time and std.random:**
  - `kvitter/src/accounts.vo:120` parses a cookie header (`web.read_cookie`);
  - `vorelay/src/main.vo:20` and `vositegen/site.vo:44` read settings and configuration by hand
    (`web.load_settings`, `from_json`);
  - `voledger/src/money.vo:7` `format_money` (`decimal.grouped_text`);
  - `voledger/src/statement.vo:30` writes `days_in_month` and `make_date`, and `vositegen/text.vo:50`
    `is_date` (`time.days_in_month`, `time.date`, `time.parse_time`);
  - `vochaos/main.vo:26` makes floats by hand (`random.unit`);
  - `veamo/src/entity.vo:80` `hex_value` (`bits.parse_hex`).
- `veamo/src/util.vo:1` says "Small helpers std does not have"; spec 088 has since added most of
  them.

**Proposal.**
- `vo check` could point at a few of these: a `find(...) == 0` suggests `starts_with`, and a
  `match` whose only work is supplying a default suggests `value_or`.
- `vo reference` or `vo doc` could answer "is there a function that ..." by searching names and doc
  lines.
- The programs could be updated. That is their work, not volang's.

## 17. Programs that no longer check, and a stale copy

- **vochat** fails `vo check` on 0.27: it imports `std.tcp.close`, `send` and `describe`, which are
  now `close_conn`, `write_all` and `tcp_error_text`.
- **vositegen** fails `vo check` on 0.27 with E0215 and E0342. It uses the old item imports
  (`import page.Page`), `regex.replace_all`, the old `is_match` argument order, and a `first_match`
  that returned a result.
- **voledger's copy of the postgres package** is out of date: every file but `statement.vo` differs
  from vo-postgres, `client.vo` by about 400 lines. kvitter's copies of postgres, mail and e2e match
  their sources exactly.

None of these is a volang bug. They show that a program that is not touched stops checking after a
few releases, with no warning from the release notes it would have needed. Proposal: list removed
and renamed std names in the CHANGELOG with what replaces them, and have the E0215/E0342 messages
name the new spelling when one exists.

## 18. The generic candidates list

**What it is.** A list of "reusable backend standard-library candidates", the answer to a general
question about which functions and algorithms backend code reimplements most. It was not built from
these programs. It is language-agnostic, with names like `deepMerge`, `singleFlight` and `TTLCache`.

**How much weight it gets.** More than findings 1–17 on *what* to add, less on *how* and *in what
order*:
- The 8 programs here come from one author, were mostly written by agents, and are small, on one
  machine, and not under real traffic. Programs like that never need a cache, a circuit breaker or
  single-flight, so not seeing them here says little about what vo users will need.
- The list's claims can be checked against other ecosystems, and they hold. Python has `lru_cache`,
  `heapq.nlargest` and `itertools.batched`. Go's `x/sync` has `singleflight`, `errgroup` and
  `semaphore`, and `x/time/rate` has a rate limiter. Java has Guava's caches and `RateLimiter`.
- The programs still decide the order, because their code is being rewritten today, and they decide
  the API shape that fits vo.

Applied to vo, the list falls into four groups.

### Already in vo

| Candidate | In vo |
|---|---|
| `groupBy` | `lists.group_by` |
| `deepClone` | `clone(v)` |
| `deepEqual` | `==`, which ignores JSON key order; `json.covers` for a subset |
| `stableSort` | `sort` and `sort_by` are stable; `lists.sort_by_desc` |
| `withTimeout` | `workers.with_deadline` |
| TTL expiry of one value | `time.Expiring`, `time.left_ms` |
| `constantTimeEqual` | `crypto.same_bytes` (add `same_text`, 9) |
| `secureRandomString` | `crypto.random_bytes` (add `random_token`, 9) |
| `redactSecrets` | `log` redaction, `redact_logs` |
| `allocateProportionally`, `largestRemainder` | `decimal.allocate`, `decimal.split_evenly` (but see the question below) |
| `gracefulShutdown` | `http.stopping`, `with_teardown` |

**One question about allocate.** `decimal.allocate` gives leftover units to the first parts with a
ratio, not to the largest remainders. For example, 100 units by `[1, 2]` (33.3 and 66.7): allocate
gives `[34, 66]` (checked on 0.27), while largest remainder gives `[33, 67]`. Largest remainder is
the usual rule in billing. This needs a decision, and at least a sentence in the doc.

### Pure functions: add on the list's evidence alone

These need no runtime work. They are cheap, they have edge cases that property tests catch, and
being pure, their API can change later at little cost:
- **Intervals**, over half-open `[start, end)` ranges of int or ms:
  - `overlaps(a, b)` and `contains(range, x)`;
  - `merge_intervals(xs)` and `subtract_intervals(xs, ys)`.

  They are for booking, availability and scheduling. The doc must state that ranges are half-open.
- **Lists:**
  - `lists.top_k_by(xs, k, key)`, built on `priority_queue`;
  - `lists.unique_by(xs, key)`, keeping the first of each key;
  - `lists.partition(xs, f) -> (list, list)`, or a record of two lists;
  - `lists.chunks(xs, n)` (14; veamo).
- **Time:**
  - `time.parse_duration("1h30m")` and `time.duration_text(ms)`;
  - `time.start_of(dt, unit, zone)` and `time.end_of(dt, unit, zone)`, for day, week, month and
    year;
  - `time.add_business_days(dt, n, holidays)` and `time.business_days_between(a, b, holidays)`. The
    holidays are the caller's list, because std ships no calendars.

  Each states its zone and DST behaviour, as `time.from_local` already does. `next_occurrence` for a
  rule like "every second Tuesday" waits for a spec of its own: it needs a rule format.

### Retry with backoff: into the first batch

Both sources agree: the list puts it first, and three programs wrote backoff by hand (7). This
widens 7's proposal. `workers.retry(f, options)` would take:
- a maximum number of attempts;
- a base and a maximum delay;
- full jitter from `random`;
- a predicate saying which errors to retry;
- an overall deadline, through `with_deadline`.

`backoff_ms` is still exported for loops that do their own waiting, such as veamo's reconnect. The
doc must say that retrying a write is safe only when the write is idempotent.

### Shared state across workers: one design spec

**Problem.** Caches (TTL, LRU), single-flight, semaphores, circuit breakers and in-memory rate limits
cannot be written as std functions in vo, and a program cannot write them either. vo has no global
variables, and `serve_workers` runs separate processes where "nothing else is shared between
requests".

**In the programs.** Shared state goes to the database: kvitter's rate limits and guess lockout are
in SQL (`store.vo:181-336`), and kvitter and vorelay both built their job queues on their databases
(15). The programs may lack these primitives partly because vo cannot express them. The list's
weight matters most here.

**Proposal.** One spec for a store the runtime holds for every worker of one server. It would offer:
- `get` and `set` with a TTL, and bounded size with LRU eviction;
- an atomic `update` and a `get_or_compute`, in which one caller computes and the others wait for
  its result. That is single-flight, and it is how a token refresh or a cache fill should work.
- counters over a time window.

Rate limits, circuit-breaker state and semaphores (a counter with a ceiling) would sit on top of it.
There is precedent: `sse.publish` from any handler already reaches the streams the server holds, and
websocket rooms are state held by the runtime.

**Open questions for the spec:**
- **The effect.** Which effect grants the store (a named store, as `env("NAME")` names a variable)?
- **Testing.** How does `vo test` script the store?
- **Limits.** What are the memory limits, and what happens when they are reached?
- **Restarts.** A store that empties on restart must say so.
- **Scope.** It covers one machine. State across machines stays in the database and in packages
  (vo-postgres, a jobs package).

Of everything in this sweep, this is the largest piece of work. It is also the only one with no
workaround today short of a database.

### Does not fit vo

- **Dynamic objects:** `pick`, `omit`, `deepMerge` and `diff` assume dynamic objects. Records are
  typed, so these would apply to `json.Json` only. Add them there if a program needs one.
- **Domain logic:** proration, discounts, tiers and billing dates belong in domain packages, as the
  list itself says.
- **Database helpers:** bulk upsert, optimistic locking, soft delete and transaction retry are
  patterns for the database packages (vo-postgres, std.sqlite), not general functions.
- **Batching and deduplication:** `batchLoader`, request deduplication and `asyncBatcher` need the
  shared store above or a worker of their own. Revisit them once the store exists.

### The order

The list's top 20 is ranked by how often things appear in Node and Java backends, and vo has a
different concurrency model, so it is not used as the order here. The first batch is the most
rewritten code from the programs plus the items both sources support:
1. `std.html` (1), the std.text additions (2), and std.http form encoding and header lookup (3);
2. `std.path` (4) and the std.fs gaps (5);
3. retry with backoff (7, widened above);
4. the pure functions above.

Next: sha1, hmac_sha1 and base32 (10), then the spec for shared state.

## Status

| # | Finding | Size | Status |
|---|---|---|---|
| 1 | `std.html`: escape, unescape, tokenizer | Medium | done (spec 114: `text.html_escape`/`html_unescape`, no module since spec 053 removed one; no tokenizer) |
| 2 | std.text: truncate, fit, wrap by column; character classes; control characters; squish, slug, distance | Medium | done (spec 114: `fit` is `fit_columns`) |
| 3 | std.http/web: form and query encoding, header lookup, resolve_url, lenient parse_url, bearer_token, text_reply | Medium | done (spec 114) |
| 4 | `std.path` | Small | done (spec 114: `clean`, `join_path`) |
| 5 | std.fs: atomic write or replacing rename, delete_tree, copy, make_dir with parents and mode, walk options, working_dir | Medium | done (spec 114: `write_atomic`, `delete_tree`, `copy`, `copy_tree`, `walk_relative`, `real_path`, `set_mode` on directories; make_dir already made parents) |
| 6 | `std.args` | Medium | done (spec 148, as `std.cli`) |
| 7 | Backoff and supervise; `workers.retry` (18) | Small | done (spec 114) |
| 8 | std.time: pattern format, HTTP and mail dates, ago | Small | done in spec 117, except the pattern format |
| 9 | sha256_hex, random_token, same_text, to_text_lossy, floor_div/mod, json.encode/quote | Small | done in spec 117 |
| 10 | sha1, hmac_sha1, base32; then TOTP | Small | done (spec 116; TOTP not yet) |
| 11 | `@trim`, error codes on `@size`/`@pattern` | Small | open |
| 12 | Webhook sign and check | Small | done in spec 117 |
| 13 | Bounded fetch with redirects and a host check | Medium | done (spec 153: `http.fetch`) |
| 14 | CSV, graph, keyset page, rate limit, list helpers, text.fill, terminal styling | Small each | CSV and text.fill (as `fill_template`) done in spec 117; the rest open |
| 15 | Package work: vo-postgres, vo-e2e, vo-markdown, oauth2, jobs | — | open (in the packages) |
| 16 | Hints toward existing std functions | Small | open |
| 17 | vochat, vositegen and voledger's postgres copy out of date; rename notes in CHANGELOG | Small | checked 2026-12-13: vochat migrates fully with `vo check`'s fixes (E0214, E0215, E0342); vositegen does not, because its own module `text` collides with `std.text` once E0215 rewrites its imports (a migration gap, open); voledger's copy is the program's own |
| 18 | Pure functions: intervals, top_k_by, unique_by, partition, durations, period bounds, business days | Small | done (spec 114: `contains` is `in_interval`) |
| 18 | Spec: state shared across workers (TTL/LRU store, get_or_compute, window counters) | Large | limits done (spec 149, `std.shared`); the store is declined for now, after measuring |
| 18 | `decimal.allocate` leftover rule | Small | done (decided 2026-12-13: largest remainder) |
