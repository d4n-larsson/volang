# Results: Several cases in one match arm

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

`case a, b, c { }` in a `match`, for variant and `result` cases that bind nothing and for `int`/`str`
values. The parser makes one `N_ARM` per pattern; all but the last carry `NF_ARM_JOINED` and run the
last one's body. The checker's per-case rules apply unchanged; new are E0416 (a group binds a name) and
group-aware fixes for E0402 (remove only the repeated pattern and its comma). The compiler jumps from a
joined arm's match to the group's body. `vo fmt` prints a group on one line, or one pattern per line
past 100 characters. Finding 7b, a way to ignore a result, was declined with the user; the guide shows
the cleanup pattern instead.

## Measured

| Criterion | Result |
|---|---|
| SC-001 veamo's key handler | `match_groups/key_handler`: 10 ignored keys in one arm, runs, no W0703. |
| SC-002 the shapes found | `match_groups/shapes` (vo-postgres' 6 TCP errors, vositegen's two commands, `ok(_), err(_)`, `some(_), none`), `match_groups/values` (veamo's HTML tags, an `int` group with a constant): all run as written. `vo query refs` and `vo edit rename` find and rename a case inside a group (`refs`, `rename`); `vo query type-at` (the LSP's hover) answers on it. |
| SC-003 nothing else changes | All golden cases pass (1,647); the only changed outputs are `cli/explain_e0401` and `cli/explain_json` (E0401's catalog text gained a clause). `fmt_corpus.py`: 1,652 files idempotent. `grammars.py`: the tree-sitter corpus (2,359 files, the new cases included) parses with no error node; highlight, TextMate and Vim checks pass. `make quick AREA=match` (apply_fixes over the new fixes, lsp, catalog) and `AREA=docs` pass. GC stress at interval 1 over `match_groups` passes. |
| SC-004 reference | 15,199 of 15,200: the `match` rule and table example name groups and E0416, paid for by the query section's T0004/T0005 sentence (the catalog has both) and "All changed files are written, or none" (implied by "no file changes"). |

## Found while implementing

- `check_ok_pattern` read the arm's body position for its fixes; a joined arm has none (a crash until
  fixed: the fix now ends at the pattern).
- Four walkers over match arms (`check_structure.c` three times, `vm.c` locals at a position) assumed a
  body; they skip joined arms.
- A joined arm's binding went out of scope before the shared body, so E0416 came with E0201 and W0201
  cascades; the group's bindings now stay until its body, and E0416 is reported alone.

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
