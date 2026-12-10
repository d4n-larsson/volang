# Specification Quality Checklist: Serving HTTP on a port the system picks

**Purpose**: Validate specification completeness and quality before proceeding to planning
**Created**: 2026-12-10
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

- Reviewed critically (in the spec):
  - Accepting `"0"` alone gives a program no way to learn the port, since serve blocks.
  - `tcp.listen("0")` already picks the port and has the grant (`serve("0")`), so one function,
    `tcp.serve_address(l)`, hands the listener to any serve function, the way `tls()` hands over an
    address.
  - Workers are forks, so the port is known before the server starts and no readiness polling is
    needed.
- The API names (`serve_address`, the `serve` functions) appear because the feature is an API. How
  the address text and the socket handover work is left to the plan.
- TLS on a free port, the test package itself, and starting a program as a separate process are out
  of scope.
