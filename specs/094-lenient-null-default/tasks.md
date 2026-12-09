---

description: "Task list for vo-lang spec 094: a lenient read takes null as absent"
---

# Tasks: A lenient read takes `null` as absent

## Phase 1: User Story 1 - Reading a service that sends null for missing values (Priority: P1) 🎯 MVP

- [X] T001 [US1] `tests/cases/json_derive/lenient_null_default.vo`: an HN-shaped record (`@default("")`
  `url`, `author`, `text`; a nested list of such records; `@default([])` list; an `Option` field; a
  field without default) read from `{"url": null}`, `{}` and `{"url": "x"}` with `from_json_lenient`
  and `from_json`; `null` for the field without default in a lenient read; a `null` list element.
  `.out` as the spec's scenarios say.
- [X] T002 [US1] Run it; confirm it fails (`null` refused in the lenient read).
- [X] T003 [US1] `src/json_derive.c` `from_record`: under mode bit 32, a key whose value is `null` and
  whose field has `@default` is skipped (not seen), so the default pass gives the default.
- [X] T004 [US1] Run T001 and `tests/cases/json_derive`, `tests/cases/web`, `tests/cases/settings`.

## Phase 2: Polish

- [X] T005 [P] `std/json.vo` `from_json_lenient` doc comment (same line count); guide paragraph in
  `site/docs/guide/standard-library.md`; a note in `specs/084-json-keys/contracts/json-keys.md`.
- [X] T006 [P] `CHANGELOG.md`.
- [X] T007 `make quick AREA=json`, `tests/run.sh tests/cases`; results.md; statuses; commit.
