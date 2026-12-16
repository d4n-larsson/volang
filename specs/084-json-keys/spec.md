# Feature Specification: JSON keys that are not field names, and fields a client does not read

**Feature Branch**: `084-json-keys`

**Created**: 2026-12-09

**Status**: Implemented (2026-12-09; not released)

**Input**: finding 1 of `docs/reports/feedback-veamo-2026-12-09.md`. `from_json` matches a JSON key to a
record field by exact name, and fields are snake_case; it fails with `unknown field` on any key the
record does not declare. Most real APIs use camelCase keys (`createdDateTime`, `skypeToken`) and send
far more fields than a client reads, so `from_json` can't be used on them: veamo, a Teams client, walks
every payload by hand with 113 helper calls (`text_or`, `member_or_null`, `int_or_zero`,
`array_or_empty`) across six files, and a misspelled key is found only at run time, as a silently
empty value.

Checked on 0.18.0 (2026-12-09): `{"a": 1}` read as `record R { a: int; b: option.Option[int]; }` fails
with `b: missing`, so spec 076 (null is `none`) covers a key that is present and `null`, not a key that
is absent. Both cases are in scope here.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A field read from and written to a key with another name (Priority: P1)

A developer declares `created: str @json("createdDateTime");` and the field is read from the key
`createdDateTime` and written to it, wherever the record is JSON.

**Why this priority**: without it no camelCase payload can be a record at all.

**Independent Test**: a record with renamed fields round-trips through `to_json` and `from_json`
under the given keys; a std.web route binds a request body with those keys and answers with them.

**Acceptance Scenarios**:

1. **Given** a field annotated `@json("createdDateTime")`, **When** JSON with that key is read with
   `from_json` or a std.web request body, **Then** the field takes its value.
2. **Given** the same record, **When** it is written with `to_json`, `json_reply` or any std.web
   answer, **Then** the key is `createdDateTime`, and the field's own name does not appear.
3. **Given** JSON that has the field's own name (`created`) instead of the annotated key, **When**
   read, **Then** it is an unknown key, as any other key the record does not declare.
4. **Given** a problem in that field (wrong type, `@size`, `@range`, missing), **When** reported,
   **Then** the problem's path names the JSON key (`createdDateTime`), the name the sender knows.
5. **Given** an annotated field in a record nested at any depth (a field, a list element, a map
   value), **When** read or written, **Then** the annotation applies there too.

---

### User Story 2 - A client reads only the fields it declares (Priority: P1)

A developer reading another service's answer declares only the fields the program uses and reads
the answer with a lenient read: every key the record does not declare is skipped, at every depth.

**Why this priority**: real answers carry dozens of fields a client never reads; without this, a
record must list all of them, and breaks when the service adds one.

**Independent Test**: an answer with extra keys at the top, in nested records and in list elements
reads into a smaller record with the lenient read, and fails with `unknown field` on the strict one.

**Acceptance Scenarios**:

1. **Given** JSON with keys the record does not declare, **When** read with the lenient read,
   **Then** those keys are skipped and the declared fields are read as usual.
2. **Given** the same JSON, **When** read with `from_json` or a std.web request body, **Then** each
   undeclared key is an `unknown field` problem, as today: a server validating input stays strict.
3. **Given** a lenient read, **When** a declared field is missing, has the wrong type or breaks an
   annotation's limit, **Then** it is the same problem a strict read reports: leniency is about
   undeclared keys only.

---

### User Story 3 - A key that may be absent (Priority: P2)

A developer declares a field that the sender sometimes leaves out as `option.Option[T]`, and an
absent key reads as `none`, as `null` does.

**Why this priority**: APIs omit optional keys as often as they send `null`; today the first is
`missing`, so the field needs a hand-written fallback or cannot be a record field.

**Independent Test**: `{"a": 1}`, `{"a": 1, "b": null}` and `{"a": 1, "b": 2}` read as
`R { a: int; b: Option[int]; }` give `none`, `none` and `some(2)`, in strict and lenient reads.

**Acceptance Scenarios**:

1. **Given** an `Option[T]` field whose key is absent, **When** read by any read that takes JSON
   (from_json, the lenient read, a std.web request body), **Then** the field is `none`.
2. **Given** an `Option[T]` field, **When** written, **Then** `none` is still `null` (spec 076), not
   left out.

### Edge Cases

- Two fields of one record that would use the same JSON key (two equal `@json` keys, or a `@json` key
  equal to another field's name) are an error at check time, with a fix naming the clash.
- `@json` with an empty text, a non-text argument, more than one argument, or on something other
  than a record field is an error at check time, like the other annotations' misuse (E0329).
- `@json` with a key equal to the field's own name is allowed and changes nothing.
- Keys are matched exactly, case-sensitively; `createdDateTime` does not match `CreatedDateTime`.
- A duplicate key in a JSON object is handled as today, whatever the field's key is.
- `@json` combines with `@default`, `@size`, `@range` and `@pattern`; `@default` still fills an
  absent key.
- Database rows (`from_row`, `row_as`), path and query parameters and headers are not JSON keys:
  `@json` does not rename them; they keep the field's name or `@header`.
- Map keys and variant case names are not renamed by this feature.
- A lenient read skips an undeclared key without reading its value, so a value too deep or too large
  for a strict read is no problem when skipped (the parser's own limits still apply to the text).

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: A record field may carry `@json("key")`, a single non-empty text literal, naming the
  JSON object key the field is read from and written to.
- **FR-002**: Every JSON write of a record (`to_json`, `write_json` of it, `json_reply`, std.web's
  answers) uses the annotated key.
- **FR-003**: Every JSON read of a record (`from_json`, the lenient read, std.web request bodies)
  matches the annotated key, and only it, for that field.
- **FR-004**: Problems in an annotated field name its JSON key in their path.
- **FR-005**: Two fields of one record resolving to the same JSON key is a check-time error; a
  malformed `@json` is a check-time error under the existing annotation code.
- **FR-006**: std.json has a lenient read: the same as `from_json`, except that a key a record does
  not declare is skipped, at every depth. `from_json` and std.web's inputs stay strict.
- **FR-007**: An `Option[T]` field whose key is absent reads as `none`, in every JSON read.
- **FR-008**: The reference, std.json's doc comments and the JSON contract (spec 029) state the
  annotation, the lenient read and the absent-key rule; the change in FR-007 is noted for programs
  written for 0.18 (a request that left out an `Option` field was refused and now is accepted).

### Key Entities

- **JSON key of a field**: the `@json` text if given, else the field's name.
- **Lenient read**: a std.json function with `from_json`'s signature, differing only in skipping
  undeclared keys.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: veamo's payload records (auth, chat service, people, events, attachments, Hacker News)
  can each be read with one call; a trial port of one file (`chatsvc.vo`) removes its hand-written
  helper calls and passes veamo's existing tests unchanged.
- **SC-002**: A misspelled `@json` key or field type in such a record is reported with the key's
  path and a reason, instead of an empty or default value.
- **SC-003**: Every program and test that passes on 0.18.0 passes unchanged, except reads that relied
  on an absent `Option` key being refused (none are expected in the test suite; any found are listed).
- **SC-004**: The reference grows by what the constitution's budget allows; the feature is described
  in at most a few lines there.

## Assumptions

- Leniency is per call, not per record: a client reads a whole answer leniently, nested records
  included, and the same record type can be read strictly elsewhere (as a server's input). A
  per-record annotation would need record-level annotations, which vo does not have. The function's
  name is settled in the plan.
- The annotation is spelled `@json("key")`, like the existing field annotations.
- Absent `Option` keys read as `none` in strict reads too: a field typed `Option` already says the
  value may not be there, and requiring `null` rather than absence is not a distinction any finding
  has asked for.
- Writes keep `null` for `none` (spec 076); leaving the key out is not offered.
- Renaming the record-wide convention (e.g. "all fields camelCase") is out of scope: one annotation
  per field is explicit, greppable, and enough for veamo's records.
