# Specification Quality Checklist: Queries and edits see the names in examples

**Purpose**: Validate specification completeness and quality before proceeding to planning
**Created**: 2026-11-28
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

- The product is a command-line toolchain, so command names, JSON fields and diagnostic behaviour are
  the user-facing surface; the spec names them as specs 023 and 066 do.
- Added beyond the request, because the same gap shows there: `vo impact` lists the examples that
  `vo test --diff` selects (User Story 5).
- Choices made without asking, recorded under Assumptions: edits name the example lines they could not
  read and queries do not; an item's examples are renamed with it; a use in an example does not count
  for the unused-item warnings.
- Left to planning: the form of the added JSON field and of the unread-line note.
