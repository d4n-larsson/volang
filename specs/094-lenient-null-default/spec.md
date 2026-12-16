# Feature Specification: A lenient read takes `null` as absent

**Feature Branch**: `094-lenient-null-default`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released)

**Input**: finding 13 of `docs/reports/feedback-veamo-2026-12-09.md`, found porting veamo to spec 084 and
reviewed critically with the user on 2026-12-09. `@default(v)` applies only when a key is absent; a
key present with `null` fails the read, even under `from_json_lenient`
(`{"url": null}` into `@default("") url: str` is `err("url: expected string, got null")`). Only an
`Option` field takes `null` (spec 076). Hacker News sends `null` for a deleted comment's author and
text and a text post's url; veamo made those fields `Option` with an `or_else` at each read, and left
84 hand reads of Teams payloads unported because one unexpected `null` would fail a whole page.

Review: the finding proposed `@default` covering `null` in every read. That would also change strict
reads: std.web's request bodies would start accepting `null` for a defaulted field, which mainstream
decoders refuse (serde's `#[serde(default)]` and pydantic both reject `null` for a non-optional field
with a default). Spec 084 already split reading in two: `from_json` and std.web stay strict, for a
server checking its input; `from_json_lenient` is for reading other services' answers. Decided: in a
lenient read, `null` is read as if the key were absent; strict reads are unchanged. The finding's second
gap, numbers sent as text, is left out (the finding itself suggested it; such a field is typed `str` and
parsed where read).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Reading a service that sends null for missing values (Priority: P1)

A developer reading another service's answer with `from_json_lenient` declares the fields that may be
`null` with `@default`, and `null` gives the default, as an absent key does.

**Why this priority**: it is the finding.

**Independent Test**: `{"url": null}`, `{}` and `{"url": "x"}` read as a record with `@default("")
url: str` give `""`, `""` and `"x"` with `from_json_lenient`; with `from_json`, `null` is still
`url: expected string, got null`.

**Acceptance Scenarios**:

1. **Given** a field with `@default(v)` and the key present with `null`, **When** read with
   `from_json_lenient`, **Then** the field is `v`, at any depth.
2. **Given** the same, **When** read with `from_json` or as a std.web request body, **Then** the
   problem as today (`expected TYPE, got null`).
3. **Given** a field without `@default` (and not an `Option`) and the key present with `null`, **When**
   read with `from_json_lenient`, **Then** the problem as today (`expected TYPE, got null`): it says
   what was sent, and the field can take `@default` or be an `Option` to accept it.
4. **Given** an `Option` field, **Then** `null` is `none` in every read, as today.
5. **Given** a `null` element of a list or a value of a map (not a record field), **Then** unchanged:
   only record fields have defaults.

### Edge Cases

- `@default` on an enum-like variant or a list (`[]`): `null` gives that default the same way.
- A record-typed field (no `@default` possible) with `null` in a lenient read: unchanged (`expected
  RECORD, got null`); it can be an `Option` to accept it.
- `from_row`/`row_as` (database rows): unchanged (NULL already maps to `Option`; rows are read by the
  strict path).

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: In `from_json_lenient`, a record field with `@default(v)` whose key is present with `null`
  is `v`, as if the key were absent. Other fields read `null` as today (`none` for an `Option`, else
  `expected TYPE, got null`).
- **FR-002**: `from_json`, std.web inputs, settings and rows are unchanged.
- **FR-003**: `from_json_lenient`'s doc comment, the JSON contract (spec 029 and 084) and the guide state
  it; the reference changes only if its std.json wording needs it, within the budget.
- **FR-004**: The finding's status records it done and the numbers-as-text gap declined, with why.

## Success Criteria *(mandatory)*

- **SC-001**: veamo's Hacker News records can drop their `Option` fields and `or_empty` helpers for
  `@default("")` fields (shown by a test program with an HN-shaped payload).
- **SC-002**: Every existing golden case is unchanged.

## Assumptions

- Leniency is about the sender, not the field (spec 084): one record type can be read strictly as a
  server's input and leniently as another service's answer.
