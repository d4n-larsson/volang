# Feature Specification: a browser session from a sign-in that isn't a password

**Feature Branch**: `135-start-session`

**Created**: 2026-12-22

**Status**: Implemented (2026-12-22; not released)

**Input**: vopodium (an experiment app with Google sign-in) rebuilt browser sessions by hand in
`src/session.vo`: a random value, stored only as its hash, in a `__Host-` cookie. `security.Browser`
already does all of that, but only its password form (`browser_routes`) can start a session, so an
OpenID Connect callback can't use it. See `docs/reports/feedback-vopodium-2026-12-22.md`.

## Decisions

- **D1. `start_session(b, p, ctx, r, name, next) -> result[http.Response]`** in std.security. It does
  what the sign-in form does once the password is right: it ends the request's old session, keeps a new
  one, sends a `signed_in` event and answers 303 to `local_path(next)` with the cookie. The form now uses
  the same code (`new_session`), so the two can't drift apart.
- **D2. The account is checked.** `find_account` must give an enabled account, as it must on every
  later request. Otherwise `err("unauthorized: unknown account" | "disabled account")` and a `refused`
  event. The roles still come from `find_account`.
- **D3. No password for such an account.** `password_hash: ""` is documented as the way to say so:
  `verify_password` refuses any text `hash_password` didn't make, so no password signs it in.
- **D4. The request, not just its cookies.** `r` gives the old session's cookie and the method and path
  for the events. An OIDC callback is a route made with `web.on_request`, which has the request.
- **D5. No cross-site check.** A callback is a GET that arrives from the identity provider's site, so
  the same-origin check of the form would refuse it. Checking the OAuth `state` is the caller's job, and
  the doc says so.
- **D6. No OIDC helper.** The discovery, the code exchange and the claim checks stay in the application
  until a second app needs them.

## User Scenarios & Testing

1. A callback calls `start_session` for an enabled account: 303 to next with a `__Host-session` cookie.
   The stored key is not the cookie's value, and the cookie signs in the next page.
2. An unknown account and a disabled one: unauthorized, a `refused` event, no cookie.
3. A foreign next (`//evil.example`) goes to `/`.
4. Starting again with the old cookie ends the old session.
5. An account with `password_hash: ""` can't sign in by the form with an empty password.

## Requirements

- **FR-001**: D1 to D3 in `std/security.vo`, with a doc example.
- **FR-002**: CHANGELOG and the reference's std.security row.

## Success Criteria

- **SC-001**: Scenarios 1 to 5 as `tests/cases/web_security/start_session`.
- **SC-002**: The existing browser cases pass unchanged.

## Results (2026-12-22)

- `std/security.vo`: `start_session`; the form's session code moved into `new_session`, used by both.
  `Account.password_hash` and `Browser` docs name the new function.
- `tests/cases/web_security/start_session`: scenarios 1 to 5.
- The events guide also gained a paragraph from the same feedback: publish a group's events to each
  member's own topic, so delivery follows membership when the event is sent.
