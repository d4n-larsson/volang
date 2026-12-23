# Feature Specification: the application's own data about a signed-in user

**Feature Branch**: `137-account-data`

**Created**: 2026-12-23

**Status**: Implemented (2026-12-23; not released)

**Input**: The vopodium agent looked at switching jackeman to std.security's browser sessions (specs 135
and 136). Every handler needs the user's id, nickname, email, admin flag and first group, and the group
gates every route. A `User` carries only `name` and `roles`. A request would need three lookups (the
session, `find_account`, then the application's own query by name), where jackeman's own session code
does it in one join. See `docs/reports/feedback-vopodium-2026-12-22.md`.

## Decisions

- **D1. `data: str` on `Account` and on `User`.** `find_account` fills `Account.data` (such as JSON);
  the module copies it to `User.data`, which reaches operations in `X-Identity` with the name and roles.
  An operation decodes it with `json.from_json`. The data comes from the server's own lookup, never from
  the client: the cookie is still only a random value, and `secure` replaces any `X-Identity` a client
  sends.
- **D2. Looked up on every request, never stored at sign-in.** `find_account` already runs on every
  request (basic, browser sessions), so the data is as current as the request. Data stored in the
  `Session` at sign-in would go stale: someone removed from a group would keep its access until signing
  out, the same kind of bug the agent avoided in its chat.
- **D3. Not in tokens.** `issue_token` signs only `sub` and `roles`. A token's user has `data` `""`: a
  token is readable by its holder and frozen until it expires. `header_key`'s check builds its own
  `User` and fills `data` as it likes.
- **D4. Text, not a type parameter.** A `User[D]` would make `Policy`, `Way`, `Browser` and every
  function over them generic in one more parameter, a far bigger break than one field.
- **D5. Two lookups, not one.** A request costs the session by key and `find_account` by name. Both
  are single-row lookups, so no combined lookup was added.
- **D6. A breaking change, with its fix.** Every hand-written `new security.Account { ... }` and
  `new security.User { ... }` needs the field: E0214 names the field added in 0.41.0, and its fix adds
  `data: ""` (LibChange rows `User.data` and `Account.data`). `User.data` is `@default("")`, so
  `X-Identity` JSON without the key (tests, `as_user` values written by hand) still reads as a user.

## User Scenarios & Testing

1. Basic sign-in: the operation gets the account's data and decodes it. A change in storage shows on
   the next request.
2. A browser session (start_session): the operation gets the account's data.
3. A token: `data` is `""`.
4. `current_user` on JSON with no `data` key gives the user with `data` `""`.
5. An old `new security.User { name, roles }` is E0214 with the fix `data: ""`.

## Results (2026-12-23)

- `std/security.vo`: the two fields and their docs. Users built from an account carry its data (the
  password check, browser sessions); token users and the unknown-name placeholder have `""`.
- `src/libchange.c`: rows `User.data` and `Account.data` (LC_ADDED, 0.41.0).
- Cases: `tests/cases/web_security/account_data` (scenarios 1, 3, 4) and `start_session` (scenario 2).
  `sign_in` and `user` print the `X-Identity` JSON, which now has `"data":""`. Scenario 5:
  `tests/libchange_rows.py`.
- `data: ""` added by the E0214 fix (`tools/vo_fix.vo`) to the web_security cases and to the
  secure-notes example; by hand in `tests/web_security.py` and the site's APIs guide.
- The site's APIs guide describes `data`, `start_session` and `end_session`.
