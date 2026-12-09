# Results: JSON keys that are not field names, and fields a client does not read

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

`@json("key")` names a record field's JSON key: `json_key()` in `src/json_derive.c` replaces the field
name where records are written (`to_j`, `jt_value`) and read (`from_record`), except for the top-level
record of settings and rows (field names, research R2); std.web's request record is bound by
`web_record`, unchanged, and its `body` by the JSON key. `json.from_json_lenient` is `__from_json` mode
bit 32: `from_record` skips a key that matches no field without reading its value. An absent key for an
`Option` field is `none`. The checker (`src/check_annot.c`) checks `@json`'s argument and that no two
fields of a record share a key (E0329).

## Measured

| Criterion | Result |
|---|---|
| SC-001 one call per payload | `json_derive/lenient` and the quickstart program read a Teams-shaped page (extra keys at three depths, camelCase keys, an absent optional) with one `from_json_lenient`. veamo itself was not ported (it is another repository); that trial is left to its next change. |
| SC-002 misspelled keys reported | `json_derive/keys`: `messages[0].createdDateTime: expected string, got number`; the field's own name is `created: unknown field; createdDateTime: missing`; std.web's 400 names `createdDateTime`. |
| SC-003 nothing else changes | `make test`: 1,625 and 310 golden cases pass, every script but `spec_identity.py` (see below), which passes after the change to it. The touched areas (`json_derive`, `annotations`, `web`) pass under GC stress at interval 1 and under the instrumented build. No golden case relied on an absent `Option` being `missing`. |
| SC-004 reference | 15,199 of 15,200 tokens before and after: `@json("key")`, `from_json_lenient` and "or absent" added (+11 words); the `vo doc` sentence in "Standard library and packages" shortened to two forms (the CLI synopsis and the `vo doc` example cover the rest). |

## Golden cases

New: `json_derive/keys`, `json_derive/lenient`, `json_derive/absent_option`, `annotations/json_bad`.
Changed: `annotations/bad.out`, two lines: the unknown-annotation message lists `@json`, and the
`@default` hint for a record field now says `option.Option[T]` instead of "a list of at most one item".

## Other changes

- `tests/spec_identity.py` compares annotation programs' diagnostics with a build from before spec 064;
  it now skips programs using `@json` and masks the two reworded E0329 texts, as specs 066, 068 and 074
  extended it for theirs.
- `std/json.vo`: `from_json_lenient`'s doc example is `from_json`'s (std.json declares no record to show
  the difference with); the guide (`site/docs/guide/standard-library.md`) has the full example.

## Not done

- ARM64 and RISC-V runs under qemu were not made (no platform-specific code changed).
- The gate was not run.

## Long tests (run 2026-12-09, after the feedback batch, over specs 084–093 together)

- `make test`: passes, after three fixes the batch run found (commits `39589e14`, `117cda08`): std.bytes'
  base64url back on builtins (spec 088 had made token-authenticated requests 16 µs slower), recordings'
  fingerprints, and `migrate.py`/`spec_identity.py` following spec 093's R0009 message.
- Instrumented build (ASan, UBSan): 1,652 of 1,652 golden cases, no report.
- GC stress at interval 1: 1,652 of 1,652 (`run/oom_small` timed out once under the parallel load, passes
  alone in 25 s; untouched by the batch).
- ARM64 and RISC-V under qemu: all golden cases (`crypto/password` and `image/fit_sizes` timed out once under
  load, pass alone on both).
- The gate was not run.
