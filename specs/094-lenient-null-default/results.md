# Results: A lenient read takes `null` as absent

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

`from_record` (`src/json_derive.c`) skips, under `from_json_lenient`, a key whose value is `null` when
its field has `@default`; the pass that fills fields not given then gives the default. Three lines.

| Criterion | Result |
|---|---|
| SC-001 | `json_derive/lenient_null_default`: an HN-shaped record with `@default("")` text fields, a `@default([])` list and an `Option` reads `{"url": null, ...}` as `""`, `[]` and `none` leniently, at depth too; the strict read still lists `url: expected string, got null; ...`. Failed before the change. |
| Scenarios 3–5 | `null` for a field without default stays `id: expected integer, got null` in both reads; a `null` list element stays `items[0]: expected object, got null`. |
| SC-002 | All 1,653 golden cases and 418 step cases pass; `json_derive` under GC stress at interval 1. |

Documentation: `from_json_lenient`'s doc comment (line count kept), the guide's std.json paragraph,
spec 084's contract, CHANGELOG. The reference is unchanged (budget). Numbers sent as text: declined
(finding 13).

Long tests (run 2026-12-10, over specs 094 and 095 together): `make test` passes; the instrumented build (ASan, UBSan) 1,654 of 1,654 with no report; GC stress at interval 1, ARM64 and RISC-V under qemu all pass (`run/oom_small` under stress, `crypto/password`, `image/fit_clean` and `image/fit_sizes` under qemu timed out under the parallel load and pass alone).
