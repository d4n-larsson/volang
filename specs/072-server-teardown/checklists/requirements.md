# Specification Quality Checklist: Teardown, cleanup when a server stops

**Purpose**: Validate specification completeness and quality before proceeding to planning
**Created**: 2026-12-06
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

- As in the project's earlier specs, the users are agents writing vo services, so the spec names the
  existing serve forms, `--drain`, the `stopped` record and spec 071's `Ending`: they are the product's
  user-facing surface, not implementation. New names (the teardown's place, the stop notice's
  function, record fields) are left to the plan.
- Three questions were settled with the user on 2026-12-06 (recorded under Assumptions): a new
  `Ending.stopping`; all stop cleanup turned on by giving a teardown; `--drain` bounds the whole stop
  with a cleanup share of a third, at most 10 s.
- Accepted break: a `match` on `Ending` that lists every case, written for 0.14.0, needs one more arm
  (FR-006 requires a diagnostic with the fix).
