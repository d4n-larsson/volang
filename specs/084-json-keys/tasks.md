---

description: "Task list for vo-lang spec 084: JSON keys that are not field names, and fields a client does not read"
---

# Tasks: JSON keys that are not field names, and fields a client does not read

**Input**: Design documents from `specs/084-json-keys/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R6), data-model.md, contracts/json-keys.md,
quickstart.md

**Tests**: REQUIRED (constitution IV). Each story's golden case lands first and fails before its code.

**Organization**:
- No setup or foundational phase: every story's code is a few lines in files that already exist.
- US1 (P1) `@json`, US2 (P1) `from_json_lenient`, US3 (P2) absent `Option` keys. They touch different
  functions of `src/json_derive.c` and can land in any order; US1 first, since its checker work is the
  largest.
- Polish: reference (with cuts), catalog, contract, guide, CHANGELOG, `make test`.

## Conventions

- **Surface**: exactly contracts/json-keys.md. E0329 messages: its table, verbatim. Decisions:
  research.md R1–R6.
- **JSON key of a field**: "the `@json` annotation's text if the field has one, else the field's name.
  Unique within a record (E0329)." (data-model.md)
- **Field names stay** at depth 0 of `__from_json` modes 1 (settings) and 8 (rows), and in `web_record`
  (std.web's top-level request fields). `__json_fields` keeps returning field names. (R2)
- Golden cases: `NAME.vo`, `NAME.out`, `NAME.code` (and `NAME.cmd` for `check {}`), as in
  `tests/cases/json_derive/option_null.*` and `tests/cases/annotations/bad.*`. Write `.out` by hand
  from the contract, run to see it fail, then implement; never regenerate `.out` from a run without
  reading every line.
- Between edits: `make quick AREA=web` (covers `json_derive annotations web web_steps generic json`).
  Once at the end: `make test`. Never two suites at once.
- **Only one existing golden case may change**: `tests/cases/annotations/bad.out`, whose
  unknown-annotation message gains `@json` (T005). Any other change is a bug.

---

## Phase 1: User Story 1 - A field read from and written to a key with another name (Priority: P1) 🎯 MVP

**Goal**: `@json("key")` renames a field in JSON objects, both ways, with problem paths naming the key.

**Independent Test**: `tests/cases/json_derive/keys` and `tests/cases/annotations/json_bad` pass.

### Tests for User Story 1

- [X] T001 [P] [US1] Write `tests/cases/json_derive/keys.vo`, `.out`, `.code` (0). Records: `Message {
  id: str; @json("createdDateTime") created: str; @json("from") sender: Person; }`, `Person {
  @json("displayName") name: str; }`, and `Page { messages: list[Message]; }`. Show, one line each:
  (a) `write_json(to_json(...))` of a `Page` gives `{"messages":[{"id":"1","createdDateTime":"…","from":{"displayName":"Ada"}}]}`
  (declaration order, field names absent); (b) `from_json` of that text round-trips (print a field);
  (c) `from_json` of `{"id":"1","created":"x","from":{"displayName":"A"}}` fails `created: unknown
  field; createdDateTime: missing`; (d) a wrong type gives `messages[0].createdDateTime: expected
  string, got integer`, and a nested one `from.displayName: …`; (e) a std.web route (as in
  `option_null.vo`: `record Body { body: Message; }`, `web.handle_request` with a JSON body under the
  keys) binds it and `json_reply` answers with the keys; (f) a record with a `@json` field read with
  `json.from_row` of an object keyed by the field's name succeeds (R2), and with the JSON key fails
  as unknown field.
- [X] T002 [P] [US1] Write `tests/cases/annotations/json_bad.vo`, `.cmd` (`check {}`), `.out`, `.code`
  (as `bad.code`): fields with `@json()`, `@json(1)`, `@json("a", "b")`, `@json("")`, `@json("b")`
  beside a field named `b`, two fields with `@json("k")`, and `@jsn("x")`. Messages from
  contracts/json-keys.md's E0329 table, verbatim; `@jsn` gets `fix: replace with `json``. Also one
  `@json(KEY)` with `const KEY: str = "k";` that checks clean (spec 031 constants).
- [X] T003 [US1] Run `tests/run.sh json_derive/keys annotations/json_bad` and confirm both fail
  (E0329 "not a field annotation" today).

### Implementation for User Story 1

- [X] T004 [US1] In `src/check_annot.c`: add `"json"` to `annot_names` (index 5) and to the header
  comment; add `case 5` in `check_field_annots`: one argument that is an `N_STR` (after
  `const_literal_any`), else "`@json` takes the JSON key as a string literal or constant."; length 0:
  "`@json` needs a key that is not empty.". No type restriction.
- [X] T005 [US1] In `src/check_annot.c` `check_field_annotations`: after the per-field checks, compare
  every field's JSON key (the `@json` text when its argument is a non-empty `N_STR`, else the field's
  name) with those of the fields before it; on a clash report E0329 on the later field's `@json`
  annotation (or, if the later field has none, on the earlier field's): "Field `$1` already uses the JSON key
  \"$2\"." with `$1` the other field. Update the unknown-annotation message to "use @size, @range,
  @pattern, @default, @header or @json." and update `tests/cases/annotations/bad.out` and
  `tests/cases/const/annot_bad.out` if they contain it (read the diff line by line).
- [X] T006 [US1] In `src/json_derive.c`: add `static Str *json_key(Type *t, long i)`: the field node is
  `member_at(t->decl.n->b.v, i)`; `annot(field, "json")` gives the text (`((Node *)vec_get(a->b.v,
  0))->a.s`), else `member_name(t, i)`. Use it in `to_j`'s and `jt_value`'s `TY_RECORD` cases (not the
  variant cases).
- [X] T007 [US1] In `src/json_derive.c` `from_record`: replace `member_index(t->decl.n->b.v, key)` by a
  lookup that compares `key` with `json_key(t, f)` for each field, except when `depth == 0 && (jd_mode
  & (1 | 8))`, where it compares with the field's name (R2). In the "fields not given" loop, push the
  same key into the path for `missing`. Extend the file's header comment with one sentence on `@json`
  and R2.
- [X] T008 [US1] `make quick AREA=web`; `json_derive/keys`, `annotations/json_bad` and every existing
  case pass.

**Checkpoint**: US1 works alone: a camelCase payload with exactly the declared keys reads and writes.

---

## Phase 2: User Story 2 - A client reads only the fields it declares (Priority: P1)

**Goal**: `json.from_json_lenient` skips undeclared keys at every depth; `from_json` stays strict.

**Independent Test**: `tests/cases/json_derive/lenient` passes.

### Tests for User Story 2

- [X] T009 [P] [US2] Write `tests/cases/json_derive/lenient.vo`, `.out`, `.code` (0): records `Page {
  messages: list[Message]; }`, `Message { id: str; sender: Person; }`, `Person { name: str; }`. JSON
  with extra keys at the top (`"_metadata": {...}`), in each message (`"type"`, `"version"`), and in
  the nested person (`"mri"`), including an extra value nested 600 levels deep (built in vo with a
  loop) to show a skipped value is not read. Print: the lenient read's names; the strict read's
  problems (`_metadata: unknown field; messages[0].type: unknown field; …`); a lenient read where `id`
  is missing (`messages[0].id: missing`) and one where `name` is an integer (`… expected string, got
  integer`), each still an err.
- [X] T010 [US2] Run `tests/run.sh json_derive/lenient`; confirm it fails (`from_json_lenient` is
  E0201 today).

### Implementation for User Story 2

- [X] T011 [US2] In `src/json_derive.c` `from_record`: when no field matches and `jd_mode & 32`, skip
  the key (no problem, no `from_j` of its value). Add "mode bit 32 (std.json's from_json_lenient): a key
  the record does not declare is skipped, at every depth." to the header comment.
- [X] T012 [US2] In `std/json.vo` after `from_json`: `export fn from_json_lenient[T: json](j: Json) ->
  result[T] { return __from_json(j, 32); }` with the doc comment "from_json, except that a key T does
  not declare is skipped, at every depth: for reading another service's answer." and a one-line
  executed example in the form of `from_json`'s (e.g. a `map`/record read with an extra key, `is
  true`); check `vo doc std.json` shows it.
- [X] T013 [US2] `make quick AREA=web` and `make quick AREA=json`; all pass.

**Checkpoint**: US1 and US2 together: veamo's records read with one call.

---

## Phase 3: User Story 3 - A key that may be absent (Priority: P2)

**Goal**: an absent key for an `Option[T]` field reads as `none` in every JSON read.

**Independent Test**: `tests/cases/json_derive/absent_option` passes.

### Tests for User Story 3

- [X] T014 [P] [US3] Write `tests/cases/json_derive/absent_option.vo`, `.out`, `.code` (0): `record R {
  a: int; b: option.Option[int]; }`; `{"a":1}`, `{"a":1,"b":null}`, `{"a":1,"b":2}` with `from_json`
  and `from_json_lenient` give `none`, `none`, `some(2)`; `to_json` of the first writes
  `{"a":1,"b":null}`; `{}` still fails `a: missing` only; a std.web body record with an absent
  `Option` field binds to `none`.
- [X] T015 [US3] Run it; confirm it fails (`b: missing`).

### Implementation for User Story 3

- [X] T016 [US3] In `src/json_derive.c` `from_record`'s "fields not given" loop: after the `@default`
  branch, `if (is_option(rt_concrete(pg_member(t, f)))) { rec->fields[f].i = (long)pg_new_variant(1,
  0); continue; }` (root `rec` is already held; `none` is case 1, as in `from_j`). `web_record` is not
  changed (R4).
- [X] T017 [US3] In `src/check_annot.c` `check_default`'s `default:` message, and in
  `docs/errors.md` E0329's last sentence: "make it a list of at most one item to make it optional" →
  "make it an `option.Option[T]` to make it optional" (an absent key is then `none`). Update the golden
  `.out` lines that quote it (`grep -rl "list of at most one item" tests/cases`), reading each diff.
- [X] T018 [US3] `make quick AREA=web`; all pass, including `option_null`.

**Checkpoint**: all three stories done.

---

## Phase 4: Polish & Cross-Cutting Concerns

- [X] T019 [P] `docs/reference.md`: in the record paragraph's annotation list add `@json("key")` (the
  JSON key); in the std.json row add `from_json_lenient(j)` (skips keys `T` lacks) and that an absent
  `Option` is `none`. Cut at least as many words elsewhere in the reference (phrases said twice, as in
  commit `9d42e422`); `python3 tests/ref_examples.py` must report ≤ 15,200 tokens and 0 problems. Note
  the before/after token count for the commit message.
- [X] T020 [P] `docs/errors.md` E0329: add `@json("key")` (any field; one non-empty string; unique key
  per record) to the list.
- [X] T021 [P] `specs/029-web-package/contracts/json.md`: record row "keys = field names" → "keys =
  JSON keys (`@json`, else the field name)"; add `from_json_lenient` to the std.json block; add the
  `@json` row to the annotation table; add the absent-keys table from contracts/json-keys.md; change
  "Annotations affect `from_json` (and std.web binding) only" to except `@json`, which also affects
  writing.
- [X] T022 [P] `site/docs/guide/standard-library.md` std.json section: a short "Reading another
  service's answer" paragraph and example (the quickstart's `Message`/`Page` with `@json` and
  `from_json_lenient`); `python3 tests/doc_conformance.py` passes if it checks guide examples.
- [X] T023 [P] `CHANGELOG.md` unreleased section: `@json("key")`; `json.from_json_lenient`; "an absent
  key for an `Option` field reads as `none` (was `missing`): a JSON input that left one out is now
  accepted".
- [X] T024 Run quickstart.md's end-to-end program in the scratchpad with `build/vo run`; output
  `2026-12-09`, and with `from_json` the three `unknown field` problems.
- [X] T025 `make test` once; all pass. Write `specs/084-json-keys/results.md` (as spec 083's): what
  passed, the reference token count before and after, the changed golden `.out` files and why. Mark
  spec.md's status Implemented (date; not released) and update `docs/reports/feedback-veamo-2026-12-09.md`'s
  status table, row 1: "done (spec 084)".

---

## Dependencies & Execution Order

- T001, T002, T009, T014 (test cases) can all be written first, in parallel.
- US1: T003 → T004 → T005 → T006 → T007 → T008. US2: T010 → T011 → T012 → T013. US3: T015 → T016 →
  T017 → T018.
- T007, T011 and T016 all edit `from_record`: do them one after another (any order), not in parallel.
- US2's and US3's cases use no `@json`, so they do not depend on US1.
- Polish after the stories it describes; T019–T023 in parallel; T024 → T025 last.

## Parallel Example

```text
Together: T001 (keys case), T002 (json_bad case), T009 (lenient case), T014 (absent_option case)
Together, after the stories: T019 (reference), T020 (catalog), T021 (contract), T022 (guide), T023 (CHANGELOG)
```

## Implementation Strategy

- **MVP**: US1 (T001–T008). Records with `@json` read payloads that carry exactly the declared keys.
- **Then** US2 (most of veamo's value: answers carry extra keys), then US3.
- One commit for the spec, as in earlier specs ("spec 084: JSON keys, lenient reads, absent Option
  keys"), after T025.
