# Contract: `std.web` additions (spec 068)

```text
export fn on_upload[C, E: effects](
    method: str,                    # as on_request
    pattern: str,
    max_bytes: int,                 # 1 to 16777216
    op: fn(C, http.BytesRequest, map[str, str]) -> result[http.Response] uses E
) -> Route[C, uses E]

export fn bytes_reply(status: int, content_type: str, body: bytes) -> http.Response

export fn handle_bytes[C, E: effects](app: App[C, uses E], ctx: C, r: http.BytesRequest)
    -> http.BytesResponse uses E

export fn bytes_request(r: http.Request, body: bytes) -> http.BytesRequest

export record Route[C, E: effects] { ...; max_body: int; }     # 0 unless made by on_upload
```

## `on_upload`

- The operation gets the request as the steps left it (method, path, query, headers, so an
  `X-Identity` set by an authentication step is there) with the body as bytes, and the path
  variables. It answers like any operation: a `Response`, or an `err` that becomes a status.
- A body longer than `max_bytes`: `413` in the problem format, detail
  `the body is N bytes; at most MAX`; the operation does not run. Steps have run.
- `max_bytes` outside 1 to 16,777,216: `serve_app` returns an `err` naming the route before it serves
  (`check_routes`); `handle_bytes` answers 500. The method is not restricted, as for `on_request`.
- The body is taken as it is: no content type is required or checked, and none is trusted.
- Patterns and collisions are checked when the app is served, as for `on_request`.

## `bytes_reply`

- An answer with these bytes as its body and the headers `Content-Type: CONTENT_TYPE` and
  `X-Content-Type-Options: nosniff`. More headers are added as on any `Response`.
- Until `handle_bytes` sends it, the `Response` holds the bytes as base64 text and the internal
  header `Vo-Body: base64`; a step may change the status and the headers and must leave the body.
  A client never sees `Vo-Body`, and one a client sends means nothing.

## `handle_bytes` and `handle_request`

- `handle_bytes` is what `serve_app` sends. `handle_request` is the same for a text request and
  gives the answer's body as text; when the answer's bytes are not UTF-8 it answers the 500 problem
  `the answer is bytes: call handle_bytes`.
- What steps and operations see for each kind of body and route: the table in
  [data-model.md](../data-model.md). For every route that exists today nothing changes, including
  the bare 400 for a body that is not UTF-8 and the bare 413 over 16 MiB.

## New default error kinds

| Kind | Status |
|---|---|
| `unsupported_media` | 415 |
| `bad_image` | 422 |
| `image_too_large` | 422 |

An app's own `errors` list still wins, as today.

## Example

```text
import std.http;
import std.image;
import std.web;

fn put_avatar(db: Db, r: http.BytesRequest, vars: map[str, str]) -> result[http.Response] uses file.write {
    let picture = try image.fit(r.body, 512, 512, "jpeg");
    try save_avatar(db, vars["id"], picture);
    return ok(web.no_content());
}

fn get_avatar(db: Db, r: http.Request, vars: map[str, str]) -> result[http.Response] uses file.read {
    let picture = try load_avatar(db, vars["id"]);
    return ok(web.bytes_reply(200, "image/jpeg", picture));
}

let routes = [
    web.on_upload("PUT", "/users/{id}/avatar", 5000000, put_avatar),
    web.on_request("GET", "/users/{id}/avatar", get_avatar)
];
```

A test:

```text
let r = web.bytes_request(web.request("PUT", "/users/7/avatar", ""), try fs.read_bytes("tests/cat.jpg"));
web.handle_bytes(app, db, r).status is 204
```

The client side is the frontend's: `fetch("/users/7/avatar", { method: "PUT", body: file })`.
