# Feedback from building veamo (2026-12-09)

veamo is a terminal client for Microsoft Teams: device-code OAuth, REST calls to Teams' chat and
presence services, a WebSocket push connection in a worker, a full-screen TUI, plus a read-only
Hacker News feed. It is about 6,100 lines of vo in 23 files (`../veamo`, commit `2027e14`), written
against vo 0.18.0 (commit `1a6fbee5`). This is what was missing or awkward along the way, most
costly first. Each item gives the problem, where it showed up in veamo, and a proposal; all are
open.

**Summary: 13 findings** (13 was added after the first 12 were done).
- Four cost the most code or safety: JSON keys (1), gzip (2), file scopes outside the start
  directory (3), detached processes (4).
- One is an inconsistency between std and programs (9): doc examples starting with `let`.
- The rest are small library gaps and conveniences.

What worked well is at the end.

## 1. Decoding JSON whose keys are not snake_case, or that has fields the record lacks

**Problem.** `from_json` matches field names exactly (fields must be snake_case) and fails on any
field the record does not declare (`unknown_field`, `src/json_derive.c:616`). The field annotations
(`@size`, `@range`, `@pattern`, `@default`, `@header`) can't name a JSON key. Most real APIs use
camelCase (`createdDateTime`, `regionGtms`, `skypeToken`) and send far more fields than a client
reads, so `from_json` can't be used on them at all.

**In veamo.** Every external payload is walked by hand: 113 calls to small helpers
(`util.text_or`, `member_or_null`, `int_or_zero`, `array_or_empty` in `src/util.vo`) across
`auth.vo`, `chatsvc.vo`, `people.vo`, `events.vo`, `attach.vo` and `hn.vo`. Typed records would
have replaced most of that, and caught misspelled keys at check time.

**Proposal.**
- An annotation naming the JSON key, `@json("createdDateTime")`.
- A per-call or per-record way to ignore unknown fields, such as `from_json_lenient` or
  `@lenient` on the record. Ignoring is the norm for clients; failing is the norm for servers
  validating input.
- Optionally, `Option[T]` for keys that may be absent (null already maps to `Option`, spec 076).

## 2. gzip / inflate in std

**Problem.** There is no way to decompress gzip or deflate data, although `src/inflate.c` exists
and is used by `vo package`.

**In veamo.** Teams' push service sends some bodies gzip-compressed and base64-encoded
(`X-Microsoft-Skype-Content-Encoding: gzip`, or a `cp` field). veamo can't read them, so it treats
each one as "something changed: fetch everything again over REST" (`src/events.vo`, a
`ponytail:` comment). Correct, but it costs requests and latency.

**Proposal.** `std.compress` with `gunzip(b: bytes) -> result[bytes]` and
`inflate(b: bytes) -> result[bytes]`, with a size limit like the HTTP body limit. It could also
let `std.http` accept `Content-Encoding: gzip`.

## 3. File scopes outside the start directory

**Problem.** File effect scopes are relative to where the program starts; an absolute scope is
E0506. Per-user state belongs under `$HOME` (`~/.config/app`, `$XDG_CONFIG_HOME`), so a program
that keeps such state must declare `file.read`/`file.write` with **no scope**. That gives up the
guarantee scopes exist for.

**In veamo.** The session (it holds a refresh token) first lived in `.veamo/` under the start
directory, so starting from another directory meant signing in again. Moving it to
`~/.config/veamo` turned `auth.Storage` into `file.read, file.write, env("HOME",
"XDG_CONFIG_HOME"), process("chmod")` (`src/auth.vo`, a `ponytail:` comment). The code touches one
directory, but nothing checks that any more.

**Proposal.** Scopes anchored at a named base resolved at run time, for example
`file.write(config "veamo/")`, `file.read(home ".config/veamo/")` or `file.write(data "app/")`.
The base would come from `HOME`/`XDG_*`, and the effects record would show the anchor. Paths stay
checked at run time against the resolved directory, as relative ones are now.

## 4. Starting a program that outlives the call, with a chosen environment

**Problem.** `std.process.run*` waits for the program to end and starts it with an empty
environment. A child that the started program puts in the background is ended when the call
returns.

**In veamo.** Opening a link in the browser (`src/opener.vo`) needed three workarounds:
- `sh -c 'setsid -f xdg-open "$1"' sh URL`: a plain `… &` job was killed as soon as `sh` exited,
  found by testing with a fake `xdg-open`;
- `process("sh")` as an effect, instead of only `process("xdg-open")`;
- an `env("DISPLAY", "WAYLAND_DISPLAY", "DBUS_SESSION_BUS_ADDRESS", "XDG_RUNTIME_DIR", …)` scope,
  to copy those variables into `run_with` by hand.

**Proposal.** Either or both:
- `process.spawn_detached(program, args, vars)`: start, don't wait, survive the caller's return.
- A `std.desktop.open(url)` (needs a new effect or a `process("xdg-open")` scope) that does the
  platform's right thing: `xdg-open`, `open`, `start`.

`run_with` could also take an `inherit: list[str]` of variable names to pass through under the
caller's `env` scope.

## 5. Small std gaps, each written by hand

| Missing | Written in veamo | Note |
|---|---|---|
| Percent-encoding | `util.url_encode`, `util.path_encode` | std has it privately (`std/security.vo:433 query_escape`, `std/web.vo:514 percent_decoded`) |
| base64url | `util.base64url_decode` | std has it privately (`std/security.vo:665`) |
| UUID v4 | `util.uuid4` / `uuid_from` | from `crypto.random_bytes` |
| Terminal display width | all of `src/width.vo` (wide table, zero-width marks, ZWJ, VS16) | `text.char_count` counts code points, not columns |
| Trimming one end of a string | `rich.trimmed(l, start)` | `trim` does both ends |
| `rfind`, find from an offset | slicing then `find` | |
| URL parsing | `hn.site` | `http.parse_url` is private |

**Proposal.** Export what std already has (`std.url`: `encode`, `decode`, `parse`;
`bytes.to_base64url`/`from_base64url`). Then add `crypto.uuid4()` (entropy),
`text.display_width(s)` (East Asian Width and emoji presentation), `text.trim_start`/`trim_end`,
and `text.rfind`.

## 6. A record copied with some fields changed

**Problem.** Records are shared references, and there is no syntax for "this record, with these
fields changed". Copying means listing every field.

**In veamo.**
- `rich.with_text` (`src/rich.vo`) exists only to copy a 9-field `Span` with new text.
- A test changed `story.id` on a record already stored in a list, and so silently changed the
  stored message too; the test failed for the wrong reason.

**Proposal.** `new Span { ..s, text: t }`: a new record, with every field not named taken from
`s`. It might also make the shared-reference behaviour easier to see in reviews.

## 7. Several cases in one `match` arm, and ignoring a result

**Problem.**
- A `match` on a variant must list every case (`else` is E0415), and an arm takes one case. A
  key handler that ignores ten keys spends twenty lines on `case home { return []; }` and the like.
  In veamo this pushed `on_key` over the 50-statement limit (W0703) twice
  (`src/keys.vo` `editing_key`/`move_or_erase`).
- Ignoring a `result` takes `match r { case ok() {} case err(_) {} }`, since `let _ =` is E0404.
  There are 46 `case err(_) {` arms in veamo, many of them only that.

**Proposal.**
- Grouped arms, `case home, end, insert { … }`, for cases without bindings.
- An `ignore(r)` builtin (or `let _ = r;` allowed for results) that documents the intent, and that
  the checker can still flag in reviews.

## 8. Constants that are lists

**Problem.** Constants are `int`, `float`, `bool` or `str` (E0332), and there are no global
variables.

**In veamo.** The Unicode width table is `fn wide_table() -> list[int]` (`src/width.vo`). It would
build about 200 elements per call, so the caller builds it at most once per line and passes it
down.

**Proposal.** `const` lists and maps of constant scalars, built once and immutable. That fits
tables, keyword sets and lookup maps.

**Decision (2026-12-09, declined).** The motivating case is gone: spec 088's `text.display_width`
replaces all of `width.vo`. Across the vo programs written so far (91 files) there are 9 zero-argument
functions returning a list or map; the others are small (2 to 29 entries, read once per request), and
the largest left (kvitter's `rules()`) calls functions, so a constant of scalars could not hold it. A
constant that is really built once must not be changed, which means a frozen flag checked by every
mutating operation or a read-only type; a constant copied at each use gains nothing over
`fn t() -> list[T] { return [...]; }` and would be a second spelling of it. The function idiom stays.

## 9. Doc-comment examples that start with `let`

**Problem.** std's doc comments contain 102 examples that start with `let`
(`#     let w: Worker[int, str] = …; tell(w, 21) == err(…) is true`). The same form in a program's
doc comment is E0110 "Expected an expression, found `let`", whether or not the binding is typed
and whether it ends `== x is true` or `is x`.

```vo
export record Box {
    n: int;
}

# Doubles a box's number.
#     let b = new Box { n: 2 }; twice(b) is 4
export fn twice(b: Box) -> int {
    return b.n * 2;
}
```

`vo test` reports `a.vo:6:7: error[E0110]`.

**In veamo.** Examples with setup were rewritten as `test` blocks (`schedule.wait_ms`).

**Proposal.** Accept the same example form in programs as in std, or document the difference and
point E0110 at it.

## 10. One request per HTTP connection

**Problem.** `std.http` sends `Connection: close` on every request (`std/http.vo:4`, a
`ponytail:`), so each request pays a new TCP and TLS handshake.

**In veamo.** Opening a chat is a few requests to the same host (history, read mark, presence).
Each one sets up TLS again, which is visible as latency on slow networks.

**Proposal.** Keep connections alive per host for a short idle time; spec 080 did it for POST in
one place. Recordings and replay are unchanged.

**Decision (2026-12-09).** Already the case: since the perf sweep (2026-11-28, item 2) std.http keeps
a connection per host and port, HTTPS included, and spec 080 extended it to clients that only send
POSTs (`src/net.c`, `tests/http_keep.py`; the guide describes it). `Connection: close` is only in the
recorded request text and is left out on the wire. The `ponytail:` line at the top of `std/http.vo` was
stale and is corrected. Two limits remain and were kept: a connection is dropped 4 s after its answer
(below the 5 s idle timeouts of Apache and Node, so a POST never races a server's close) and at most 4
are kept; requests to one host more than 4 s apart, or to more than 4 hosts, open new connections.
Honouring a server's `Keep-Alive: timeout=N` is possible if a program shows the need.

## 11. The worker gets new values only by message

**Not a problem, noted for docs.** veamo's push worker needs the session again whenever tokens are
renewed. The pattern that works:
- the program `tell`s the worker each new value;
- the worker drains `next_message(link, Wait.at_most(0))` between reads;
- the worker keeps the latest value in a record of its own (`src/trouter.vo` `Current`,
  `take_news`).

A short example in `site/docs/guide/workers.md` ("a worker that follows changing settings") would
save working this out.

## 12. `vo run`'s 10-second default

**Minor.** A long-running client stops after 10 s under `vo run` unless given `--timeout 0`; `vo
build` has no limit. It is documented, but it surprised once. A hint in R0009's message when
`--timeout` was not given ("long-running program? `--timeout 0` or `vo build`") would answer it
where it happens.

## 13. `@default` does not cover `null`

Found porting veamo to spec 084 (veamo commit `6dcf1a7`, vo at `e89cf7c5`), after the batch above.

**Problem.** `@default(v)` applies only when a key is absent. A key that is present with `null`
fails the read, even under `from_json_lenient`:

```vo
record R {
    @default("")
    url: str;
}
# {"url":null} read as R: err("url: expected string, got null")
```

Only an `option.Option[T]` field takes `null` (spec 076). So a field that one service may send as
absent or as `null` must be an `Option`, and every read of it needs `option.or_else(x, "")`.

**In veamo.** Hacker News sends `null` for a deleted comment's `author` and `text` and for a text
post's `url`. Those fields became `Option[str]`, with a local `or_empty` helper around each read
(`src/hn.vo`).

Chat messages were not ported at all, nor the Trouter push envelope and allocation, nor cards. That
leaves 84 hand reads in `chatsvc.vo`, `events.vo`, `attach.vo`, `trouter.vo` and `main.vo`. Teams
payloads there carry many optional text fields whose `null`-or-absent behavior is unknown. With a
strict field, one unexpected `null` fails the whole history page, which the hand reads never did.
An `Option` for every field would cost as many `or_else` calls as the helpers it replaces.

A second, smaller gap sits next to this one. Teams sends some numbers as text (`"deletetime":
"1700000000005"`), and `{"n":"5"}` read into an `int` is `err("n: expected integer, got string")`.
veamo's `int_or_zero` accepts both forms.

**Proposal.**
- `@default(v)` also applies to `null`, so `null` and absent read the same, as they already do for
  `Option` fields. This is a behavior change only for programs that rely on `null` being refused
  for a field with a default.
- Or, to keep that refusal possible, a separate annotation, `@default_null(v)` or
  `@default(v, null)`.
- Numbers as text: probably leave it. A `@json("key", text)` mode that reads `"5"` as `5` would
  fit, but it is rarer and easy to keep by hand.

## What worked well

- **Effects and the effects record.** Every new capability showed up as a one-line diff to approve
  and caught at least one mistake: network for HN, `process("chmod")`, `process("sh")`, the env
  names. Named effect sets kept the signatures readable.
- **Pure core, effects at the edges,** with W0701/W0702/W0703 pushing toward it. It left most of
  veamo testable without a network: 164 tests, including the protocol frames, HTML and Markdown
  conversion, and the screen.
- **`websocket.scripted_socket`, `vo test`'s fixed clock and seed, and property tests.**
- **`std.workers` with `terminal.receive_key_or_first`,** which made "keys, resizes and pushes in
  one loop" straightforward.
- **Error messages that come with a fix,** and `vo fmt`.

## Status

| # | Finding | Size | Status |
|---|---|---|---|
| 1 | JSON keys and unknown fields | Medium | done (spec 084) |
| 2 | gzip / inflate in std | Small | done (spec 085; gzip only) |
| 3 | File scopes anchored outside the start directory | Medium | done (spec 086) |
| 4 | Detached processes, desktop open | Medium | done (spec 087; no std.desktop) |
| 5 | Export percent-encoding, base64url, URL parsing; add uuid4, display width, trim_start/end, rfind | Small | done (spec 088) |
| 6 | Record update syntax | Medium | done (spec 089: `clone(v)` instead of spread syntax; see the spec's review) |
| 7 | Grouped match arms, `ignore(r)` | Small | done (spec 090: grouped arms; `ignore(r)` declined, see the spec) |
| 8 | List and map constants | Medium | declined (2026-12-09, see the decision under 8) |
| 9 | Doc examples with `let` in programs | Small | done (spec 091; two other std/program example differences noted there) |
| 10 | HTTP keep-alive | Medium | already done (perf sweep 2026-11-28, spec 080); stale comment fixed, see under 10 |
| 11 | Workers guide: following changing values | Small | done (spec 092; veamo's `take_news` takes one message per round: see there) |
| 12 | R0009 hint about `--timeout 0` | Small | done (spec 093) |
| 13 | `@default` also for `null` (numbers as text: probably not) | Small | done (spec 094: lenient reads only; numbers as text declined) |
