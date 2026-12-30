# Feature Specification: fetching a URL somebody else chose

**Created**: 2026-12-30

**Status**: Implemented ([results](results.md))

**Input**: finding 13 of `docs/reports/feedback-std-sweep-2026-12-13.md`. `std.http` follows no redirects and checks
nothing about where a URL leads. kvitter wrote about 90 lines for its link previews (`src/previews.vo`): which hosts may
be fetched, redirects by hand, one deadline over all, and a limit on the size.

How it serves Principle VI: link previews, feeds, webhooks and imports all fetch addresses that users supply. Without a
check, a user makes the service call its own database, its neighbors, or the cloud's metadata address (SSRF).

kvitter's check reads the host's name only. A public name whose DNS answer is `127.0.0.1` or `169.254.169.254` passes
it. A program can't close that: `std.http` looks the name up itself, after the check.

## Decisions for review

- **D1. `http.fetch(url, options) -> result[Fetched] uses net`.** GET only. `Fetched` is
  `{ url: str; status: int; headers: list[Header]; body: bytes; complete: bool }`, where `url` is the last one after
  redirects.
- **D2. The address is checked where the connection is made.** The name is looked up once, the address is compared with
  the refused ranges, and that same address is dialed. A second lookup can't give another answer. This is the part that
  must be in the runtime.
- **D3. Only public addresses, by default.** Refused are this machine, private networks, link-local (which holds the
  metadata address), carrier-shared, multicast, documentation and reserved ranges, as in IANA's registry of
  special-purpose addresses. `allow_private: true` turns this off, for tests and services inside a network, and is
  easy to see in a review.
- **D4. Redirects**: at most `max_redirects` (0 to 10), each checked as the first URL was. From `https` to `http` is
  refused.
- **D5. Limits are fields that must be written**: `max_bytes` and `deadline_ms`. The deadline covers everything: lookups,
  all redirects and the body. At `max_bytes` the body ends and `complete` is false; the program decides whether that is
  an error, since a preview needs only the beginning.
- **D6. Headers from the program** are sent to the first host. `Authorization`, `Cookie` and any header with a name that
  `std.log` would redact are dropped when a redirect leads to another host, scheme or port.
- **D7. `https` and port 443 only, unless `allow_http: true`**, which adds `http` on port 80. Other ports are refused
  with public addresses only, and allowed with `allow_private`. A URL with a user part is refused.
- **D8. Scopes still hold.** `net("api.example.com")` limits each hop as well. A redirect to a host outside the scope is
  an `err`, not R0010, since an outsider must not be able to stop the program.
- **D9. `get`, `post` and `send` don't change.** They are for hosts the program chose, and a check there would break
  services that call their neighbors.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A user's link can't reach inside (Priority: P1)

1. **Given** a URL with a private or local address, in any spelling that `std.http` accepts, **when** it is fetched,
   **then** it is an `err` and no connection is made.
2. **Given** a public name that resolves to `127.0.0.1` or `169.254.169.254`, **then** the same.
3. **Given** a public page that redirects to such an address, **then** the same.
4. **Given** a name that answers with a public address the first time and a private one the second, **then** no private
   address is ever connected to.

### User Story 2 - A page is fetched within limits (Priority: P1)

1. **Given** a page behind two redirects, **when** fetched with `max_redirects: 3`, **then** the result is the page and
   its final URL; with `max_redirects: 1` it is an `err`.
2. **Given** a server that sends one byte each second, **then** the call ends at the deadline with an `err`.
3. **Given** an endless body, **then** the result has `max_bytes` bytes and `complete` is false.
4. **Given** an `Authorization` header and a redirect to another host, **then** the second host doesn't get it.

### Edge Cases

- **A redirect loop**: ends at `max_redirects`.
- **A redirect without `Location`, or with one that can't be read**: an `err`.
- **A relative `Location`**: resolved with `http.resolve_url`.
- **301, 302, 303, 307 and 308** are followed; other 3xx statuses are answers.
- **A name in `/etc/hosts`**: its address is checked too.
- **Several addresses for a name**: the one that is dialed is the one that is checked.
- **IPv6**: `std.http` doesn't connect to it. When it does, the ranges for IPv6 must come in the same change; a comment
  at the check says so.
- **The error's text**: says that the address isn't public, not which one it was. A program may show it to the user,
  who would otherwise learn about the network.
- **Record and replay**: each hop is recorded as `send` is, and a replay makes no connection.

## Requirements *(mandatory)*

- **FR-001**: D1 to D9, with a case for every scenario and edge case. Name lookups in tests come from a scripted
  resolver.
- **FR-002**: Every refused range is tested at its first and last address, and at the public ones next to it.
- **FR-003**: `docs/security.md` says what is prevented, and what is not: a public host that itself forwards requests,
  and a service on a public address that trusts the program's own.
- **FR-004**: The site's guide and the CHANGELOG. Any tokens in the reference are paid for by shortening other text.

## Success Criteria *(mandatory)*

- **SC-001**: In a copy of kvitter, `fetchable`, `redirect_target` and `read_page` become one call and a check of the
  content type. Its preview tests pass, apart from differences listed in the results.
- **SC-002**: With 10,000 random URLs and scripted DNS answers, the runtime never tries to connect to a refused address,
  as seen in its system calls.
- **SC-003**: `make test` passes.

## Assumptions

- Cookies between hops, `robots.txt`, retries (`workers.retry` has them) and proxies are out of scope.
- Webhooks are sent with POST and so aren't covered. vorelay has that need; if it holds, D2 and D3 as an option of `send`
  is the next step.
