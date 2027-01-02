# The standard library

The standard library is a set of modules written in vo and built into the toolchain, among them JSON, time, text, randomness, HTTP and HTTPS, and the ordered collections. You import one module at a time with `import std.MODULE;` and then write each item as `MODULE.NAME`.

## How the library works

The library is small on purpose. Common operations on strings, lists and maps are
[builtins](../reference/builtins.md), always available without an import: `len`, `split`, `join`,
`trim`, `sort`, `keys` and so on. The modules hold everything else that most programs need: reading
and writing JSON, dates and times, text formatting, random choices, HTTP and HTTPS, and the neighbors and
ranges of the ordered collections.

Library modules are imported like your own files, one module per line, and their items are written with
the module's name (`json.parse_json`, `text.pad_left`):

```text
import std.json;
import std.text;
```

Nothing has to be installed, because the modules are compiled into `vo`. They are ordinary vo code, so their
functions have signatures, generics and effects like yours.

The rules are in [Standard library and packages](../reference/standard-library-and-packages.md).

## Finding what is there

The reference does not list the library's items. `vo doc` does, generated from the library itself, so
it always matches the toolchain you have:

- `vo doc` lists every builtin and every module;
- `vo doc std.text` lists one module's items with a one-line description each;
- `vo doc std.text.pad_left` prints one item: its exact signature, its effects and an example.

```vo
import std.text;

fn main() uses console {
    print(text.pad_left("7", 3, "0"));
}
```

```console
$ vo doc std.text.pad_left
fn pad_left(s: str, width: int, fill: str) -> str
    s padded on the left with fill (one character) to width characters.
    use: import std.text; then text.pad_left
    example: pad_left("7", 3, "0") is "007"
$ vo doc std.random.pick
fn pick[T](xs: list[T]) -> result[T] uses random
    A random element of xs; an empty list is an error.
    use: import std.random; then random.pick
    example: pick([7]) == ok(7) is true
```

With `--json`, each item is a `doc` record with `signature`, `params`, `returns`, `effects`,
`description` and `example`. The same pages are on this site: [std.json](../std/json.md),
[std.time](../std/time.md), [std.text](../std/text.md), [std.random](../std/random.md),
[std.http](../std/http.md), [std.tcp](../std/tcp.md), [std.bits](../std/bits.md), [std.decimal](../std/decimal.md), [std.lists](../std/lists.md), [std.workers](../std/workers.md), [std.terminal](../std/terminal.md), [std.sse](../std/sse.md), [std.websocket](../std/websocket.md), [std.log](../std/log.md), [std.metrics](../std/metrics.md), [std.collections](../std/collections.md), [std.path](../std/path.md), [std.matrix](../std/matrix.md), [std.cli](../std/cli.md), [std.parquet](../std/parquet.md) and [std.shared](../std/shared.md). Event streams and WebSockets have their own chapter, [Events and WebSockets](events.md).

## Effects of library functions

Most library functions are pure. The ones that are not say so in their signature: `sleep` uses `clock`,
`pick` uses `random`, `get` uses `net`. Their effects work like those of builtins:

- the function that calls one declares the effect, with any scope it likes
  ([E0501](../errors/E0501.md) otherwise, with a fix that adds it);
- the call runs with the caller's grant, so `uses net("localhost")` limits `std.http.get` to that
  host at run time ([R0010](../errors/R0010.md) for any other);
- library functions do not appear in `vo.effects`, but the functions that call them do, with the effects
  they declare.

A generic library function that takes a function, such as `serve`, has the effects of the function you
pass it, as with [generics](generics.md) and effect parameters.

## Names

Each library name means one thing across the modules, so two imports never clash and an agent can guess
a name from another module's. Some pairs stay apart on purpose. vo has no overloading, so a function
that works on several types has a name per type: `std.collections` has `first` (sets), `first_key`
(maps), `front` (deques) and `peek` (queues), and `between` beside `keys_between`; `std.decimal` has
`total` and `absolute` where lists have `sum` and the builtin `abs`. `std.web`'s `with_cookie` returns a
`result` because it checks the cookie a browser would refuse; `with_header` checks nothing and returns
the answer. A function that reads a value from text is `parse_KIND`, and its error is
`invalid KIND: TEXT`; a function that decodes an encoding into bytes is `from_KIND` (`from_hex`).

## std.json

JSON text as a `Json` variant: `null`, `boolean(bool)`, `integer(int)`, `number(float)`, `text(str)`,
`array(list[Json])` and `object(map[str, Json])`. `parse_json` reads text, `write_json` and
`write_json_pretty` write it. To read a document, use `match` on the variant, or the readers, which
return a `result` so that `try` passes a missing or mistyped field up as an error that names it:
`member`, `at`, `as_text`, `as_int`, `as_array`, `text_field`, `int_field` and others.

```vo
import std.json;

fn main() -> result[void] uses console {
    let doc = try json.parse_json(
        `{"order": 1042, "lines": [{"sku": "tea", "qty": 2}, {"sku": "scone", "qty": 1}]}`
    );
    let counts = new map[str, json.Json];
    var total = 0;
    for line in try json.as_array(try json.member(doc, "lines")) {
        let qty = try json.int_field(line, "qty");
        set counts[try json.text_field(line, "sku")] = json.Json.integer(qty);
        set total = total + qty;
    }
    set counts["total"] = json.Json.integer(total);
    print(try json.write_json_pretty(json.Json.object(counts)));
    match json.parse_json(`{"order": }`) {
        case ok(_) {
            print("parsed");
        }
        case err(e) {
            print("error: " + e);
        }
    }
    return ok();
}
```

```output
{
  "tea": 2,
  "scone": 1,
  "total": 3
}
error: invalid json at line 1, column 11: expected a value, found `}`
```

Object members keep their order, both when reading and when writing. A number that fits an `int` is
`integer`; anything else is `number`. Writing a NaN or an infinite number is an error, since JSON has
neither. Details: [std.json](../std/json.md).

To read another service's answer into records, declare the fields the program uses and read with
`from_json_lenient`, which skips every key the records do not declare. `@json("key")` gives a field
the key the service uses, and an `option.Option` field is `none` when its key is absent or `null`. A field
with `@default(v)` is `v` when its key is absent and, in the lenient read, when it is `null`.
`from_json` is the strict form, for input a server checks, and it treats an undeclared key as a problem.

```vo
import std.json;
import std.option;

record Message {
    id: str;
    @json("createdDateTime")
    created: str;
    @json("editedDateTime")
    edited: option.Option[str];
}

record Page {
    messages: list[Message];
}

fn main() -> result[void] uses console {
    let doc = try json.parse_json(
        `{"messages": [{"id": "1", "createdDateTime": "2026-12-09T08:00:00Z", "type": "Message"}], "_metadata": {}}`
    );
    let page: Page = try json.from_json_lenient(doc);
    for m in page.messages {
        print(m.id + " " + m.created + " " + str(m.edited == option.Option.none));
    }
    let strict: result[Page] = json.from_json(doc);
    match strict {
        case ok(_) {
            print("read");
        }
        case err(e) {
            print("error: " + e);
        }
    }
    return ok();
}
```

```output
1 2026-12-09T08:00:00Z true
error: messages[0].type: unknown field; _metadata: unknown field
```

`json.quote(s)` writes one string literal, and `json.encode(v)` writes any value whose type derives
json as text; neither can fail.

## std.time

Times are `int` milliseconds since 1970-01-01 UTC, so arithmetic is plain addition, and `days`,
`hours`, `minutes` and `seconds` turn a count into milliseconds. `parse_time` reads ISO 8601 text
(a date, or a date and time with `Z` or an offset) and `format_time` writes it in UTC. `from_ms` gives a
`DateTime` record with the calendar fields and the weekday; `to_ms` and `date` go back. The builtin `now_ms()` reads
the clock.

```vo
import std.time;

fn main() -> result[void] uses console, clock {
    let names = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"];
    let ordered = try time.parse_time("2026-02-27T16:30:00+01:00");
    let due = ordered + time.days(3) + time.hours(2);
    print("ordered " + time.format_time(ordered));
    print("due     " + time.format_time(due) + " (" + names[time.from_ms(due).weekday - 1] + ")");
    print("now     " + time.format_time(now_ms()));
    return ok();
}
```

```console
$ vo run --clock-ms 1772236800000 main.vo
ordered 2026-02-27T15:30:00Z
due     2026-03-02T17:30:00Z (Mon)
now     2026-02-28T00:00:00Z
```

`now_ms()` needs `clock`, and returns the real time unless the run fixes it with `--clock-ms N`, as here; in
`vo test` it starts at 0 (see [Determinism](determinism.md)). `sleep` and `local_zone` need it too;
everything else in the module is pure.
Details: [std.time](../std/time.md).

`sleep(ms)` waits (needs `clock`), for example between retries, in a polling loop or for a rate limit. With the
real clock it really waits, without using the processor, and never past `--timeout` ([R0009](../errors/R0009.md)). With a fixed clock, as in every
`vo test` and with `--clock-ms`, it returns at once and moves the clock on, so code that sleeps is tested
instantly and exactly; `vo replay` does not wait either.

A wait with a time limit (`std.tcp`, `std.udp`, an HTTP request, a `std.workers` message) really waits, also in a test. When
its limit passes, a fixed clock moves on by the limit, as at a `sleep`. So a loop that waits until a deadline ends in a test too.

`now_ms()` is the wall clock: somebody, or the network time, can set it back. To measure how long something takes, or to decide when a wait
is over, take the difference between two readings of `elapsed_ms()`, which only goes forward, or of `elapsed_us()` for microseconds.
In a test both follow the test's clock.

`stop_requested()` says whether the program is asked to stop, by Ctrl-C (SIGINT) or SIGTERM. Asking turns on a clean stop: the first
signal no longer ends the program. It ends the wait in progress instead, and the program finishes and returns:

```vo
import std.time;

fn main() uses console, clock {
    var ticks = 0;
    while not time.stop_requested() and ticks < 3 {
        set ticks = ticks + 1;
        time.sleep(10);
    }
    print("ticks: " + str(ticks));
}
```

`read_line` then answers `err("eof")`; a program that reads all of its input at once (`std.bytes.read_stdin`) ends at the signal. A
second signal ends the program, and so do 30 seconds (`--drain`). A server asks `http.stopping()`, which gives the same answer
([Stopping](operating.md#stopping)); a test sets it with `http.scripted_stopping(true)`.

```vo
import std.time;

fn main() uses console, clock {
    let start = now_ms();
    var pause = 50;
    for _ in 0..3 {
        time.sleep(pause);
        set pause = pause * 2;
    }
    print("waited " + str(now_ms() - start) + " ms");
}
```

```console
$ vo run --clock-ms 0 main.vo
waited 351 ms
```

### Time zones

A date for a person needs a zone. `load_zone("Europe/Stockholm")` gives a `Zone` from the tz database
that is built into `vo`. It needs no effect and no file on the machine, so the same program prints the
same local time everywhere, in a test and in a container that holds nothing but the program. Names are
exact; an unknown one is an error value, and `zone_names()` lists them all. `offset_zone(ms)` is a
zone that is always that far east of UTC.

`in_zone(z, ms)` is the calendar time a clock in the zone shows, `offset_at` and `abbreviation_at` give
the offset and its name (`CEST`), and `format_in` writes ISO 8601 text with the offset, which
`parse_time` reads back to the same instant.

The other direction is input, where a person has typed a local date and time. `from_local(z, d)` returns the
instant only when there is exactly one. Twice a year there is not. When the clocks go forward an hour
of local time does not exist (`skipped`, with the instant of the change), and when they go back an hour
happens twice (`repeated`, with both instants). The error type makes the program handle
both cases, so `from_local` never picks an instant silently.

```vo
import std.time;

fn booking(z: time.Zone, month: int, day: int, hour: int, minute: int) -> str {
    let d = new time.DateTime {
        year: 2026,
        month: month,
        day: day,
        hour: hour,
        minute: minute,
        second: 0,
        ms: 0,
        weekday: 0
    };
    match time.from_local(z, d) {
        case ok(ms) {
            return "booked for " + time.format_in(z, ms);
        }
        case err(e) {
            match e {
                case invalid(reason) {
                    return "not a time: " + reason;
                }
                case skipped(change) {
                    return "no such time: the clocks go forward to " + time.format_in(z, change);
                }
                case repeated(r) {
                    return "twice that night: " + time.format_in(z, r.first) + " or " + time.format_in(z, r.second);
                }
            }
        }
    }
}

fn main() -> result[void] uses console {
    let z = try time.load_zone("Europe/Stockholm");
    let sent = try time.parse_time("2026-07-01T12:00:00Z");
    let d = time.in_zone(z, sent);
    print(format("sent {}:{:02} {} on {} July", d.hour, d.minute, time.abbreviation_at(z, sent), d.day));
    print(time.format_in(z, sent));
    print(booking(z, 3, 30, 9, 0));
    print(booking(z, 3, 29, 2, 30));
    print(booking(z, 10, 25, 2, 30));
    return ok();
}
```

```console
$ vo run main.vo
sent 14:00 CEST on 1 July
2026-07-01T14:00:00+02:00
booked for 2026-03-30T09:00:00+02:00
no such time: the clocks go forward to 2026-03-29T03:00:00+02:00
twice that night: 2026-10-25T02:30:00+02:00 or 2026-10-25T02:30:00+01:00
```

`local_zone()` is the zone of the machine the program runs on, for tools that print times for whoever
runs them. It needs `clock`, and reads the `TZ` variable (when that is a name `load_zone` accepts) and
otherwise the machine's `/etc/localtime`, and gives UTC when neither says anything. With a fixed clock,
as here and in every `vo test`, it is UTC, and `vo replay` gives the zone that was recorded.

```vo
import std.time;

fn main() uses console, clock {
    let z = time.local_zone();
    print("it is " + time.format_in(z, now_ms()) + " in " + z.name);
    print("zone data: " + time.tzdata_version());
}
```

```console
$ vo run --clock-ms 1772236800000 main.vo
it is 2026-02-28T00:00:00+00:00 in UTC
zone data: 2026f
```

Zone rules change a few times a year, when a government moves its summer time. The data inside `vo` is
the release that `tzdata_version()` and `vo version` name, and a newer `vo` brings a newer release. A
program that cannot wait reads a compiled zone file of its own (the format of `/usr/share/zoneinfo`)
with `std.fs.read_bytes` and passes it to `zone_from_bytes(name, data)`.

### Values that expire

A service holds things that are only good for a while: a token another system issued for 30 minutes, a
cached response, a lease. `time.Expiring[T]` keeps such a value together with the moment it stops being
valid, and gives the value only to `held.value_at(now)`, which returns a result: the value before that
moment, and `err("expired at 1800000, read at 2400002")` from then on. A function that receives a
`time.Expiring[str]` cannot use the token without stating a time and handling the expired case; the
checker refuses everything else. Make one with `expiring(value, expires_at)` or, when the other system
says how long, `expiring_for(value, now, ms)`. `left_ms(held, now)` is the time left, and
`held.expires_at` the moment.

The read takes the time as an argument and reads no clock, so it needs no effect. Read `now_ms()` once
and pass it down. To ask for a value that is still good a minute from now, read it at that time.

```vo
import std.time;

record Issued {
    token: str;
    lifetime_ms: int;
}

fn sign_in(attempt: int) -> Issued {
    return new Issued { token: "token-" + str(attempt), lifetime_ms: time.minutes(30) };
}

fn usable(held: time.Expiring[str], now: int, attempt: int) -> time.Expiring[str] {
    match held.value_at(now + time.minutes(1)) {
        case ok(_) {
            return held;
        }
        case err(_) {
            let issued = sign_in(attempt);
            return time.expiring_for(issued.token, now, issued.lifetime_ms);
        }
    }
}

fn main() -> result[void] uses console, clock {
    var held = time.expiring("", 0);
    for attempt in 1..4 {
        let now = now_ms();
        set held = usable(held, now, attempt);
        let token = try held.value_at(now);
        print(token + ", " + str(time.left_ms(held, now) / 60000) + " minutes left");
        time.sleep(time.minutes(20));
    }
    return ok();
}
```

```console
$ vo run --clock-ms 0 main.vo
token-1, 30 minutes left
token-1, 9 minutes left
token-3, 30 minutes left
```

An expiring value holds a function, so it cannot be compared with `==` (E0308), turned into JSON
(E0328) or returned from a task (E0314), and neither can a record that holds one. To keep one in a
database or send it elsewhere, keep the value and the moment as two fields and wrap them again:

```vo
import std.time;

record Stored {
    token: str;
    expires_at: int;
}

fn main() -> result[void] uses console, clock {
    let now = now_ms();
    let held = time.expiring_for("token-1", now, time.minutes(30));
    let row = new Stored { token: try held.value_at(now), expires_at: held.expires_at };
    let again = time.expiring(row.token, row.expires_at);
    print(str(again.value_at(now) == held.value_at(now)));
    return ok();
}
```

```output
true
```

`parse_duration("1h30m")` and `duration_text` read and write durations for settings and logs.
`start_of(ms, Period.month, zone)` and `end_of` give where a day, week (from Monday), month or year
begins and ends in a zone, through DST changes, and `add_business_days` and `business_days_between`
count Monday to Friday with a list of holidays you give.

`http_date` and `parse_http_date` write and read the dates of HTTP headers (`Last-Modified`,
`If-Modified-Since`; all three forms HTTP allows are read), `mail_date(ms, zone)` writes a mail's `Date`
header, `weekday_name` and `month_name` give the English names, and `ago(then, now)` gives "5 min ago"
for a page.

## std.text

Text helpers beyond the builtins: `starts_with`, `ends_with`, `contains`, `replace`, `repeat`,
`pad_left` and `pad_right`, `align_left` and `align_right` for columns, `lines` and `words` for
splitting input. `align_left` and `align_right` count terminal columns (`display_width`: 2 for CJK
characters and emoji, 0 for combining marks), so a column of names with accents or CJK still lines up;
`pad_left` and `pad_right` count characters. The `format` builtin pads by characters in one call:
`format("{:<18}{:>6}", page, visits)`. `trim_start` and `trim_end` trim one end; `rfind` finds the last
match.

```vo
import std.text;

fn main() uses console {
    let log = "# visits per page\n/home  120\n/about 7\n\n/blog/first-post 46\n";
    print(text.align_left("page", 18) + text.align_right("visits", 6));
    print(text.repeat("-", 24));
    for line in text.lines(log) {
        let ws = text.words(line);
        if len(ws) != 2 or text.starts_with(line, "#") {
            continue;
        }
        print(text.align_left(text.replace(ws[0], "-", " "), 18) + text.align_right(ws[1], 6));
    }
    print(str(text.contains(log, "/blog")));
}
```

```output
page              visits
------------------------
/home                120
/about                 7
/blog/first post      46
true
```

`char_count(s)` counts characters where `len(s)` counts bytes, and `equal_fold(a, b)` compares without
letter case. The builtins `upper` and `lower` map Latin, Greek and Cyrillic letters (`upper("åäö")` is
`"ÅÄÖ"`); a letter whose upper case is several characters, such as `ß`, stays as it is.

`lines` drops a trailing carriage return and the empty line after a final newline; `words` splits on
any run of spaces, tabs and newlines, so it ignores the double space after `/home`.

For text shown to people: `truncate(s, columns, "…")` cuts a title to a width and `fit_columns(s, n)`
also pads it, `wrap(s, columns)` breaks a paragraph into lines (for a plain-text mail or a terminal),
and none of them splits a character from its accent, an emoji sequence or a flag. `squish` collapses
white space, `slug` makes `"Effects & Scopes!"` into `"effects-scopes"`, and `distance` with `closest`
gives "did you mean". For text you store or log: `has_control` finds control characters and
`strip_control` removes them (a terminal escape in a user's name cannot then drive a terminal). For
HTML a service sends, a mail body or an error page, `html_escape` makes text safe in an element and in
a quoted attribute; `html_unescape` decodes the entities of a page or feed it fetched. Details:
[std.text](../std/text.md).

`fill_template("Hi {name}!", values)` fills a template from a map; its `err` names a placeholder the
map lacks, so a typo in a mail template is found, and `{{` and `}}` are literal braces.

## std.random

`unit` (a float in [0, 1)), `pick` (a random element) and `shuffled` (a shuffled copy). With the builtin
`random_int`, they all need `random`, and they all follow the run's seed, so the same `--seed N` gives the
same choices.

```vo
import std.random;

fn main() -> result[void] uses console, random {
    let people = ["ana", "bo", "cy", "di"];
    print("order: " + join(random.shuffled(people), ", "));
    print("on call: " + try random.pick(people));
    print("die: " + str(random_int(1, 6)));
    return ok();
}
```

```console
$ vo run --seed 7 main.vo
order: cy, bo, di, ana
on call: bo
die: 2
```

Without `--seed`, `vo run` picks a seed of its own, so the output changes from run to run. `pick`
returns a `result` because an empty list has nothing to pick; `shuffled` leaves its argument unchanged.
Details: [std.random](../std/random.md).

## std.http

HTTP and HTTPS. `get` and `post` send a request and return a `Response` with the status, the
headers in order and the body; `response_header` reads a header without regard to case (`none` when it is missing). They need `net`, scoped
to the hosts the program may reach. To build a URL, put text into a query value with
`percent_encode` and into a path segment with `percent_encode_path` (which keeps `:` and `@`);
`percent_decode` reverses both, and `parse_url` splits a URL into `tls`, `host`, `port` and `target`.

```vo
import std.http;
import std.option;

# Print the status and content type of the local status page.
fn main() -> result[void] uses console, net("localhost") {
    let r = try http.get("http://localhost:8000/status");
    print(str(r.status) + " " + option.or_else(http.response_header(r, "content-type"), ""));
    print(r.body);
    return ok();
}
```

```console
$ vo effects main.vo
main uses console, net("localhost")

main.vo:main uses console, net("localhost")
0 errors, 0 warnings
```

A failed connection is an `err`, like any other failure. A request to a host outside the `net` scope
stops the program with [R0010](../errors/R0010.md) before anything is sent.

`send(method, url, headers, body, timeout_ms)` is the general form: any method, request headers such
as `Authorization`, and a timeout of the request's own (`0` for none, though the run's `--timeout` still
applies). When the timeout passes, the result is `err("the request to HOST:PORT timed out")` and the
program goes on.

```vo
import std.http;

# Replace one note on an API that wants a token, waiting at most 5 seconds.
fn put_note(token: str, id: int, json: str) -> result[http.Response] uses net("api.example.com") {
    let headers = [
        new http.Header { name: "Authorization", value: "Bearer " + token },
        new http.Header { name: "Content-Type", value: "application/json" }
    ];
    return http.send("PUT", "https://api.example.com/notes/" + str(id), headers, json, 5000);
}

fn main() uses console {
    print("ready");
}
```

```output
ready
```

`send` sets `Host`, `Connection` and `Content-Length` itself and refuses them, and refuses a header
name or value that could start another line, so text from outside cannot add headers to a request.

A connection is kept for up to 4 seconds and used again for the next request to the same host and
port, so a run of requests to one HTTPS service pays for one handshake. A `GET` uses any kept
connection, and is sent once more on a new one when the server had closed it. Another method uses a
kept connection only when the server has shown that it keeps connections (it answered
`Connection: keep-alive`, or the connection has carried two requests); when that connection ends
without an answer the request is sent again only if it did not reach the server's program, and is an
`err` otherwise, as any failed request. `HEAD` always uses a connection of its own. A recording shows
every request with `Connection: close`, kept connection or not.

An `https://` URL works the same way, on port 443 unless the URL names another. The request is sent
only after the server proves it is the host in the URL. Its certificate must lead to an authority in
the machine's trust store, be valid now, and name the host. TLS 1.3 and 1.2 are accepted, with modern
ciphers only. Anything else is an `err` that says what is wrong, and nothing turns verification off:

| `err` | What to do |
|---|---|
| `the certificate of HOST:PORT is not trusted` | an authority the machine does not trust (or the server left out an intermediate): for a private or test authority, run with `--ca-file` |
| `the certificate of HOST:PORT is self-signed and not trusted` | give the certificate itself with `--ca-file`, or use a real authority |
| `the certificate of HOST:PORT is for another host` | the URL's host is not in the certificate: use the name it was issued for |
| `the certificate of HOST:PORT has expired` / `is not valid yet` | the server's certificate (or the machine's clock) is wrong |
| `HOST:PORT offers no TLS version or algorithm that vo accepts` | the server only speaks old TLS or weak ciphers |
| `the connection to HOST:PORT was tampered with` | something on the network changed the data |
| `the TLS handshake with HOST:PORT failed` | the server broke the protocol |
| `no trusted certificate authorities found (looked in ...)` | the machine has no trust store: install one, or use `--ca-file` |

`vo run --ca-file FILE` (and `vo test`) trusts the authorities in a PEM file for that run, in addition
to the machine's store, such as a company's internal authority or the test authority of a local HTTPS server.
The person running the program decides; the program cannot. A recording made with `--record` keeps the
requests and responses, marked as HTTPS, and never any keys; `vo replay` needs neither the network nor
the authorities.

`serve(address, handle)` reads many requests at once and calls `handle` for one at a time, in the order
they arrive complete (see [Concurrency](concurrency.md)), with each `Request`,
sending back the `Response` it returns, until the program receives Ctrl-C or SIGTERM. The caller
declares `serve` with the address (`"8000"` for this machine only, `"0.0.0.0:8000"` for the network)
and the handler's effects:

```vo
import std.http;

fn answer(req: http.Request) -> http.Response {
    if req.path == "/health" {
        return new http.Response { status: 200, headers: new list[http.Header], body: "ok\n" };
    }
    return new http.Response { status: 404, headers: new list[http.Header], body: "not found\n" };
}

fn main() -> result[void] uses serve("8000") {
    try http.serve("8000", answer);
    return ok();
}
```

```console
$ vo effects main.vo
main uses serve("8000")

main.vo:main uses serve("8000")
0 errors, 0 warnings
```

The handler here is pure, so it can only compute a response from the request. A handler that stops with a
runtime error answers 500 and the server goes on; `--timeout` limits each handler call, not the server.

A `Request` has `method`, `path` (without the query), `query`, `headers` in the order they were sent,
`body`, and `peer`: the client's `"a.b.c.d:port"`, the other end of its TCP connection, over TLS too.
`peer` is never taken from a header. Behind a proxy it is the proxy's address, and the program decides
whether to trust `X-Forwarded-For`. A request built in a test (`web.request`) has `peer` `""`, and the test
can set one with `set r.peer = "10.0.0.2:6881"`.

A client that speaks HTTP/1.1 and does not send `Connection: close` keeps its connection for the next
request, for up to 10 seconds between requests. The server holds 64 connections; when a new one
arrives and all are taken, the one that has waited longest for its next request is closed. A
recording shows every response with `Connection: close`, kept connection or not.

`serve_workers(address, workers, setup, handle)` answers up to `workers` requests at once, so a slow
request (a large query, a call to another service) no longer delays the others. Each worker is a
separate process that runs `setup` once, keeps its result (a database connection, say), and calls
`handle` with it for one request at a time. Nothing in memory is shared between requests, so keep state
in a database and change it inside a `transaction`; reading a file, changing it and writing it back
loses updates when two requests do it at once.

```vo
import std.http;
import std.sqlite;

fn open_db() -> result[sqlite.Database[uses file.read, file.write]]
    uses file.read("data/"), file.write("data/") {
    return sqlite.open("data/app.db");
}

fn hit(db: sqlite.Database[uses file.read, file.write], req: http.Request) -> http.Response
    uses file.read("data/"), file.write("data/") {
    let saved: result[int] = sqlite.transaction(db, fn() {
        let c = try sqlite.exec(db, sqlite.sql("insert into hits (path) values (?)"), [sqlite.Value.text(req.path)]);
        return ok(c.last_id);
    });
    match saved {
        case ok(id) {
            return new http.Response {
                status: 200,
                headers: new list[http.Header],
                body: "hit " + str(id) + "\n"
            };
        }
        case err(e) {
            return new http.Response { status: 500, headers: new list[http.Header], body: e + "\n" };
        }
    }
}

fn main() -> result[void] uses file.read("data/"), file.write("data/"), serve("8000") {
    return http.serve_workers("8000", 4, open_db, hit);
}
```

`vo run --workers N main.vo` overrides the count, and `--port N` the port. A handler that fails answers 500 and its worker goes
on; a worker that dies is replaced; Ctrl-C or SIGTERM answers the requests already read, then
`serve_workers` returns `ok()`. A recording keeps each request's inputs together, and `vo replay` runs
the requests one at a time in one process, with the same responses. For an API, `std.web` adds routes,
typed input, JSON answers and error bodies on top. See [Building APIs](apis.md).

A server can be recorded and replayed like any program (see [Determinism](determinism.md)). Details:
[std.http](../std/http.md); the [notes-api](../examples/notes-api.md) and
[status-board](../examples/status-board.md) examples are complete servers.

A body larger than 16 MiB, or one you want while it arrives, is read with `send_stream` (see
[Large inputs](files-and-processes.md#large-inputs)).

### Fetching a URL somebody else chose

A link preview, a feed or an import reads an address that a user typed. With `get`, that user could make your
service call its own database, a neighbor on its network, or the cloud's metadata address. `http.fetch` reads such
a URL from public addresses only, within limits you state:

```vo
import std.bytes;
import std.http;

fn page(url: str) -> result[str] uses net {
    let got = try http.fetch(url, new http.FetchOptions {
        headers: [new http.Header { name: "Accept", value: "text/html" }],
        max_bytes: 262144,
        deadline_ms: 3000,
        max_redirects: 3,
        allow_http: false,
        allow_private: false
    });
    if got.status != 200 {
        return err("the page answered " + str(got.status));
    }
    return ok(bytes.to_text_lossy(got.body));
}

fn main() uses console, net {
    for url in ["https://127.0.0.1/admin", "http://example.com/", "https://example.com:8443/"] {
        match page(url) {
            case ok(html) {
                print(str(len(html)));
            }
            case err(m) {
                print(m);
            }
        }
    }
}
```

```output
`127.0.0.1` does not lead to a public address
only https:// is fetched: http://example.com/
only the usual port is fetched: https://example.com:8443/
```

- **The address is checked, not the name**, where the connection is made, and again for every redirect. A public name
  that leads to a private address is refused, also when its answer changes between two lookups.
- **`deadline_ms` covers everything**: lookups, redirects and the body. When it passes, the result is an `err`.
- **A body longer than `max_bytes` is cut there**, and `complete` is false. A preview needs only the beginning; an import
  should treat it as an error.
- **`got.url` is the address that answered**, after the redirects. A status such as 404 is an answer, not an `err`.
- **Your headers go to the first host.** A redirect to another host, scheme or port gets them without `Authorization`,
  `Cookie` and others with a name that `std.log` would redact.
- **`allow_private: true`** is for tests, and for services inside your network. Never use it with a URL that comes from
  outside.
- **It cannot know whom others trust.** A public service that lets your server in because of its address can be reached.
- `fetch` only gets. A webhook you send with `post` to an address a user gave has no such check.

## std.path: paths as text

`base`, `dir`, `stem` and `ext` take a path apart, `clean` removes `.` and `x/..`, `join_path` puts
two together (an absolute second part is joined under the first, never instead of it), `relative`
gives the way from one to another and `glob_match` matches `*`, `?` and `**`. None of them touches the
file system, so they need no effect.

## std.fs and std.process

`std.fs` lists directories and looks at paths (`file.read`), appends, writes atomically, copies and
creates directories (`file.write`), and deletes, deletes trees, renames and replaces (`file.delete`);
`std.process` runs other programs to their end with no shell (`process`). Both are described in
[Files and processes](files-and-processes.md).

## std.bytes: binary data

`bytes` is the type for data that is not text: images, archives, hashes, binary protocols. It has no
literal; make values with `std.bytes`, or read them (`std.fs.read_bytes`, `std.bytes.read_stdin`,
`std.process.run_bytes`, `std.http.get_bytes`). `len`, `b[i]` (an `int` from 0 to 255), `slice`, `+`,
`==` and `<` work on it; `bytes` and `str` never mix without a conversion.

```vo
import std.bytes;

fn main() uses console {
    let b = bytes.from_text("hé") + bytes.from_ints([0, 255]);
    print(str(len(b)) + " " + str(b[0]) + " " + bytes.to_hex(b) + " " + bytes.to_base64(b));
    match bytes.to_text(b) {
        case ok(s) {
            print(s);
        }
        case err(e) {
            print(e);
        }
    }
}
```

```output
5 104 68c3a900ff aMOpAP8=
not UTF-8 at byte 4
```

- **Text is always text.** Every `str` is valid UTF-8, because text read from files, standard input,
  arguments, the environment, other programs and HTTP is checked when it is read. `read_file` of a file
  that is not UTF-8 returns `err("not UTF-8 at byte N (std.fs.read_bytes reads any bytes)")`;
  `read_all` and `args`, which return no `result`, stop with [R0007](../errors/R0007.md). Read such data as `bytes`.
- **Hex and base64**: `to_hex`/`from_hex` and `to_base64`/`from_base64` (RFC 4648, padded); decoding
  returns an `err` naming the first invalid position.
- **gzip**: `from_gzip(b, max_bytes)` reads gzip data (one or more members) back into the bytes it
  holds, at most `max_bytes` of them. The maximum is required because data from another system can be a
  compression bomb, a few kilobytes that expand to gigabytes; the read stops at the maximum with
  `err("invalid gzip: more than N bytes")`. Damaged or cut-short data is `err("invalid gzip: ...")`
  too. A base64 field holding gzip-compressed JSON is
  `json.parse_json(try bytes.to_text(try bytes.from_gzip(try bytes.from_base64(field), 1048576)))`.
  `to_gzip(b)` compresses. It takes no level or name, and the same bytes always give the same result.
- **Every bytes function has a text twin**: `read_bytes`, `write_bytes`, `append_bytes` (`std.fs`),
  `run_bytes`, `run_with_bytes` (`std.process`), `get_bytes`, `post_bytes`, `serve_bytes` (`std.http`),
  with the same effects and scopes.
- **Base32** (`to_base32`, `from_base32`) is how authenticator apps take a two-factor secret: upper case,
  without padding; reading accepts either case and padding.
- **Binary numbers**: `from_uint_be(n, width)` writes n as 1 to 8 bytes, most significant first, as
  protocols and file formats write lengths and ports; `to_uint_be(b, at, width)` reads one back from
  index `at`. A frame's 4-byte length is `bytes.to_uint_be(head, 0, 4)`.
  `from_uint_le` and `to_uint_le` are the same with the least significant byte first, as many file formats have them.
  `float_to_bits(x, 8)` is the number whose bits are those of the float x, or of x as a 4-byte float with width 4, and
  `float_from_bits(n, width)` goes back: a little-endian double is
  `bytes.float_from_bits(bytes.to_uint_le(b, at, 8), 8)`.
- **Text from outside**: `to_text_lossy` reads bytes that may be cut short or not UTF-8, with U+FFFD for
  each bad sequence; `from_latin1` reads Latin-1 (an older bank export); `without_bom` drops a leading
  byte order mark.

### What was printed

What `print`, `write` and `write_stdout` give is collected and written in larger pieces. It is out before the program waits
(`sleep`, `read_line`, the network, a worker), before it sends anything over the network or starts another program, and when it ends.

A write can fail, for example on a full disk. The program then ends with status 74 and [T0009](../errors/T0009.md) instead
of 0. A program that notes elsewhere that its output is done, such as in a file or a database, asks first:

```vo
import std.bytes;

fn main() -> result[void] uses console, file.write("state/") {
    print("row 1");
    try bytes.flush_stdout();
    return write_file("state/done", "1");
}
```

`flush_stdout` writes what was printed so far. It gives an `err` when something printed since the last call could not be written.

## std.crypto: hashes and secrets

`sha256` and `hmac_sha256` hash `bytes` to 32 bytes, `same_bytes` compares two values without showing
where they differ, `random_bytes` draws secrets from the operating system, and `hash_password` with
`verify_password` store passwords. Text goes in through `std.bytes.from_text`, results come out through
`to_hex`, `to_base64` or `to_base64url` (JWTs, URL-safe ids). `uuid4()` makes a random UUID (`entropy`,
as `random_bytes`).

A webhook is checked by computing the signature again and comparing in constant time:

```vo
import std.bytes;
import std.crypto;

fn signed_by(secret: str, body: bytes, signature: bytes) -> bool {
    return crypto.same_bytes(crypto.hmac_sha256(bytes.from_text(secret), body), signature);
}

fn main() uses console {
    let body = bytes.from_text(`{"event":"paid"}`);
    let signature = crypto.hmac_sha256(bytes.from_text("whsec_1"), body);
    print(bytes.to_hex(crypto.sha256(bytes.from_text("abc"))));
    print(str(signed_by("whsec_1", body, signature)) + " " + str(signed_by("whsec_2", body, signature)));
}
```

```output
ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad
true false
```

Secrets need their own effect, `entropy`, so `vo.effects` shows which functions draw them, and a
function that only declares `random` cannot. `random_int` follows the seed and is for simulations and
shuffles; a session token, an API key or a reset code is `random_bytes`:

```vo
import std.bytes;
import std.crypto;

fn main() uses console, entropy {
    let token = bytes.to_hex(crypto.random_bytes(16));
    print(str(len(token)));
    let stored = crypto.hash_password("correct horse");
    print(slice(stored, 0, 21));
    print(str(crypto.verify_password("correct horse", stored)) + " " + str(crypto.verify_password("wrong", stored)));
}
```

```output
32
pbkdf2-sha256$600000$
true false
```

- No option makes `random_bytes` predictable under `vo run` or in a built executable. In `vo test` the
  bytes are the same on every run, so tests stay reproducible. A recording holds the bytes that were
  drawn, so keep recordings as private as the secrets.
- `hash_password` returns one line to store: the method (PBKDF2-HMAC-SHA256), its cost, a fresh salt and
  the key, so two hashes of one password differ and old hashes still verify if the cost is raised
  later. It takes about a third of a second on purpose. `verify_password` answers `false` for anything
  that is not such a line.

`sha1` and `hmac_sha1` exist for the formats that require SHA-1: two-factor codes from authenticator apps
(TOTP), older webhook signatures and OAuth 1.0a. Collisions can be found for SHA-1, so anything new uses
`sha256` and `hmac_sha256`.

When the readers of a message must not be able to sign one themselves, as with updates a program
publishes to many peers, sign with Ed25519 (RFC 8032) instead of an HMAC. `ed25519_keypair()` (needs
`entropy`) gives a `KeyPair`: the signer keeps `secret`, a 32-byte seed, and hands out `public`.
`ed25519_sign` gives a 64-byte signature, the same every time for one message, and `ed25519_verify`
answers `false`, never an error, for a malformed key or signature or a changed message.
`ed25519_public(secret)` gives the public key again from a stored secret.

```vo
import std.bytes;
import std.crypto;

fn main() uses console, entropy {
    let pair = crypto.ed25519_keypair();
    let index = bytes.from_text(`{"version":7}`);
    let sig = crypto.ed25519_sign(pair.secret, index);
    print(str(len(pair.public)) + " " + str(len(sig)));
    print(str(crypto.ed25519_verify(pair.public, index, sig)));
    print(str(crypto.ed25519_verify(pair.public, bytes.from_text(`{"version":8}`), sig)));
}
```

```output
32 64
true
false
```

### Keeping a secret in a database

A password is hashed, because nobody needs it back. A secret the program must use again, such as a key for
another service or a two-factor secret, is sealed: `seal(key, data, context)` encrypts it, and
`unseal(key, sealed, context)` gives it back.

```vo
import std.bytes;
import std.crypto;

fn unseal_with(tried: list[bytes], sealed: bytes, context: str) -> result[bytes] {
    for key in tried {
        match crypto.unseal(key, sealed, context) {
            case ok(plain) {
                return ok(plain);
            }
            case err(_) {
            }
        }
    }
    return err("cannot unseal");
}

fn main() uses console, entropy {
    let old = crypto.random_bytes(32);
    let sealed = crypto.seal(old, bytes.from_text("JBSWY3DPEHPK3PXP"), "users/42/totp");
    print(str(len(sealed)));
    print(str(crypto.unseal(old, sealed, "users/42/totp") == ok(bytes.from_text("JBSWY3DPEHPK3PXP"))));
    print(str(crypto.unseal(old, sealed, "users/43/totp") == err("cannot unseal")));
    # the key was changed: new values use the new one, and old ones still open
    let new_key = crypto.random_bytes(32);
    print(str(unseal_with([new_key, old], sealed, "users/42/totp") == ok(bytes.from_text("JBSWY3DPEHPK3PXP"))));
}
```

```output
57
true
true
true
```

- **The key** is 32 random bytes. Make it once with `random_bytes(32)` and keep it outside the database, for
  example in an environment variable as hex. A password is not a key.
- **The context** says what the value belongs to. A sealed value copied to another user's row then does not
  open. It is not secret and is not in the result.
- **There is one error**, `err("cannot unseal")`, for a wrong key, a wrong context and changed data alike.
- **To change the key**, try the new one first and then the old, as above, and seal each value again when it is used.
- **What it does not hide**: how long the data is, and that a value was replaced by an older one sealed for
  the same context.
- **The form**, for other programs: the byte 1, a 24-byte nonce, the 16-byte tag, then the encrypted data.
  It is XChaCha20-Poly1305 with the context's UTF-8 text as additional data.

`sha256_hex(s)` is the hex digest of a text, `random_token(32)` makes a session or reset token (it needs
`entropy`), and `same_text` compares two secrets in a time that does not show where they differ.
`std.security`'s `sign_webhook` and `check_webhook` sign and check webhook deliveries: an HMAC-SHA256
of the timestamp and the body, so a delivery replayed later fails as `stale`.

Details: [std.crypto](../std/crypto.md).

## std.tcp: connections

`std.tcp` gives a program the connection itself, for protocols that are not HTTP: a database, a cache,
mail, a queue. `connect` opens one, `write_all` writes `bytes`, and three reads take them back: `read` (what
has arrived, up to a size), `read_exact` (exactly so many) and `read_until` (through a delimiter, such
as a line end). `connect_tls` does the same over TLS, verified exactly as an `https://` URL is, `connect_pinned` trusts
one certificate by its fingerprint instead, and
`start_tls` upgrades an open connection, as SMTP and PostgreSQL ask for. `listen` and `accept` are the
server side.

A client for three Redis commands:

```vo
import std.bytes;
import std.tcp;

const redis = "127.0.0.1:6379";
const crlf = "\r\n";

fn other(message: str) -> tcp.TcpError {
    return tcp.TcpError.other(message);
}

# Sends one command as an array of bulk strings and returns the reply's text.
fn command[E: effects](c: tcp.Conn[E], words: list[str]) -> result[str, tcp.TcpError] uses E {
    var request = "*" + str(len(words)) + crlf;
    for w in words {
        set request = request + "$" + str(len(w)) + crlf + w + crlf;
    }
    try tcp.write_all(c, bytes.from_text(request), 1000);
    let head = trim(try map_err(bytes.to_text(try tcp.read_until(c, bytes.from_text(crlf), 1000)), other));
    if slice(head, 0, 1) != "$" {
        return ok(slice(head, 1, len(head)));
    }
    let size = try map_err(parse_int(slice(head, 1, len(head))), other);
    if size < 0 {
        return ok("(nil)");
    }
    return ok(trim(try map_err(bytes.to_text(try tcp.read_exact(c, size + 2, 1000)), other)));
}

fn session() -> result[void, tcp.TcpError] uses console, net(redis) {
    let c = try tcp.connect("127.0.0.1", 6379, 1000);
    print(try command(c, ["PING"]));
    print(try command(c, ["SET", "drink", "tea"]));
    print(try command(c, ["GET", "drink"]));
    tcp.close_conn(c);
    return ok();
}

fn main() uses console, net(redis) {
    match session() {
        case ok() {
        }
        case err(e) {
            print(tcp.tcp_error_text(e));
        }
    }
}
```

- **Scopes.** Connecting needs `net`, and a `net` scope names a host, or one port of it:
  `net("db.internal")` allows every port, `net("db.internal:5432")` only that one. A bare host covers
  its ports, not the other way round, in `vo check`, in `vo.effects` and at run time (R0010, before
  anything is sent). `std.http` obeys the same scopes with the URL's port. Listening needs `serve` with
  the address, written as for `std.http.serve`; port `0` (`serve("0")`) asks the system for a free
  port, which the listener's `port` field then holds.
- **A connection carries its effect.** `connect` returns a `Conn[uses net]` and `accept` a
  `Conn[uses serve]`; a function that takes any connection is generic, `fn ask[E: effects](c: Conn[E])
  uses E`, like `command` above. A `Conn[uses net]` and a `Conn[uses serve]` both fit a `Conn[uses net,
  serve]`, so one list can hold dialed and accepted connections.
- **Every wait has a time limit**, in milliseconds (0 to 600000; 0 is the longest, 600000), given at the
  call. After a read that timed out the connection is still usable and no byte is lost; after a
  `write_all` that timed out, close it.
- **Waiting on several.** `wait(conns, listeners, timeout_ms)` sleeps until a connection has something to
  read or a listener has a connection waiting, and returns their indexes as a `Ready`
  (`ready.conns`, `ready.listeners`). Both lists are empty when the limit passed or the program is stopping.
  A program with many connections waits in one place this way, using no CPU while they are idle. Reading
  each connection in turn with a short limit would cost that limit per connection on every round. Ready
  means bytes came, not that a whole frame did. Read frames with a short limit: `read_exact` keeps a
  partial frame, which is not ready again until more bytes arrive. Put the wait last in the loop, after
  the timed work, so a program with nothing connected still does that work on time:

  ```vo
  while not http.stopping() {
      try heartbeat_if_due(state);
      let ready = try tcp.wait(conns, [l], 100);
      for i in ready.conns {
          match tcp.read_exact(conns[i], 4, 1) {
              case ok(header) {
                  try handle(state, conns[i], header);
              }
              case err(_) {
              }
          }
      }
  }
  ```
- **A reader that is slow.** `write_all` waits until the connection has taken everything, and a server with one loop then waits for
  its slowest client. `write_some(c, data, timeout_ms)` sends what fits now and returns how many bytes that was, `0` when nothing fit
  within the limit. Keep the rest, and wait with `wait_any(reading, writing, listeners, timeout_ms)`, which also wakes when a connection in
  `writing` takes bytes again. Put a connection there only while something is left to send to it, since most take bytes at once.

  ```vo
  fn send_waiting(c: tcp.Conn[uses serve], waiting: bytes) -> result[bytes, tcp.TcpError] uses serve {
      let sent = try tcp.write_some(c, waiting, 1);
      return ok(slice(waiting, sent, len(waiting)));
  }
  ```
- **Peers with their own certificates.** Between instances of one program, such as the peers of a
  file-sharing swarm, no certificate authority vouches for anyone. Each peer serves TLS with a self-signed
  certificate, and another dials it with `connect_pinned(host, port, pin, timeout_ms)`, where `pin` is
  the SHA-256 of that certificate. The handshake succeeds only for that certificate, which must be
  self-signed with the CA bit and current, and its key; the trust store and the host name aren't
  consulted. `fingerprint(pem)` gives a certificate's
  pin, so a peer publishes its own (through a tracker, an invitation, a signed index), and whoever
  hands it out vouches for the peer. A peer makes its certificate once with `self_signed(name)` (needs
  `entropy`): an `Identity` with the certificate and key as PEM texts and the pin. It stores the key with
  `fs.write_private`, readable by its owner only, and keeps both files, because a new certificate is a new
  identity. It serves them with `listen(try http.tls(address, "cert.pem", "key.pem"))`. Only the dialing
  side checks the other: a peer that accepts a
  connection learns who dialed from what it says over the encrypted connection, for example a
  message signed with `crypto.ed25519_sign`. `connect_pinned` returns once the connection is made and
  the TLS hello is sent, and the rest of the handshake happens in the connection's first reads and
  writes. So two peers whose loops dial each other at the same moment don't wait on each other. A write
  before the handshake is done keeps up to 64 KiB to send when it is. A wrong pin or a failed handshake
  is `tls(...)` on the first read or write, and the connection is then closed.

  ```vo
  import std.bytes;
  import std.tcp;

  fn hello(host: str, port: int, pin: str) -> result[str, tcp.TcpError] uses net {
      let c = try tcp.connect_pinned(host, port, pin, 5000);
      try tcp.write_all(c, bytes.from_text("hello\n"), 5000);
      let line = try tcp.read_until(c, bytes.from_text("\n"), 5000);
      tcp.close_conn(c);
      return ok(trim(bytes.to_text_lossy(line)));
  }
  ```
- **Peers through a relay.** A peer behind carrier-grade NAT can't be dialed. Instead both peers dial a
  relay, each sends a plain line saying who it is or wants, and the relay copies bytes between the two
  connections. TLS then runs end to end, so the relay sees only ciphertext:
  - the peer that would have listened calls `serve_tls(c, tls)`, where `tls` is what `http.tls` returned
    (load it once; its address isn't used). It is the server side of the handshake, which happens in the
    connection's first reads and writes, as on an accepted TLS connection.
  - the dialing peer calls `start_tls_pinned(c, pin, timeout_ms)`: `start_tls` with `connect_pinned`'s check,
    returning once the TLS hello is sent.

  Both are refused, as `start_tls` is, when bytes the relay sent are still waiting unread.
- **Errors are a variant**, `TcpError`: `refused`, `timed_out`, `closed`, `not_found`, `unreachable`,
  `tls(reason)`, `in_use`, `too_large`, `too_many`, `invalid(what)` and `other(reason)`.
  `tcp_error_text` turns one into a sentence. Using a closed connection is `closed`, never a stopped program.
- **Limits.** One read returns at most 16 MiB (`too_large` when that much arrived without the
  delimiter; the bytes stay readable), and 256 connections and listeners can be open at once.
- **Recording.** `vo run --record` saves how each connection opened and everything it received;
  `vo replay` opens no connection and never waits. A TLS recording holds the decrypted bytes, so keep it as
  private as the conversation.
- **Tasks.** A listener or connection opened before `concurrent_map` is open in every task, so a test
  can listen on port `0` and run both ends as two tasks. Use each connection from one task at a time.
- **TLS servers.** `listen` takes an `http.tls(address, cert_file, key_file)` address, and every
  connection it accepts is TLS. `accept` returns as soon as a client connects, and the handshake happens
  in that connection's first reads and writes, within their limits. So a client that connects and sends
  nothing can't hold up a server that waits on many connections. A read before the handshake is done is
  `timed_out`, a write keeps up to 64 KiB to send when it is, and a failed handshake is `tls(...)` on that
  read or write.
- **Not there yet:** IPv6, client certificates, and a pool of workers per connection.

A server written with `listen` and `accept` runs until it is stopped, and can finish cleanly at SIGTERM
by looping `while not http.stopping()` ([A server without HTTP](operating.md#a-server-without-http)).

## std.udp: datagrams

`std.udp` sends and receives UDP datagrams over IPv4, enough to ask a home router to forward a port over
UPnP (SSDP discovery) or NAT-PMP. Every call needs `net`.

- **A socket.** `open_udp()` binds a socket on a port the system chooses (`UdpSocket.port`). `close_udp(s)` is
  harmless to repeat, and needs no effect.
- **Sending.** `send_datagram(s, host, port, data)` sends one datagram of at most 65,507 bytes to a name or an IPv4
  address, a multicast one too, such as SSDP's `239.255.255.250:1900`. Like a TCP connection, the
  destination must be one the grant's `net` scopes name: `net("239.255.255.250:1900", "192.168.1.1")`.
  UDP has no delivery, so `ok` only means the datagram left.
- **Receiving.** `receive_datagram(s, timeout_ms)` gives the next datagram, a `Datagram` with its `data` and `from`
  (`"a.b.c.d:port"`), or `timed_out`. A socket receives from any sender, so check `from` when it matters.
- **This machine's address.** `local_address(host, port)` is the address this machine uses on the way to
  `host`, as `"a.b.c.d"`: what a router is told is the internal client. Nothing is sent.
- **Recording.** `vo run --record` saves each outcome, and `vo replay` sends nothing and never waits.
- **Not there yet:** binding a chosen port, broadcast, receiving multicast, and IPv6.

```vo
import std.bytes;
import std.udp;

# The first answer to an SSDP search for internet gateways, within 2 s.
fn find_gateway() -> result[str, udp.UdpError] uses net("239.255.255.250:1900") {
    let s = try udp.open_udp();
    let search = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\n"
        + "MX: 2\r\nST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n";
    try udp.send_datagram(s, "239.255.255.250", 1900, bytes.from_text(search));
    let answer = try udp.receive_datagram(s, 2000);
    udp.close_udp(s);
    return ok(answer.from + " " + bytes.to_text_lossy(answer.data));
}
```

## std.bits: the bits of an int

Checksums, hashes, binary formats and flag sets work on the bits of an integer. vo has no operators
for that. The functions of `std.bits` do it, on the 64-bit two's complement form of an `int`.

| Functions | Result |
|---|---|
| `bit_and(a, b)`, `bit_or(a, b)`, `bit_xor(a, b)`, `bit_not(a)` | bit by bit |
| `shift_left(a, n)` | zeros enter at the bottom; never an overflow error |
| `shift_right(a, n)` | the sign bit is repeated: a negative number stays negative |
| `shift_right_logical(a, n)` | zeros enter at the top |
| `rotate_left(a, n)`, `rotate_right(a, n)` | bits leaving one end enter at the other |
| `wrapping_add`, `wrapping_sub`, `wrapping_mul` | the low 64 bits, where `+`, `-` and `*` stop with R0001 |
| `parse_hex(s)`, `parse_binary(s)` | a `result[int]` from digits alone: no sign, no prefix |

A count `n` outside 0 to 63 is [R0007](../errors/R0007.md); nothing else fails, and every function is
pure. Constants are written in the base they are thought in: `0xFF`, `0b1010`. A hash that relies on
arithmetic wrapping around, here 64-bit FNV-1a:

```vo
import std.bits;
import std.bytes;

fn fnv1a(data: bytes) -> int {
    var h = 0xCBF29CE484222325;
    for i in 0..len(data) {
        set h = bits.wrapping_mul(bits.bit_xor(h, data[i]), 0x100000001B3);
    }
    return h;
}

fn main() uses console {
    print(format("{:x}", bits.shift_right_logical(fnv1a(bytes.from_text("hello")), 32)));
    print(str(bits.bit_and(0b1100, 0b1010)));
}
```

```output
a430d846
8
```

A set of flags in one `int`:

```vo
import std.bits;

const can_read = 0b001;
const can_write = 0b010;
const can_delete = 0b100;

fn main() uses console {
    var rights = bits.bit_or(can_read, can_write);
    print(str(bits.bit_and(rights, can_write) != 0) + " " + str(bits.bit_and(rights, can_delete) != 0));
    set rights = bits.bit_and(rights, bits.bit_not(can_write));
    print(format("{:b}", rights));
}
```

```output
true false
1
```

For a 32-bit algorithm, keep values in 0 to 4294967295 by masking after each step:
`bit_and(a + b, 0xFFFFFFFF)`. Details: [std.bits](../std/bits.md).

## std.decimal: exact amounts

A `float` cannot hold 0.10, so money and other quantities with decimal places are `Decimal` values, each a
whole number of units and a number of places (0 to 18). 12.50 is 1250 units at 2 places. Nothing is
rounded unless you say how, and a result that does not fit stops the program with
[R0001](../errors/R0001.md), as `int` arithmetic does.

| Functions | Result |
|---|---|
| `parse_decimal(s)` | a `result[Decimal]` from `"12.50"`; the places written are kept |
| `decimal(units, places)`, `from_int(n)` | a decimal from numbers |
| `decimal_text(d)`, `grouped_text(d)` | `"1290.50"`, `"1,290.50"` |
| `add(a, b)`, `sub(a, b)`, `total(list)` | exact, with the larger number of places |
| `mul(a, b)` | exact; the places add up |
| `div(a, b, places, mode)`, `round_to(d, places, mode)` | rounded to `places` by a `Rounding` |
| `compare(a, b)`, `equal(a, b)`, `is_zero(d)`, `is_negative(d)` | by value: 1.5 equals 1.50 |
| `normalize(d)` | the same value with the fewest places |
| `to_int(d)`, `to_float(d)` | a `result[int]` when whole; the nearest float |
| `split_evenly(d, n)`, `allocate(d, ratios)` | parts that sum to `d` exactly (the left-over units by largest remainder) |
| `negate(d)`, `absolute(d)` | the sign |

There is no default rounding. `div` and `round_to` take a `Rounding` (`half_even`, `half_up`, `down`,
`up`, `floor`, `ceiling`), so the rule is in the source where a reviewer reads it. An invoice line with
25% VAT, and the total split three ways without losing a cent:

```vo
import std.decimal;

fn main() -> result[void] uses console {
    let net = try decimal.parse_decimal("1999.90");
    let vat = decimal.round_to(decimal.mul(net, try decimal.parse_decimal("0.25")), 2, decimal.Rounding.half_even);
    let gross = decimal.add(net, vat);
    print(decimal.decimal_text(vat) + " " + decimal.grouped_text(gross));
    for part in try decimal.split_evenly(gross, 3) {
        print(decimal.decimal_text(part));
    }
    return ok();
}
```

```output
499.98 2,499.88
833.30
833.29
833.29
```

The places are part of a decimal, so 1.50 prints as `1.50`, and `==`, which compares records field by
field, tells 1.5 from 1.50. Compare values with `equal` or `compare`, and `normalize` a decimal before
using it as a map key:

```vo
import std.decimal;

fn main() uses console {
    let a = decimal.decimal(15, 1);
    let b = decimal.decimal(150, 2);
    print(str(a == b) + " " + str(decimal.equal(a, b)) + " " + str(decimal.normalize(a) == decimal.normalize(b)));
}
```

```output
false true true
```

In JSON, a database or a file, store a decimal as its text (`decimal_text(d)`, read back with
`parse_decimal`), not as a JSON number or a float, because the text keeps every digit and the places.
When all amounts have the same places, an integer column of units works too (`decimal(cents, 2)`).
Details: [std.decimal](../std/decimal.md).

## std.lists: small operations on lists

The loops everybody writes, once: `has_item(xs, x)` and `index_of(xs, x)` (-1 when absent),
`reversed(xs)` (a new list), `sort_by_desc(xs, key)` (in place, largest key first; equal keys keep
their order), `count(xs, f)` (how many `f` is true for), `filled(n, value)` (a list of `n` times `value`),
`flatten(xss)` (a list of lists as one list), `min_by(xs, key)` and `max_by(xs, key)` (the first element with the smallest or largest
key; an error for an empty list), `sum(xs)` for a list of `int`, and `group_by(xs, key)`, a map from
each key to the list of its elements.

```vo
import std.lists;

fn main() uses console {
    let words = split("pear fig kiwi apple fig plum", " ");
    print(format("{} {}", lists.has_item(words, "kiwi"), lists.sum(map(words, fn(w) => len(w)))));
    for size, group in lists.group_by(words, fn(w) => len(w)) {
        print(format("{} letters: {}", size, join(group, " ")));
    }
    lists.sort_by_desc(words, fn(w) => len(w));
    for i, w in words {
        print(format("{}. {}", i + 1, w));
    }
    match lists.max_by(words, fn(w) => w) {
        case ok(w) {
            print("last in the alphabet: " + w);
        }
        case err(e) {
            print(e);
        }
    }
}
```

```output
true 23
4 letters: pear kiwi plum
3 letters: fig fig
5 letters: apple
1. apple
2. pear
3. kiwi
4. plum
5. fig
6. fig
last in the alphabet: plum
```

The builtin `sort_by` sorts from smallest to largest; negating a number key reverses it, but a text
key cannot be negated, which is what `sort_by_desc` is for.

`top_k_by(xs, k, key)` keeps the k largest, `unique_by(xs, key)` the first of each key, `partition(xs, f)`
splits a list in two and `chunks(xs, n)` makes batches, for example of ids for a bulk request.

## std.workers: processes beside the program

`start_worker` runs a function in a process of its own and returns at once; the program and the
worker exchange typed messages with `tell`, `receive`, `next_message` and `emit`. `with_deadline`
gives one call a time limit. The chapter [Workers](workers.md) shows them.

`retry(options, worth_retrying, f)` calls a function that can fail for a while (a request to another
service, a busy database) again after waits that double up to a cap, each a random part of it so that
clients failing together do not retry together, until it succeeds, an error is not worth retrying, the
attempts run out or the time budget would pass. Retry only what is safe to repeat. `supervise` restarts
a worker loop that ended with an error, waiting longer each time.

## std.log and std.metrics: operating a service

`std.log` writes JSON log records (`log_info(message, [field(name, value)])`), redacting names that look
like secrets; `std.metrics` keeps counters, gauges and histograms for a `/metrics` route. Both need the
`log` effect. The chapter [Operating a service](operating.md) shows them with `std.web`'s request steps.

## std.math

Square roots, powers, logarithms, trigonometry, `pi()`, and `floor`, `ceil` and `round` to `int`.
Import each function like any other library item:

```vo
import std.math;

fn main() uses console {
    print(str(math.sqrt(2.0)) + " " + str(math.round(-2.5)));
}
```

```output
1.4142135623730951 -3
```

- **Correctly rounded**: every float result is the double nearest to the exact value, so a program prints
  the same digits on x86-64, ARM64 and RISC-V. The functions come from CORE-MATH, a library of proved
  correctly rounded functions, built into `vo`.
- **Out of domain stops the program**: `sqrt` of a negative number, `log` of zero or less, `asin` or
  `acos` outside -1 to 1, `sin`, `cos` or `tan` of an infinity, and `pow` of a negative number to a
  fraction are runtime error R0007 at the call, never a silent `nan`. Check the value first when it can
  be out of range. A `nan` argument (from `0.0 / 0.0`) passes through as `nan`.
- **Overflow is not an error**: `exp(1000.0)` is `inf` and `exp(-1000.0)` is `0.0`, as with `*` and `/`.
- **Rounding to int**: `round` takes halves away from zero (`round(2.5)` is 3, `round(-2.5)` is -3).
  `floor`, `ceil` and `round` stop with R0007 for `nan`, an infinity, or a result outside the `int`
  range, like `int(f)`.
- Angles are in radians; `atan2(y, x)` takes `y` first, as in C.
- **Floor division**: `/` and `%` round toward 0; `floor_div` and `floor_mod` round toward minus
  infinity, for calendar and ring arithmetic: `floor_mod(-1, 7)` is 6.

`vo doc std.math` lists every function with its domain and an example.

## std.collections

The builtin collections `ordered_map`, `ordered_set`, `priority_queue` and `deque` support `len`, `has`,
`push`, `pop`, indexing and `for` directly. This module has the rest (a lookup that may find nothing gives an `Option`): the first and last keys, the
neighbors of a key (`key_at_or_below`, `key_after`, ...), ranges (`keys_between`, `between`), set algebra
(`union`, `intersection`, `difference`), the front of a deque (`push_front`, `pop_front`, `front`),
`peek` for a queue, copies, and constructors with your own order (`ordered_map_by(cmp)` and the like).

```vo
import std.collections;
import std.option;

fn names(s: ordered_set[str]) -> str {
    let out = new list[str];
    for x in s {
        push(out, x);
    }
    return join(out, " ");
}

fn main() -> result[void] uses console {
    # Who is on call: each shift starts at a minute of the day.
    let shifts = new ordered_map[int, str];
    set shifts[0] = "ana";
    set shifts[480] = "bo";
    set shifts[960] = "cy";
    let start = option.or_else(collections.key_at_or_below(shifts, 615), 0);
    print("at 10:15: " + shifts[start]);
    let week1 = new ordered_set[str];
    let week2 = new ordered_set[str];
    for name in ["cy", "ana", "bo"] {
        push(week1, name);
    }
    for name in ["di", "ana"] {
        push(week2, name);
    }
    print("either week: " + names(collections.union(week1, week2)));
    print("first week only: " + names(collections.difference(week1, week2)));
    return ok();
}
```

```output
at 10:15: bo
either week: ana bo cy di
first week only: bo cy
```

The neighbor functions return an `Option` because there may be no such key. Details:
[std.collections](../std/collections.md) and the [collections](collections.md) chapter; the
[help-desk example](../examples/helpdesk.md) uses all four collections.

Intervals are half-open ranges of ints, `[start, end)`, for bookings, opening hours and availability
as ms: `overlaps`, `in_interval`, `merge_intervals` (overlapping and touching ones become one) and
`subtract_intervals` (what is left of the free time once the bookings are taken out).

## std.matrix: embeddings, products and fits

A `Matrix` holds its values row by row in `data`, so the element at row i, column j is
`m.data[i * m.cols + j]`; a vector is a `list[float]`. The loops run in C, and every sum is added in
index order from 0.0, so the results are the same to the bit on every machine. The common service use
is ranking stored embeddings, which an embedding API returned, against the embedding of a query:

```vo
import std.matrix;

fn main() uses console {
    let docs = value_or(matrix.from_rows([[0.9, 0.1, 0.0], [0.0, 1.0, 0.0], [0.7, 0.7, 0.1]]), matrix.zeros(0, 0));
    for n in matrix.nearest(docs, [1.0, 0.2, 0.0], 2) {
        print("document " + str(n.row) + ": " + format("{:.3f}", n.score));
    }
}
```

```output
document 0: 0.996
document 2: 0.828
```

`from_rows` checks rows that come from outside (an `err` for rows of different lengths); after that, a
shape that does not fit is a mistake in the program and stops it at the call (R0012). `matmul`,
`mat_vec`, `transpose`, `dot` and `norm` are the products; `solve` solves a square system and
`least_squares` fits a line or a small model, both returning an `err` for a singular or rank-deficient
system, or for NaN in the input. Details: [std.matrix](../std/matrix.md).

## std.csv: spreadsheet exports

`parse_csv(s, sep)` reads RFC 4180 text with `","` or `";"` between fields: quoted fields may hold the
separator, line breaks and doubled quotes. `write_csv(rows, sep)` writes rows that `parse_csv` reads
back, quoting only the fields that need it and ending each record with CRLF, as spreadsheets expect.

```vo
import std.csv;

fn main() uses console {
    match csv.parse_csv("date;text;amount\n2026-01-05;\"Coffee; large\";-45,00\n", ";") {
        case ok(rows) {
            for row in rows {
                print(row[1] + " | " + row[2]);
            }
        }
        case err(e) {
            print(e);
        }
    }
}
```

```output
text | amount
Coffee; large | -45,00
```

A cut-off quote is `err("invalid CSV: line N: an unclosed quote")`. Details: [std.csv](../std/csv.md).

## std.parquet: tables for data tools

Parquet is the file format of DuckDB, Spark, pandas and data warehouses: a table with typed columns, stored column
by column and compressed. This program writes one and reads it back:

```vo
import std.option;
import std.parquet;

record Trip {
    id: int;
    city: str;
    km: option.Option[float];
}

# The columns a reader needs: the others are not read.
record City {
    city: str;
}

fn columns() -> list[parquet.Column] {
    return [
        parquet.column("id", parquet.Kind.integer),
        parquet.column("city", parquet.Kind.text),
        parquet.optional_column("km", parquet.Kind.number)
    ];
}

fn main() -> result[void] uses console, file.read, file.write, file.delete {
    let trips = [
        new Trip { id: 1, city: "Lund", km: option.Option.some(12.5) },
        new Trip { id: 2, city: "Malmö", km: option.Option.none }
    ];
    try parquet.write_rows("trips.parquet", columns(), trips);

    let t = try parquet.open_table("trips.parquet", 50000000);
    print(str(t.rows) + " rows");
    print(parquet.record_text(t.columns, "Trip"));
    let visit: fn(City) -> result[bool] uses console = fn(c) {
        print(c.city);
        return ok(true);
    };
    try parquet.each_row(t, visit);
    return ok();
}
```

```output
2 rows
record Trip {
    id: int;
    city: str;
    km: option.Option[float];
}

Lund
Malmö
```

**Reading.** `open_table(path, max_bytes)` reads the description at the end of the file, and `open_table_bytes` does the
same for an upload already in memory. `max_bytes` is the most memory that reading may use at one time. It has no
default, because a small file from outside can expand to gigabytes. `each_row` calls your function with one record at
a time and holds one group of rows, not the file. A missing column, or one of another type, is an `err` before the first
row, and the function stops the reading with `ok(false)`. For a file you know nothing about, `t.columns` says what each
column holds, `record_text` writes the record to paste into the program, and `read_column` gives all values of one column.

**Writing.** `write_rows` takes a list. For more rows than that, `create` starts a file, `add_row` adds to it and `finish`
completes it: `let w: parquet.Writer[Trip] = try parquet.create("trips.parquet", columns());`. The rows go to
`trips.parquet.part`, which `finish` moves into place, so a program that stops halfway leaves no file that looks whole. The
same rows always give the same bytes.

| Kind of column | Field |
| --- | --- |
| `integer` | `int` |
| `number` | `float` |
| `text`, `uuid` | `str` |
| `boolean` | `bool` |
| `binary` | `bytes` |
| `decimal` | `decimal.Decimal` |
| `date` | `int`: days since 1970-01-01 |
| `time`, `timestamp` | `int`, in the column's unit: since midnight, or since 1970-01-01 |

A column with nulls takes an `option.Option` field. `parquet.as_ms(kind, n)` turns a date, time or timestamp into the
milliseconds that `std.time` works with.

Some files have what `std.parquet` does not handle. It says so in an `err`, or in the column's `problem`:

| Not supported | Instead |
| --- | --- |
| Lists, maps and structs in a column | The file's other columns are read |
| Zstandard, Brotli, LZ4 and LZO compression | Write the file with Snappy or gzip: `COPY t TO 'f.parquet' (FORMAT parquet, COMPRESSION snappy)` in DuckDB |
| Decimals of more than 18 digits, unsigned numbers and timestamps beyond an `int` | An `err` at the value: nothing is rounded or cut |
| Encrypted files and columns | A file's unencrypted columns are read when its footer is readable |
| Writing Snappy, times of day and UUIDs | gzip or no compression; a UUID as `text` |
| Files in several parts, and adding to a finished file | One `open_table` for each part; a new file |

Details: [std.parquet](../std/parquet.md).

## std.cli: the command line

A record describes a command's flags, as one describes a JSON body: `parse_args` reads
`--max-output 5` or `--max-output=5` into the field `max_output`, with the field's type, `@default` and
limits.

```vo
import std.cli;

record Build {
    @default(8)
    @range(1, 64)
    jobs: int;
    dry: bool;
    targets: list[str];
}

fn options() -> cli.Options[Build] {
    return new cli.Options[Build] {
        words: "targets",
        flags: [
            cli.flag("jobs", "j", "steps at a time"),
            cli.flag("dry", "n", "show the steps, run none"),
            cli.flag("targets", "", "what to build")
        ]
    };
}

fn run(argv: list[str]) uses console {
    match cli.parse_args(argv, options()) {
        case ok(b) {
            print(str(b.jobs) + " jobs, dry " + str(b.dry) + ": " + join(b.targets, " "));
        }
        case err(e) {
            print(e);
        }
    }
}

fn main() uses console {
    run(["app", "-j", "4", "--dry", "tests"]);
    run(["--jobs", "99", "--drry"]);
    print(cli.usage("make", options()));
}
```

```output
4 jobs, dry true: app tests
--jobs: at most 64; unknown flag --drry, did you mean --dry?
usage: make [FLAGS] [TARGETS...]

  -j, --jobs N  steps at a time (default 8)
  -n, --dry     show the steps, run none
  TARGETS       what to build
```

A program passes `args()`, and on an `err` prints the message to stderr and exits with a status of its
choice: `parse_args` neither prints nor exits.

- **What may be left out**: a field with `@default`, a `bool` (false), a list (empty) and an
  `option.Option` (`none`). Any other field is required.
- **A `bool` takes no value**; `--dry=false` turns one off whose default is true.
- **A list takes its flag once for each item**: `--define a --define b`. `@size(1, 9)` on it asks for at
  least one.
- **A value may begin with `-`**: the word after a flag that takes one is always its value.
- **After `--` everything is a word**, whatever it begins with. Words go to the list that `words` names;
  with `words: ""` one is an error.
- **`-j4` and `-kn` are not read**: write `-j 4` and `-k -n`.
- **`--help` is a field like any other**: declare `help: bool;` and print `usage` when it is true.

A field that no flag can give, such as a record or a map, and options that name a field the record lacks,
are mistakes in the program and stop it at the call ([R0012](../errors/R0012.md)).

A program with several commands reads the first word with `command`, then gives the rest to `parse_args`
with that command's own record, so a flag of another command is refused:

```vo
import std.cli;

record Serve {
    @default(8080)
    port: int;
}

fn run(argv: list[str]) -> result[str] {
    match try cli.command(argv, ["serve", "migrate"]) {
        case "serve" {
            let options = new cli.Options[Serve] { words: "", flags: [] };
            let s = try cli.parse_args(slice(argv, 1, len(argv)), options);
            return ok("serving on " + str(s.port));
        }
        else {
            let options = new cli.Options[cli.NoFlags] { words: "", flags: [] };
            let _ = try cli.parse_args(slice(argv, 1, len(argv)), options);
            return ok("migrated");
        }
    }
}

fn main() uses console {
    for argv in [["serve", "--port", "80"], ["migrte"], ["migrate", "--port", "80"]] {
        match run(argv) {
            case ok(s) {
                print(s);
            }
            case err(e) {
                print(e);
            }
        }
    }
}
```

```output
serving on 80
unknown command "migrte", did you mean migrate?
unknown flag --port
```

Everyone on the machine can see a program's command line while it runs, so take a password or a key from
the environment (`env`) instead. Details: [std.cli](../std/cli.md).

## std.regex

Regular expressions with the syntax agents know from Python and JavaScript: classes, `\d \w \s \b`,
greedy and lazy quantifiers, numbered and named groups `(?<name>...)`, alternation, and the flags
`(?i)`, `(?m)`, `(?s)`. Every pattern runs in time linear in the text, so a pattern a user types cannot
hang the program; lookaround and backreferences, which need backtracking, are not supported. A pattern
is a vo string, so its backslashes are doubled: the pattern `\d+` is written `"\\d+"`.

```vo
import std.regex;

fn main() uses console {
    let id = regex.regex(`^[A-Z]{3}-\d{4}$`);
    print(str(regex.is_match("ABC-1234", id)) + " " + str(regex.is_match("ABC-12", id)));
    let log = regex.regex(`(\d{4})-(\d{2})-(\d{2}) (?<level>ERROR|WARN)`);
    match regex.first_match("2026-11-19 ERROR disk full", log) {
        case some(m) {
            print(m.groups[1] + " " + m.named["level"] + " at byte " + str(m.start));
        }
        case none {
            print("no match");
        }
    }
    print(regex.replace_matches("due 19/11/2026", regex.regex(`(\d{2})/(\d{2})/(\d{4})`), "$3-$2-$1"));
}
```

```output
true false
2026 ERROR at byte 0
due 2026-11-19
```

`regex("...")` takes a string literal, and `vo check` checks the pattern. A group that is not closed, a
lookahead or Python's `(?P<name>...)` is reported at its place in the pattern, with a fix where there is
one. For a pattern built at run time, `parse_regex(s)` returns `err` instead. Every operation searches
anywhere in the text unless the pattern is anchored with `^` and `$`. Details: [std.regex](../std/regex.md).

## std.sqlite

SQLite databases, built into vo: a database file with `open` (`file.read` and `file.write`) or
`open_readonly` (`file.read`), or one in memory with `open_memory` (no effect, so `vo test` can use real
SQL with no setup). A statement is a literal, `sql("...")`, which `vo check` parses, reporting a
syntax error, a second statement or a missing `?` at its place. Values are always `?` parameters, given
as a list of `Value`, so a value can never become SQL. For SQL built at run time, `parse_sql(s)` returns
`err` instead.

```vo
import std.sqlite;

fn main() -> result[void] uses console {
    let db = sqlite.open_memory();
    let _ = try sqlite.exec(
        db,
        sqlite.sql("create table people(id integer primary key, name text not null, age integer)"),
        new list[sqlite.Value]
    );
    let added: int = try sqlite.transaction(db, fn() {
        let a = try sqlite.exec(db, sqlite.sql("insert into people(name, age) values (?, ?)"), [
            sqlite.Value.text("Ada"),
            sqlite.Value.integer(36)
        ]);
        let _ = try sqlite.exec(db, sqlite.sql("insert into people(name, age) values (?, ?)"), [
            sqlite.Value.text("Alan"),
            sqlite.Value.integer(41)
        ]);
        return ok(a.last_id);
    });
    print("first id " + str(added));
    for row in try sqlite.query(db, sqlite.sql("select name, age from people where age > ? order by name"), [
        sqlite.Value.integer(30)
    ]) {
        print(try sqlite.text_column(row, "name") + " " + str(try sqlite.int_column(row, "age")));
    }
    match sqlite.exec(db, sqlite.sql("insert into people(age) values (?)"), [sqlite.Value.integer(1)]) {
        case ok(_) {
            print("added");
        }
        case err(e) {
            print(e);
        }
    }
    return ok();
}
```

```output
first id 1
Ada 36
Alan 41
constraint: NOT NULL constraint failed: people.name
```

A database's type carries its effects. `open` gives a `Database[uses file.read, file.write]`, and a
function that queries one declares those effects, wherever the database came from (a parameter, a record
field, a list). `transaction(db, f)` commits when `f` returns `ok` and rolls back when it returns `err`; `atomically(db, f)` does
the same for an `f` that gives nothing back (`result[void]`).
SQL that reads the clock or randomness (`CURRENT_TIMESTAMP`, `random()`) is refused, so results are the
same on every run and platform; compute those values in vo and pass them. `vo run --record` records each
call's results, and `vo replay` answers from them without the file. Details: [std.sqlite](../std/sqlite.md).

### Schema migrations

A program keeps its schema as numbered SQL files in `migrations/SET/`, beside its entry file, and brings
a database up to date itself, so a deploy is starting the new program. A file is never edited once a
database has applied it; a change goes in a new file.

```vo
# file: main.vo
import std.migrations;
import std.sqlite;

fn main() -> result[void] uses console {
    let db = sqlite.open_memory();
    let store = migrations.named("store");
    print(join(try sqlite.migrate(db, store), ", "));
    print(str(len(try sqlite.migrate(db, store))));
    let _ = try sqlite.exec(db, sqlite.sql("insert into notes (body, tag) values ('hi', 'x')"), new list[sqlite.Value]);
    return ok();
}
```

```sql
-- file: migrations/store/0001_notes.sql
create table notes (id integer primary key, body text not null);
```

```sql
-- file: migrations/store/0002_tags.sql
alter table notes add column tag text;
create index notes_tag on notes (tag);
```

```output
0001_notes.sql, 0002_tags.sql
0
```

- **`migrate(db, set)`** applies each file the database lacks, in number order, each in a transaction of
  its own together with its row in the table `vo_migrations` (the set, number, name, SHA-256, and `run`
  or `taken_over`), and returns the names it applied. It holds the database's write lock while it works
  (waiting up to 60 s), so several processes starting at once apply each file once. A file that fails
  leaves nothing of itself and is reported as `failed: 0002_tags.sql line 2: ...`. A file edited
  after it was applied (`changed: ...`) or a row the program has no file for (`newer: ...`, a newer
  program migrated the database) applies nothing.
- **`vo check`** reports a repeated or missing number, a misnamed or empty file and a statement that
  begins or ends a transaction (E0126 to E0128), and applies a set that a `std.sqlite` call names to an
  empty database, so a typo or a column added twice is E0323 in the file. `migrations.named` takes a
  literal or a constant (E0129). `vo impact` lists migrations a change adds, edits or removes.
- **Tests** call the same `migrate` on `open_memory()`, so they run on the schema production has;
  `migrate_to(db, set, n)` stops after file `n`, to test a migration with data from before it.
- **`migration_status(db, set)`** names the files a database lacks, or gives the error `migrate` would,
  and changes nothing, for use in readiness checks and deploy scripts.
- **`take_over(db, set, n)`** notes files 1 to `n` as applied without running them, for a database whose
  tables exist already (made by `create table if not exists` or another tool); refused once the set has
  rows. Call it once, then `migrate` as usual.
- `vo build` carries the files in the executable; `vo run --record` records each file's statements, and
  a replay of a program whose files changed since stops with R0014.

## std.image: pictures from users

A service that lets its users send pictures must not store what they send, because the file may be far larger
than it looks, may not be a picture, and a phone's photo carries the place it was taken. `fit` reads
a JPEG or a PNG and writes the picture again as a new JPEG or PNG that fits a box, so what the service
stores holds nothing of the upload but its pixels:

```vo
import std.bytes;
import std.image;

fn main() -> result[void] uses console {
    let upload = try bytes.from_base64("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGPQsLkDAAHQAUFdWjC0AAAAAElFTkSuQmCC");
    let sent = try image.image_info(upload);
    print(format("{} {} by {}", sent.format, sent.width, sent.height));
    let avatar = try image.fit(upload, 512, 512, "jpeg");
    let kept = try image.image_info(avatar);
    print(format("{} {} by {}", kept.format, kept.width, kept.height));
    match image.fit(bytes.from_text("GIF89a"), 512, 512, "jpeg") {
        case ok(_) {
            print("a picture");
        }
        case err(why) {
            print(why);
        }
    }
    return ok();
}
```

```output
png 1 by 1
jpeg 1 by 1
unsupported_media: the bytes are a GIF image; send JPEG or PNG
```

- **`fit(b, max_w, max_h, output)`** scales the picture down, proportions kept, until it fits `max_w`
  by `max_h` (4000 by 3000 into 512 by 512 is 512 by 384), and never up. The result stands upright, because
  the orientation a camera stores beside the pixels is applied and then dropped, as are the position,
  the comment, the thumbnail and the color profile. `output` is `"jpeg"` (quality 85, transparent areas
  white) or `"png"` (transparency kept). A picture that already fits is encoded again all the same.
- **`image_info(b)`** reads only the header, for the format and the size as the picture is shown. Use it
  to refuse a picture by its size before doing any work, and to keep the size beside the stored bytes.
- **Errors** are `KIND: detail`: `unsupported_media` for anything but a JPEG or a PNG (the detail names
  a GIF, WebP, HEIC, AVIF, BMP, TIFF, PDF or SVG), `bad_image` for a cut-off or damaged file,
  `image_too_large`, and `invalid` for a wrong argument. `std.web` answers the first three with 415,
  422 and 422, so an operation passes them on with `try`.
- **Limits** are fixed and checked from the header, before a pixel is read: 16,384 pixels a side,
  25,000,000 pixels, and 256 MiB of working memory. A small file that declares an enormous picture is
  refused at once. The working memory (about 4.5 bytes a pixel for a photo, so 54 MB for 12 megapixels)
  is outside `--max-memory` and is given back after each call; count it per worker.
- **The same bytes everywhere**: equal arguments give byte-identical results on every platform, so a
  result can be compared or hashed in a test.
- Not read: WebP, AVIF, HEIC, GIF, and JPEGs with arithmetic coding or 12 bits. Colors are kept as
  they are and the profile is dropped, so a wide-gamut photo may look slightly less saturated.
  There is no cropping. For the pixels themselves, [`window.picture`](games.md#sprites) reads a picture as a canvas.

Receiving the file and serving the result are in [APIs](apis.md#files).

## std.window: games

A canvas of pixels with sprites, shapes, lines and text, and a window that shows it and gives keys and the mouse. Drawing needs no
effect; the window has its own, `window`. See [Games](games.md).

## What is not in the library

There is no serving over HTTPS (run a vo server behind a proxy for that), no threads, no long-running or interactive child
processes, no way to make a link, and no way to call code in another
language. A program that needs such a thing gets it from outside, for example by running a tool with
`std.process`, or by talking HTTP to a local service. Shared vo code that is not in the library comes in as a
[package](modules-and-packages.md#packages).
