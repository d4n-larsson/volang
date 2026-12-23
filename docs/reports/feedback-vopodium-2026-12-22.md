# Feedback from the vopodium experiment (2026-12-22)

vopodium (`~/dev/priv/vopodium`, the app is called jackeman) is a World Cup ski betting site with Google
sign-in, groups and live chat. Its agent listed what was hard. Each item below was checked against main
(after 0.39.0).

## Done (not released yet)

- [x] **Sessions for a sign-in that isn't a password.** `security.Browser` keeps sessions the right way
      (a random value, stored only as its hash, `__Host-` cookie, same-origin check). But only the
      password form can start one, so an OIDC callback has to rebuild all of it (vopodium's
      `src/session.vo`, about 130 lines). Proposal: an exported
      `start_session(b, p, ctx, r, name, next)` that does what the form does after the password check.
      Done as spec 135. An account with `password_hash: ""` signs in only this way.
- [x] **Membership that changes while a socket is open.** The events guide shows a per-user topic for
      SSE, but not why: delivery should follow membership at the moment of sending. Add a short paragraph
      to `site/docs/guide/events.md` (held conversations): publish a group's events to each member's own
      topic, not to a group topic the socket joined at connect time. That way removing someone from a
      group takes effect at once, with no `leave_topic`. Done, in the SSE section, pointing to the held
      conversations.

## After trying start_session (2026-12-23)

The vopodium agent looked at switching and kept its own session code for now.

- [x] **No end_session.** A sign-out answering 204 to a fetch had to hash the cookie itself. Spec 136.
- [x] **The app's own user data through the session** (id, nickname, group): a request needed three
      lookups where jackeman's one join does it. Spec 137: `Account.data`, looked up on every request
      and passed on in `User.data` (two lookups; never in tokens).
- **A cookie name of the app's choosing.** Switching signs out every live user. A new `Browser` field
      breaks hand-written `new Browser { ... }`; not done.
- **`identity_of(r)`**: one line in the app; not done.
- The review doesn't report an unused sign-in path: it only checks that the rules let anyone post to it.

## Maybe, after a second use case

- **An OIDC helper** (authorization URL with state and nonce, code exchange, claim checks). vopodium's
  `src/oidc.vo` is about 200 lines including its tests, and it does the checks correctly. A std helper is
  security code that has to follow every provider's quirks. Wait until a second app needs one.
- **Content-hashed static assets.** vopodium versions its scripts and style by a hash it computes itself,
  and sets `immutable` caching by hand (`src/pages.vo`, about 30 lines). A `web.asset_route` could do
  both, but vo leaves rendering to the frontend, and 30 lines is cheap.

## Decided against (deliberate behaviour)

- **No RSA / ID token signature check.** OIDC Core 3.1.3.7 lets a client trust an ID token it got
  straight from the token endpoint over TLS, and the agent did exactly that. RSA would only be needed
  for tokens that reach the app by another route.
- **Migrations are capped at 1 MiB.** The error already says a migration carries schema, not data. The
  separate photo bundle is the intended workaround.
- **400 code lines per file (W0702).** schedule.vo and guards.vo were split off to stay under the
  limit, which is what the warning is for.
- **Time zones.** std.time already has what the app needed (`load_zone`, `from_local`, `format_in`).
  The agent listed it as hard, not as missing.

## Not vo

- FIS has no API, so the app scrapes HTML with regexes. Its `ponytail:` comment marks the risk.
