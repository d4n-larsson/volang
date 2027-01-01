# Building APIs

`std.web` turns an HTTP API into a value: a table of routes, one function per operation, and a record
per operation for its input. Routing, 404 and 405, reading and checking the input, JSON answers and
error bodies come with it, so an operation holds only its own logic. It runs on
[`serve_workers`](concurrency.md) and is tested without a network.

## Routes and operations

An operation takes the application's context (here a shop's name, in a real API a database) and its
input, and returns a `Response` or an error:

```vo
import std.http;
import std.web;

record Shop {
    name: str;
}

record ItemId {
    id: int;
}

record Item {
    id: int;
    name: str;
}

fn show(shop: Shop, input: ItemId) -> result[http.Response] {
    if input.id > 3 {
        return err("not_found: no item " + str(input.id));
    }
    return ok(web.json_reply(200, new Item { id: input.id, name: shop.name + " item" }));
}

fn routes() -> list[web.Route[Shop]] {
    return [web.on_get("/items/{id}", show)];
}

fn main() uses console {
    let app = new web.App {
        routes: routes(),
        steps: new list[web.Step[Shop]],
        errors: new list[web.ErrorStatus]
    };
    for path in ["/items/2", "/items/9", "/items/x", "/users"] {
        let r = web.handle_request(app, new Shop { name: "corner" }, web.request("GET", path, ""));
        print(str(r.status) + " " + r.body);
    }
}
```

```output
200 {"id":2,"name":"corner item"}
404 {"type":"about:blank","title":"Not Found","status":404,"detail":"no item 9"}
400 {"type":"about:blank","title":"Bad Request","status":400,"errors":[{"field":"id","reason":"expected integer, got \"x\"","code":"not_integer","params":{"value":"x"}}]}
404 {"type":"about:blank","title":"Not Found","status":404,"detail":"no route for /users"}
```

The pattern `/items/{id}` is a string literal that `vo check` checks. A variable the input lacks is
[E0330](../errors/E0330.md), and two routes matching the same paths are [E0331](../errors/E0331.md). Where two
patterns differ, a literal segment wins over a variable (`/items/latest` before `/items/{id}`).

## Input

The input record's fields say where each value comes from: a field named like a path variable takes it, a
field named `body` takes the JSON body, a field with `@header("Name")` takes that header, and every other
field the query parameter of its name. Annotations above a field limit it (`@size`, `@range`, `@pattern`)
or make it optional (`@default`). The limits of an `Option` field hold when it has a value. Input that does not fit never reaches the operation. The client gets
400 (or 422 when only limits failed), naming every field. The body is converted with `from_json`, so it can
be any record, list or variant:

```vo
import std.http;
import std.web;

record NewItem {
    @size(1, 30)
    name: str;
    @range(0, 1000)
    @default(1)
    count: int;
}

record AddItem {
    body: NewItem;
}

fn add(n: int, input: AddItem) -> result[http.Response] {
    return ok(web.created("/items/7", input.body));
}

fn main() uses console {
    let routes: list[web.Route[int]] = [web.on_post("/items", add)];
    let app = new web.App { routes: routes, steps: new list[web.Step[int]], errors: new list[web.ErrorStatus] };
    for body in [`{"name": "cup"}`, `{"name": "", "count": 5000}`, `{"nam": "cup"}`] {
        let r = web.handle_request(app, 0, web.request("POST", "/items", body));
        print(str(r.status) + " " + r.body);
    }
}
```

```output
201 {"name":"cup","count":1}
422 {"type":"about:blank","title":"Unprocessable Content","status":422,"errors":[{"field":"name","reason":"at least 1 character, got 0","code":"too_short","params":{"min":1,"unit":"character","got":0}},{"field":"count","reason":"at most 1000","code":"too_large","params":{"max":1000}}]}
400 {"type":"about:blank","title":"Bad Request","status":400,"errors":[{"field":"nam","reason":"unknown field","code":"unknown_field"},{"field":"name","reason":"missing","code":"missing"}]}
```

Each of `errors` names the `field` (a path such as `tags[1]`), gives a `reason` in English for a
developer, and a `code` that stays the same between versions, with the `params` the reason was made
from when it has any. A page that shows these to its users translates by `code` and fills in
`params`; the wording of `reason` may change.

| `code` | `params` | when |
|---|---|---|
| `missing` | | a field without a default was not given |
| `unknown_field` | | the input has no such field |
| `repeated` | | a query parameter or form field for one value was given more than once |
| `wrong_type` | `expected`, `got` (JSON kinds: `string`, `number`, ...) | a JSON value of another kind |
| `not_integer`, `not_number`, `not_boolean` | `value`, when it came as text | a path, query, header or form text that is not one; `not_integer` also for a JSON number with a fraction |
| `out_of_range` | | a JSON number too large for `int` |
| `not_base64` | | the text for a `bytes` field |
| `too_short`, `too_long` | `min` or `max`, `unit` (`character` or `item`), `got` | `@size` |
| `too_small`, `too_large` | `min` or `max` | `@range` |
| `pattern` | `pattern` | `@pattern` |
| `unknown_case` | `case`, `expected` (the cases, comma separated) | a name that is no case of the variant |
| `case_needs_value`, `case_has_no_value` | `case` | a case written without its value, or with one it does not take |
| `too_deep` | | nested deeper than an input may be |
| `invalid_json` | | the body is not JSON |
| `no_body` | | a body sent to an operation that takes none |
| `unsupported_media` | | a body that is neither JSON nor a form |
| `form_body` | | a form sent to an operation whose input has a `body` field |

## Errors and answers

`json_reply(status, v)` answers with any record, list or value as JSON; `created(location, v)` 201;
`no_content()` 204; a `Response` built by hand passes through. An error is `err("kind: detail")`, from
anywhere below the operation with `try`: `bad_request` 400, `unauthorized` 401, `forbidden` 403,
`not_found` 404, `conflict` 409, `gone` 410, `unprocessable` 422, plus the application's own
`error_status("quota", 429)` in `App.errors`. Any other error, and a runtime error, answers 500 with no
details for the client. Every failure is an RFC 9457 problem (`application/problem+json`).

The detail is text in one language. For a client that shows its own text, give the kind a stable
code of the application's own in brackets:

```text
return err("unprocessable[text_length]: a text is 1 to 280 characters");
```

```json
{"type":"about:blank","title":"Unprocessable Content","status":422,"detail":"a text is 1 to 280 characters","code":"text_length"}
```

The status is the kind's as before. A client looks its text up by `code` and falls back to `detail`,
so rewording the detail never changes what a translated page shows.

An operation can instead fail with its own error type. Wrap it with `typed(op, answer)`, where `answer`
maps each error to a `Problem { status, detail }`. Because `answer` is one function with a `match`, the
checker sees that every way to fail has a status:

```vo
import std.http;
import std.web;

variant NoteError {
    not_found(int);
}

record ById {
    id: int;
}

fn note_problem(e: NoteError) -> web.Problem {
    match e {
        case not_found(id) {
            return new web.Problem { status: 404, detail: "no note " + str(id) };
        }
    }
}

fn show(ctx: int, input: ById) -> result[http.Response, NoteError] {
    if input.id == 1 {
        return ok(web.json_reply(200, "first"));
    }
    return err(NoteError.not_found(input.id));
}

fn main() uses console {
    let app = web.web_app([web.on_get("/notes/{id}", web.typed(show, note_problem))]);
    let r = web.handle_request(app, 0, web.request("GET", "/notes/5", ""));
    print(str(r.status) + " " + r.body);
}
```

```output
404 {"type":"about:blank","title":"Not Found","status":404,"detail":"no note 5"}
```

## Steps, settings and health

Steps run around requests in list order: `request_ids(random_id)`, `log_requests(fn() -> int { return now_ms(); }, to_stderr)`,
`cors(origins)`, `bearer_auth(prefix, check)` and `api_key_auth(prefix, header, check)` (the checked
identity reaches operations as the header `X-Identity`), or your own `Step`. The ready steps take their
effects as functions, so the application's type names them all. For example, an app with `log_requests` declares
`console, clock` in its route table's type. `load_settings("settings.json", "app")` reads a record of
settings from a JSON file and `APP_FIELD` environment variables, with defaults and limits from its
annotations. `health_route(checks)` and `info_route(name, version)` add `GET /health` and `GET /info`.

## Rate limits

`rate_limit(prefix, limit, key)` is a step that counts requests per caller and answers one too many with
429 and `Retry-After`, without running the operation. The count is the same for all of the server's
workers. `key` says who the caller is: `peer_address(r)` is the address a request came from, without the
port, and `none` leaves a request uncounted.

```vo-test
import std.http;
import std.option;
import std.shared;
import std.time;
import std.web;

fn report(n: int, input: web.NoInput) -> result[http.Response] {
    return ok(web.json_reply(200, n));
}

fn app() -> web.App[int, uses shared] {
    let per_minute = shared.limit("reports", 2, 60000);
    return new web.App {
        routes: [web.on_get("/reports", report)],
        steps: [web.rate_limit("/reports", per_minute, fn(n, r) => option.Option.some(web.peer_address(r)))],
        errors: new list[web.ErrorStatus]
    };
}

fn status(peer: str) -> int uses shared {
    let r = web.request("GET", "/reports", "");
    set r.peer = peer;
    return web.handle_request(app(), 7, r).status;
}

test "two reports a minute for each address" uses shared, clock {
    expect_eq([status("10.0.0.2:5000"), status("10.0.0.2:5001"), status("10.0.0.2:5002")], [200, 200, 429]);
    expect_eq(status("10.0.0.3:5000"), 200);
    time.advance(60000);
    expect_eq(status("10.0.0.2:5003"), 200);
}
```

```output
PASS two reports a minute for each address (0ms)
1 passed, 0 failed
```

- **Behind a proxy** every request comes from the proxy's address, so all callers would share one count.
  Use the header your proxy sets, and only when nobody can reach the server around it.
- **Many callers can share an address** (an office, a mobile network). For signed-in users, count by account.
- **A window starts at a caller's first request and ends as a whole**, so up to twice the count can pass
  around its end.
- **The count is in memory**: a restart empties it, and two servers count apart. Wrong passwords belong in
  the database.

Outside `std.web`, or for something other than requests, `shared.take(limit, key)` counts one use and returns
`ok()`, or `err(ms)` with the milliseconds until the next is allowed. Both need the effect `shared`. Under `vo test`
each test starts with nothing counted, and `time.advance` moves the window.
Details: [std.shared](../std/shared.md).

## Compressed answers

**Do not compress an answer that holds a secret beside text a stranger can choose**, such as a page with a
CSRF token that also shows a search term. The stranger can try terms, watch the size of the answer, and
find the secret letter by letter (the BREACH attack). That is why compressing is never on by itself.

`compressed(prefix)` is a step that sends the answers under a path compressed with gzip, for data where that
cannot happen, such as reports and lists:

```vo-test
import std.bytes;
import std.http;
import std.web;

fn report(n: int, input: web.NoInput) -> result[http.Response] {
    let rows = new list[str];
    for i in 0..n {
        push(rows, "row " + str(i));
    }
    return ok(web.json_reply(200, rows));
}

test "a report is sent compressed" {
    let app: web.App[int] = new web.App {
        routes: [web.on_get("/reports", report)],
        steps: [web.compressed("/reports")],
        errors: new list[web.ErrorStatus]
    };
    let r = web.request("GET", "/reports", "");
    let plain = web.handle_request(app, 1000, r).body;
    push(r.headers, new http.Header { name: "Accept-Encoding", value: "gzip" });
    let sent = web.handle_bytes(app, 1000, web.bytes_request(r, bytes.from_text("")));
    expect(bytes.from_gzip(sent.body, 100000) == ok(bytes.from_text(plain)));
    expect(len(sent.body) * 3 < len(plain));
}
```

```output
PASS a report is sent compressed (0ms)
1 passed, 0 failed
```

- **Put it first in `steps`**, so that the others see the answer before it is compressed.
- **It compresses** text and JSON of 1,024 bytes or more, when the client's `Accept-Encoding` allows gzip and
  the result is smaller. Images, event streams and answers with a `Content-Encoding` go out as they are.
- **An `ETag` you set becomes weak**, `W/"..."`, since the bytes differ. Leave out the `W/` when you compare it with
  `If-None-Match`.
- **A proxy in front may do this already.** Then leave the step out: it takes the worker's time, about a
  millisecond for 100 KB.

## Access control

`std.security` puts one table in front of the application, saying who may call what. `secure(policy)`
is a step; the first rule that matches a request's method and path decides, and a request no rule
matches is refused. A rule's path is a prefix of whole segments, so `/admin` covers `/admin/users/{id}`
but not `/administrator`. A refused request is answered 401 when nobody is signed in and 403 when the user is
known and may not, and its operation does not run.

Programs sign in with tokens, keys or Basic credentials (below); people in a browser sign in with a
form and a session cookie, the `browser` way (Signing in browsers, below), under the same rules.

```vo
import std.http;
import std.security;
import std.web;

record Caller {
    @header("X-Identity")
    @default("")
    identity: str;
}

fn up(n: int, input: web.NoInput) -> result[http.Response] {
    return ok(web.json_reply(200, "up"));
}

fn hello(n: int, input: Caller) -> result[http.Response] {
    let user = try security.require_user(input.identity);
    return ok(web.json_reply(200, "hello " + user.name));
}

fn rules() -> list[security.Rule] {
    return [
        security.rule("/health", security.Access.anyone),
        security.rule_for(["GET"], "/notes", security.Access.signed_in),
        security.rule("/admin", security.Access.any_role(["admin"]))
    ];
}

fn main() uses console {
    let routes: list[web.Route[int]] = [web.on_get("/health", up), web.on_get("/notes", hello), web.on_get("/admin/users", hello), web.on_get("/reports", hello)];
    let ways: list[security.Way[int]] = [security.test_users()];
    let p = security.policy(rules(), ways, fn() => 0);
    let app = new web.App { routes: routes, steps: [security.secure(p)], errors: new list[web.ErrorStatus] };
    let bo = new security.User { name: "bo", roles: ["user"], data: "" };
    for rt in routes {
        let r = web.request("GET", rt.pattern, "");
        let nobody = web.handle_request(app, 0, r).status;
        let as_bo = web.handle_request(app, 0, security.as_user(r, bo));
        print(format("{}: nobody {}, bo {}", rt.pattern, nobody, as_bo.status));
    }
    print(security.describe(app, rules()));
    for finding in security.review(app, p) {
        print("review: " + finding);
    }
}
```

```output
/health: nobody 200, bo 200
/notes: nobody 401, bo 200
/admin/users: nobody 401, bo 403
/reports: nobody 401, bo 403
GET /health: anyone
GET /notes: signed in
GET /admin/users: roles admin
GET /reports: nobody (no rule)
review: no rule for GET /reports
review: test_users is accepted
```

**The user in an operation.** The step passes the signed-in user on in the request header
`X-Identity`, which a client cannot set. An operation declares the field as `Caller` does above and
calls `require_user(identity)` (401 when nobody is signed in), `require_role(identity, roles)` (403
without one of them) or `current_user(identity)` (an `Option[User]`, for routes open to anyone).
A `User` has a `name`, `roles` and `data`: the text your `find_account` put in the `Account`'s `data`,
such as JSON with the user's id and group, decoded with `json.from_json`. The account is looked up on
every request, so `data` is never older than the request. Tokens carry only the name and roles; their
users' `data` is `""`.
Rules by route cannot say "only the owner". That check is an `if` in the operation, with `has_role(user,
"admin")` for the exception, answered with `err("forbidden: not your note")`.

**Ways of signing in** are the second argument of `policy`:

| Way | The caller sends | Checked by |
|---|---|---|
| `tokens([key])` | `Authorization: Bearer TOKEN` | the module: a signed token (JWT, HMAC-SHA256) with the name, the roles and an expiry |
| `basic(find_account)` | `Authorization: Basic ...` | the module, against the `Account` your function finds for the name |
| `header_key("X-Api-Key", check)` | the key in that header | your function, which returns a `User` |
| `test_users()` | what `as_user(request, user)` adds | nothing: for tests only |

`sign_in_route("/sign-in", policy, find_account, key, 3600)` is a ready route that exchanges
`{"name": ..., "password": ...}` for `{"token": ..., "expires": ...}`; give it a rule that opens it to
anyone. The key is 32 bytes or more that only the application knows (`std.crypto.random_bytes(32)`,
kept in its settings); to change it, list the new key first and keep the old one until its tokens
have expired. Passwords are stored as `std.crypto.hash_password` makes them. An unknown name, a wrong
password and a disabled account get the same answer after the same work.

- Basic checks the password on every request, which takes about half a second on purpose. Use it for
  occasional calls, and the sign-in route with tokens for everything else.
- Credentials that are present and wrong are answered 401 on every route, the open ones included; so
  is a request with credentials for two ways at once. A client that sends an expired token along with
  its sign-in request is refused before the sign-in runs.
- Put `cors` before `secure` in `App.steps`, so that preflight requests (which carry no credentials)
  are answered; put `safe_headers(0)` first, so that refusals also get `X-Content-Type-Options`,
  `X-Frame-Options`, `Referrer-Policy` and `Cache-Control: no-store`.
- `new Policy { rules: ..., ways: ..., now: fn() -> int { return now_ms(); }, on_event: log }` names a function that is told of
  every refused credential, forbidden request and sign-in (an `Event`: kind, reason, name, method,
  path, time), never with a password, a key or a token in it.
- A password hash made with a lower cost than `hash_password` uses now is reported as the event
  `outdated_hash`. To replace such hashes, write the sign-in operation yourself. `password_user(ctx,
  find_account, name, password)` gives the user, `std.crypto.password_outdated(hash)` says whether to
  store `hash_password(password)`, and `issue_token(key, user, now_ms, lifetime_s)` makes the token.

**Reviewing and testing.** `decide(rules, method, path, caller)` is the step's decision as a pure
function, for tests and properties. `describe(app, rules)` is the table above. Keep its text in a
test, and a change of access shows up in a diff. `review(app, policy)` lists what deserves a look:
routes no rule matches, rules that decide for no route (misspelt, or hidden behind an earlier rule),
rules that decide for only some requests of a route, and `test_users` in the policy. Tests add
`test_users()` to the ways and send `as_user(request, user)`; an application that does not list it
ignores what `as_user` adds. The [secure-notes](../examples/secure-notes.md) example is a complete
service with these tests.

`bearer_auth` and `api_key_auth` (above) remain the short form when one prefix is guarded by one
check and there are no roles.

### Signing in browsers

A service behind a frontend signs people in with the frontend's form and a session cookie. In
`std.security` that is one more way of signing in beside tokens and Basic: `browser(b)`, listed in the
policy, with the same rules and the same `require_user` in operations. The service serves no pages.
The frontend shows its sign-in page at the sign-in path and posts `name`, `password` and `next` there.
The application says in one `Browser` record how it keeps accounts and sessions (functions over its
context), the two paths and how long a session lasts; `browser_routes(b, p)` adds the two routes.

```text
fn browsers[E: effects](random: fn(int) -> bytes uses E) -> Browser[Store, E] {
    return new Browser {
        find_account: find_account,
        keep: fn(store: Store, s: Session) -> result[void] { set store.sessions[s.key] = s; return ok(); },
        find: fn(store: Store, key: str) -> result[Option[Session]] { ... },
        end: fn(store: Store, key: str) -> result[void] { remove(store.sessions, key); return ok(); },
        random: random,                     # std.crypto.random_bytes
        sign_in: "/sign-in",
        sign_out: "/sign-out",
        lifetime_ms: 8 * 3600 * 1000,
        origin: ""
    };
}
```

- **Signing in**: a right name and password answer 303 to `next` with the session cookie; a wrong one
  answers 303 to `/sign-in?failed=1&next=...` with no cookie, the same for an unknown name or a
  disabled account and after the same password work, so the frontend's page says one message and the
  address tells nothing. A script posts the same form encoding (`URLSearchParams`) and sees where it is
  sent. Programs keep the token route (`sign_in_route`).
- **The cookie** is `__Host-session`, `HttpOnly`, `Secure` (HTTPS only, and `http://localhost` in
  Chrome and Firefox) and `SameSite=Lax`. Its value is 16 random bytes made at each sign-in; storage
  gets only its SHA-256, so a copy of the database signs nobody in.
- **Pages and APIs**: a browser `GET` that accepts HTML and needs a user is sent to the sign-in path
  with the path to return to; the same request from a program still gets 401. The return path is
  followed only when it is a path of the application.
- **Other sites' forms**: a request signed in by the cookie that changes something (any method but
  `GET`, `HEAD`, `OPTIONS`), and every post of the sign-in form, must come from the application's own
  pages (the browser's `Sec-Fetch-Site`, else `Origin`, compared with the host the request names), or
  it is refused with 403 before the operation runs. Behind a proxy, set `origin` to the address people
  use, such as `"https://notes.example"`.
- **Ending sessions**: sign-out ends the session in storage, so a copied cookie stops working at once;
  a session also ends when its lifetime is over, and the account is looked up on every request.
- **Another way of proving who it is**, such as "Sign in with Google": after your callback has checked
  the provider's answer (the state, the nonce, the ID token's claims), `start_session(b, p, ctx, r, name,
  next)` makes the same session and cookie as the form. The account must exist and be enabled; one with
  `password_hash: ""` can't sign in with a password. `end_session(b, p, ctx, r, answer)` signs out with
  the answer you choose, such as `web.no_content()` for a `fetch`.
- **Events**: signing in, refusals (`wrong password`, `expired`, `cross-site`, ...) and signing out go to
  the policy's `on_event`, never with a password or a cookie value. Nothing limits repeated guessing;
  count the `refused` events by name to slow or lock an account.

`review` names the browser way with its settings, and reports a sign-in path the rules close to posts
and an `origin` starting with `http://` (Safari keeps `Secure` cookies only over HTTPS, so developing
there needs `origin: "http://localhost:8080"`). A recording of a signed-in service holds the passwords
posted and the cookies, so keep it as secret as the database. Cookies of the application's own go through
`std.web`: `read_cookie(header, name)` on a field `@header("Cookie") @default("") cookies: str;`, and
`with_cookie(answer, cookie(name, value))`, with the same safe flags. The
[secure-notes](../examples/secure-notes.md) example signs in programs and browsers under one table.

## Files

An operation's input is JSON or a form. A file is sent as the request body itself, to a route made by
`on_upload`, which states the largest body it takes; the operation gets the request with the body as
`bytes`. `bytes_reply` answers with bytes:

```vo
import std.bytes;
import std.http;
import std.web;

fn put_file(n: int, r: http.BytesRequest, vars: map[str, str]) -> result[http.Response] {
    return ok(web.json_reply(200, len(r.body)));
}

fn get_file(n: int, r: http.Request, vars: map[str, str]) -> result[http.Response] {
    return ok(web.bytes_reply(200, "application/octet-stream", bytes.from_ints([0, 255, 254])));
}

fn main() uses console {
    let app: web.App[int] = web.web_app([web.on_upload("PUT", "/files/{id}", 4, put_file), web.on_request("GET", "/files/{id}", get_file)]);
    let put = web.request("PUT", "/files/7", "");
    let stored = web.handle_bytes(app, 0, web.bytes_request(put, bytes.from_ints([255, 216, 255])));
    print(str(stored.status));
    let refused = web.handle_bytes(app, 0, web.bytes_request(put, bytes.from_ints([1, 2, 3, 4, 5])));
    print(str(refused.status));
    let got = web.handle_bytes(app, 0, web.bytes_request(web.request("GET", "/files/7", ""), bytes.from_text("")));
    print(str(got.status) + " " + bytes.to_hex(got.body) + " " + got.headers[0].value);
}
```

```output
200
413
200 00fffe application/octet-stream
```

- The limit is 1 to 16,777,216 bytes, the server's cap on any request. A longer body is answered 413
  and the operation does not run. Choose the limit for what the route stores; there is no default.
- No content type is asked for or trusted. What the bytes are is for the operation to find out. For a
  picture, `image.fit` ([std.image](standard-library.md#stdimage-pictures-from-users)) reads them and
  returns a picture the service made itself, or an `err` that is answered 415 or 422.
- Steps run around these routes as around the others, so access control and the request log apply.
  A step sees the body as text when it is UTF-8 and as `""` otherwise. A body that is not UTF-8 sent
  to any other route is answered 400.
- `bytes_reply` adds `X-Content-Type-Options: nosniff`, so a browser shows the bytes as the type the
  service states or not at all.
- Tests call these routes with `handle_bytes` and `bytes_request`; `handle_request` is for text.
- A browser sends a file by itself with `fetch(url, { method: "PUT", body: file })`. For a form, see below.

### Forms with files

An HTML form with `enctype="multipart/form-data"`, `curl -F` and many webhooks send several fields and files in
one body. The route is made by `on_upload`, and `form_parts` takes the body apart. `http.multipart` makes such a
body, for a test as here, or for another service with `post_bytes(url, form.content_type, form.body)`:

```vo-test
import std.bytes;
import std.http;
import std.option;
import std.web;

fn add_picture(n: int, r: http.BytesRequest, vars: map[str, str]) -> result[http.Response] {
    let parts = try web.form_parts(r);
    let title = try web.part_text(parts, "title");
    let picture = try web.part(parts, "picture");
    return ok(web.json_reply(201, title + ": " + str(len(picture.body)) + " bytes"));
}

test "a form with a picture" {
    let app: web.App[int] = web.web_app([web.on_upload("POST", "/pictures", 5000000, add_picture)]);
    let form = http.multipart([
        new http.Part { name: "title", filename: option.Option.none, content_type: "", body: bytes.from_text("Tea") },
        new http.Part { name: "picture", filename: option.Option.some("tea.png"), content_type: "image/png", body: bytes.from_ints([137, 80, 78, 71]) }
    ]);
    let r = web.request("POST", "/pictures", "");
    push(r.headers, new http.Header { name: "Content-Type", value: form.content_type });
    let answer = web.handle_bytes(app, 0, web.bytes_request(r, form.body));
    expect_eq(answer.status, 201);
    expect_eq(answer.body, bytes.from_text("\"Tea: 4 bytes\""));
}
```

```output
PASS a form with a picture (0ms)
1 passed, 0 failed
```

- **A filename is what the client claims.** Never use it as a path: it can be `../../etc/passwd`. Give the file a name
  of your own. `content_type` is a claim too, so find out what the bytes are.
- **`part` and `part_text` want exactly one field with the name.** None, or two, is answered 400. For a field that
  takes several files, loop over the parts. A file field left empty has the filename `some("")` and no bytes.
- **A form can be sent from another site.** When the route knows its user from a cookie, make sure the request comes
  from your own pages. The `browser` way of `std.security` (below) does that; with a cookie of your own, call
  `security.same_origin`.
- **A damaged or cut-short body is answered 400.** So is one with more than 100 parts, or more than 8 KiB of headers in
  a part. Another content type is 415. Call `form_parts` before you store anything.
- The whole form is in memory, within the route's limit.

## Files of the program

A page, its scripts and its pictures can be part of the program:
[`embed_dir`](files-and-processes.md#a-folder-of-files) reads a folder when the program is checked, and
`web.embedded` answers with one of its files:

```vo
# file: main.vo
import std.http;
import std.web;

fn show_file(n: int, r: http.Request, vars: map[str, str]) -> result[http.Response] {
    return web.embedded(embed_dir("web", ["js", "svg"]), vars["name"]);
}

fn main() uses console {
    let app: web.App[int] = web.web_app([web.on_request("GET", "/web/{name}", show_file)]);
    for path in ["/web/main.js", "/web/icon.svg", "/web/main.vo"] {
        let got = web.handle_request(app, 0, web.request("GET", path, ""));
        print(path + ": " + str(got.status) + " " + got.headers[0].value);
    }
}
```

```text
# file: web/main.js
document.title = "Notes";
```

```text
# file: web/icon.svg
<svg xmlns="http://www.w3.org/2000/svg"/>
```

```output
/web/main.js: 200 text/javascript; charset=utf-8
/web/icon.svg: 200 image/svg+xml
/web/main.vo: 404 application/problem+json
```

The content type follows from the name's ending, and is `application/octet-stream` for an ending `std.web` does not
know. The answer has `X-Content-Type-Options: nosniff`. The name is only looked up among the embedded files, so no request
reaches another file, whatever the name is. No `Cache-Control` is set: add one with `with_response_header` if browsers
should ask again each time, or keep the files.

The [avatars](../examples/avatars.md) example takes a picture, keeps a 512-pixel JPEG of it in SQLite
and serves it.

## Serving and testing

`serve_app("8080", 4, open_db, app)` serves the application with four worker processes, each with the
context `open_db` returns (a database connection per worker). Tests call `handle_request(app, ctx,
request(method, path, body))` with an in-memory database and get the same steps, routes and checks without a port.
The [notes-api](../examples/notes-api.md) example is a complete API with SQLite. Operations read HTML form bodies (`application/x-www-form-urlencoded`) as they read query parameters (a form leaves out an unchecked box, so a missing `bool` is `false`, and `on` is `true`); the pages themselves are the frontend's.

### Serving on a free port

A test can run the application's real server and talk to it over HTTP, with no port number written
anywhere. `tcp.listen("0")` asks the system for a free port (its number is `l.port`). `tcp.serve_address(l)`
is an address that every serve function accepts in place of `"PORT"`, and the server then owns the
listener. A worker is a copy of the program, so the server runs in a worker while the test sends the
requests. The port listens from the moment `listen` returns, so the first request waits for the
server rather than failing, and needs no retry. The test needs `serve("0")` to listen and `net("localhost")`
to send:

```vo-test
import std.http;
import std.tcp;
import std.web;
import std.workers;

fn app() -> web.App[int] {
    return web.web_app([web.health_route(new list[web.HealthCheck[int]])]);
}

fn start() -> result[int] {
    return ok(0);
}

# The app's real server in a worker, on a port the system picks: the status of GET /health.
fn health_over_http() -> result[int] uses net("localhost"), serve("0") {
    let l = try map_err(tcp.listen("0"), tcp.tcp_error_text);
    let serving: fn(workers.Link[int, int]) uses serve = fn(link) {
        match web.serve_app(tcp.serve_address(l), 2, start, app()) {
            case ok() {
            }
            case err(_) {
            }
        }
    };
    let w = try map_err(workers.start_worker(serving), fn(e) => "no worker");
    let answer = http.get("http://localhost:" + str(l.port) + "/health");
    workers.stop_worker(w);
    tcp.close_listener(l);
    let r = try answer;
    return ok(r.status);
}

test "the app answers over HTTP on a free port" uses net("localhost"), serve("0") {
    expect_eq(health_over_http(), ok(200));
}
```

```output
PASS the app answers over HTTP on a free port (0ms)
1 passed, 0 failed
```

The server shares the test's fixed clock. What the test sleeps (`time.sleep(1100)`, which returns at
once), the server's `now_ms()` sees, so a test can let time pass for the server, for a token from an
earlier second or an expiry. What a worker sleeps itself moves only its own clock.

Close the program's own copy of the listener with `close_listener` after stopping the worker. While it is
open, the port stays bound, and a request to it waits instead of failing. A program run with `vo run` can do
the same in `main`: print `l.port`, then serve on `tcp.serve_address(l)`.
