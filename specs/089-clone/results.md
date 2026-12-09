# Results: An independent copy of a value

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

`clone(v: T) -> T` is a builtin (id 138), typed in the checker with the expected type passed on, and
run by `rt_clone` in `src/interp.c`: a walk by static type like `values_equal`'s that builds new records,
lists, maps (keys cloned too: a record key's fields can be set), ordered collections (`coll_clone` in
`src/rt_coll.c`, same comparison function) and variants with a payload; scalars, text, bytes and
functions are returned as they are, and handles keep naming the same resource. Chosen with the user
instead of the finding's `new T { ..s, f: v }` after the review recorded in the spec.

## Measured

| Criterion | Result |
|---|---|
| SC-001 the finding's case | `clone/records`: veamo's 9-field `with_text` in two lines; nested record and list of the clone are its own. `clone/collections`: veamo's test bug (a record from a list changed through a clone) leaves the list's element unchanged. |
| SC-002 independence | `tests/clone_check.py`: 1,000 generated nested values (records, lists, maps, maps of lists, lists of records, Option), one change each at a different depth: the original always equals its saved clone and the changed clone differs. Under GC stress (interval 1): 100 values, 0 failures; `tests/cases/clone` passes (the cycle case at interval 64, as `json_derive/deep`). |
| SC-003 nothing else changes | All 1,637 golden cases pass; `make quick AREA=match` and `docs` pass. Changed: `doc/all`, `doc/all_json` (the new builtin and the item count). |
| SC-004 reference | 15,200 of 15,200: the builtin row and "`clone(r)` copies one" in the record paragraph, paid for by dropping the package bullet's `--update`/`--outdated`/`--repair` sentence (the CLI synopsis lists them, E0709 explains repair), the doc-comment sentence's `vo doc --json` aside and the item list, and one word. |

## Found while implementing

A plain `check_stack` per level let a cyclic value fill the C root stack before the native stack ran
out: "T0003 internal error: the C root stack is full". The walk now uses `rt_render.c`'s guard (native
stack margin, root stack margin, a depth of 50,000) and raises R0005 (`clone/cycle`).

## Deferred (the user's call: long-running tests after the feedback batch)

`make test`; the instrumented build; ARM64 and RISC-V; the gate.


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
