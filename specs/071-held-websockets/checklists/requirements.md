# Specification Quality Checklist: WebSocket conversations the server holds, not a worker

**Purpose**: Validate specification completeness and quality before proceeding to planning
**Created**: 2026-12-05
**Feature**: [spec.md](../spec.md)

## Content Quality

- [x] No implementation details (languages, frameworks, APIs)
- [x] Focused on user value and business needs
- [x] Written for non-technical stakeholders
- [x] All mandatory sections completed

## Requirement Completeness

- [x] No [NEEDS CLARIFICATION] markers remain
- [x] Requirements are testable and unambiguous
- [x] Success criteria are measurable
- [x] Success criteria are technology-agnostic (no implementation details)
- [x] All acceptance scenarios are defined
- [x] Edge cases are identified
- [x] Scope is clearly bounded
- [x] Dependencies and assumptions identified

## Feature Readiness

- [x] All functional requirements have clear acceptance criteria
- [x] User scenarios cover primary flows
- [x] Feature meets measurable outcomes defined in Success Criteria
- [x] No implementation details leak into specification

## Notes

- The product is a language's standard library, so HTTP answers (503, `Retry-After`), WebSocket close
  codes (1001, 1007, 1009, 1011), the metric's name and the existing items `ws_accept`, `serve_workers`
  and spec 070's topics are the user-facing surface; the spec names them as specs 063 and 070 do. New
  names are proposals under Assumptions.
- The one process-model remark (the message function must exist in every worker from the start) is in
  Assumptions, because it decides a user-visible shape: one message function per server.
- Choices made without asking, recorded in the spec for review: one message function per server; any
  process may address any conversation by id; end calls for every end except the server stopping; a
  failing message function closes its conversation with 1011; topics of conversations and of event
  streams are separate; bound 1 to 4,096 (default 1,000); fixed ping, silence and backpressure limits
  (25 s, 60 s, 30 s / 1 MiB out, 64 messages / 1 MiB in).
- Baseline numbers in the background and SC-003/SC-004 come from the measurement of 2026-12-05
  (100 clients against `ws_accept` with 64 workers; `tests/held.py --group speed`).
