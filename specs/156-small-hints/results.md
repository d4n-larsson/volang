# Results: four small things in an agent's way (2027-01-01)

| | Result | How it was checked |
|---|---|---|
| FR-001 | met | `tests/cases/spec/status_held_back`, `_json`, `_one`; three older roll-up cases gained the line |
| FR-002 | met | `tests/cases/test/unreachable_branch`; `constant_check` and `const_operands` are unchanged |
| FR-003 | met | `tests/cases/lambda_types/discard_param`, `discard_param_error`, `discard_param_unused`, `fmt/discard_param`; the trace by hand |
| FR-004 | met | `tests/cases/parse/discard_param_named` |
| FR-005 | met | `tests/ref_examples.py`: 15,199 of 15,200 tokens, as before; each addition was paid for in the same paragraph |
| SC-001 | met | every part of `make test` (the first run stopped at three expectations that still had the W0603 of `expect(false)`; after updating them, those scripts and the parts after them were run by themselves); vodling, svorm, voke, vopodium, voledger, vorelay, veamo and kvitter check as with 0.47.0 |

In vodling, whose notes started this, the report now reads `unproven tick ...` and `held back by tick/speed` below it when that
test is missing.

The tree-sitter grammar takes `_` as a parameter too. The Vim and VS Code grammars colour by word and needed nothing.

What the same notes asked for and this doesn't do: a faster `any` (and its siblings), a profiler, and a number of cases or a time limit
written on a `prop`. Those need specs of their own.
