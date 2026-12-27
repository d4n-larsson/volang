# Feature Specification: caching across requests

**Feature Branch**: `141-request-cache`

**Created**: 2026-12-27

**Status**: Closed (2026-12-27): after the collector change a cache would save at most 31–32% of CPU in kvitter and 8% in vopodium, see [results.md](results.md)

**Input**: the follow-up to spec 140. A service does the same work for one request after another: it
renders the same rows, parses the same settings, formats the same dates. bench2's programs run once and
exit, so they say little about that.

Spec 140's table already lives as long as the process, so a worker of `serve_workers` keeps it from one
request to the next. What it leaves out is what handlers mostly pass around: lists, maps and records. In
voke, kvitter and vopodium, about one function in ten has only numbers, bools and strings in its signature and
no `uses`:

| App | Functions | Without `uses` | Of those, numbers, bools and strings only |
|---|---|---|---|
| voke | 253 | 206 | 26 |
| kvitter | 462 | 396 | 56 |
| vopodium | 338 | 292 | 30 |

(Counted from signatures outside test files, 2026-12-27. An upper bound: spec 140's D2 is stricter.)

How it serves Principle VI: it is about services only, where repeated work costs latency on every request.

## Decisions for review

- **D1. Measure first, and stop if there is nothing there.** Phase 1 builds no cache. A profile build
  records, for each repeatable function (spec 140's D2), how often its arguments were seen before in the same
  worker, and how much of the VM's work those calls did. It runs on kvitter under recorded or scripted
  traffic, and on one more service. **The spec goes on only if perfect caching would skip at least 15% of
  the VM's instructions, and the VM is at least a third of the worker's CPU time.** Otherwise the results
  are recorded and the spec is closed.
- **D2. A structured argument is a key by its contents.** Lists, maps and records are shared and can be
  changed, so neither the reference nor a hash alone is safe. The key is the argument's contents written
  out as bytes, and a hit compares all of them. The work of making the key grows with the argument,
  so the budget (spec 140's D4) charges for its size.
- **D3. A structured result is copied**, when it is stored and at each hit, as `clone` does. The caller can
  change what it got without changing what the next request gets.
- **D4. Two calls that return the same contents may be told apart today** when one returns its argument
  itself: a later change to one shows in the other. A function whose result can share a list, map or
  record with its arguments is not cached. The plan decides how the checker proves it. If it can't be
  proved simply, structured results are left out and only structured arguments remain.
- **D5. Never across a trust boundary without its key.** Everything that decides the result is an argument,
  so one user's result can't answer another user's call. Spec 140's D9 applies: nothing that handles secrets.
- **D6. Bounded memory.** Keys and results count against a limit of their own, 16 MiB per worker, with the
  least valuable entries dropped first (steps saved per byte). They don't count as live data for R0006,
  and `--mem-stats` shows them on a line of their own.
- **D7. Out of scope:** results of queries, files and network calls. They have effects, and their results go
  stale when something outside changes. HTTP caching (`ETag`, `Cache-Control`) is also a separate matter.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - We know whether it is worth it (Priority: P1)

The maintainer runs the profile against a real service and gets a table: functions, calls, repeats, and
the share of work that repeats.

1. **Given** a service and recorded traffic, **when** the profile build runs it, **then** the report names
   the functions with the most repeated work and gives the two figures D1 decides on.

### User Story 2 - The second request is cheaper (Priority: P2, only after D1)

1. **Given** a handler that turns the same list of rows into a page for each request, **when** the second
   request comes to the same worker, **then** the response is byte-identical and the pure part isn't run again.
2. **Given** a row changed between the two requests, **when** the second comes, **then** it shows the change.
3. **Given** a handler that changes the list it got back, **when** the next request comes, **then** it gets
   the original contents.

### Edge Cases

- **Record and replay**: a recorded service replays to the same output, whatever the table held.
- **Values that can't be a key**: functions, connections, and structures that contain themselves. Such a
  call is made as usual.
- **Large arguments**: past a size the plan sets, the call is made without trying a key.
- **A worker that is restarted** starts with an empty table.

## Requirements *(mandatory)*

- **FR-001**: The profile of D1, in the profile build only. It must not record argument contents, only counts and names.
- **FR-002**: `results.md` has the measurement and the decision before any cache code is written.
- **FR-003**: After D1: keys by contents (D2), copied results (D3), no sharing (D4), bounded memory (D6).
- **FR-004**: Output, errors and recordings stay byte-identical, under spec 140's D8.
- **FR-005**: Golden cases for User Story 2's three scenarios, and a two-user case for D5.

## Success Criteria *(mandatory)*

- **SC-001**: The measurement exists for two services, with a decision.
- **SC-002** (after D1): on the measured service, CPU time per request falls by at least 10% under the same
  traffic.
- **SC-003** (after D1): with arguments that never repeat, at most 2% slower.
- **SC-004** (after D1): the full gate passes, with GC stress at interval 1.

## Assumptions

- Spec 140 has landed: this extends its table, budget and classification.
- kvitter's traffic can be scripted from its own tests. No user data is used.
