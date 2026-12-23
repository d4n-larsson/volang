# Feature Specification: signing a browser out with the application's own answer

**Feature Branch**: `136-end-session`

**Created**: 2026-12-23

**Status**: Implemented (2026-12-23; not released)

**Input**: The vopodium agent looked at switching jackeman to spec 135's `start_session` (vo 0.40.0).
Its page signs out with a fetch and expects 204, and it has no sign-in page, since sign-in is Google's
redirect. `browser_routes`' sign-out answers 303 to `Browser.sign_in`. A sign-out of its own would have
to read the cookie and hash its value to call `b.end`, which copies the library's internals.

## Decisions

- **D1. `end_session(b, p, ctx, r, answer) -> result[http.Response]`** in std.security, the
  counterpart of `start_session`. It ends the session of r's cookie, if there is one, sends a
  `signed_out` event with r's method and path, and returns `answer` with a Set-Cookie that removes the
  cookie. The caller chooses the answer (`web.no_content()`, a 303, JSON).
- **D2. The same answer whatever the cookie.** No cookie, an unknown session and an expired one all get
  `answer` and the cookie removal, as the sign-out route does now.
- **D3. One code path.** `browser_routes`' sign-out calls the same function, with a 303 to `sign_in` as
  its answer.
- **D4. No cross-site check of its own.** A POST that carries the session cookie already passes
  `secure`'s same-origin check, as every cookie request does.

## Not done (from the same feedback)

- Carrying the application's own user data through the session (id, nickname, group) so a request
  needs one lookup: a design question, left for the user to decide.
- A cookie name of the application's choosing: a new `Browser` field would break every hand-written
  `new Browser { ... }`.
- `identity_of(r)`: one line in the application.

## User Scenarios & Testing

1. A signed-in browser posts to a route that answers `end_session(..., web.no_content())`: 204 with the
   cookie removed, and a `signed_out` event naming the user.
2. Its old cookie no longer signs in.
3. With no cookie: 204 with the cookie removed, and no event.
4. The existing sign-out cases are unchanged.

## Results (2026-12-23)

- `std/security.vo`: `end_session` and `closed_session`, shared with the sign-out route. The `Browser`
  doc names it.
- `tests/cases/web_security/start_session`: scenarios 1 to 3. Scenario 4: `sign_out`, `browser` and
  `stale_cookie` cases pass unchanged.
