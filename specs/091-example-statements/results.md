# Results: Statements before an example's expression

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

`parse_example_only` (`src/parse.c`) now parses statements up to the example line's last `;` outside
brackets, then `EXPR is VALUE` as before; the statements go into the example test's block ahead of the
`expect_eq`. E0605's message names the form. Decided with the user after a critical review: programs
accept the form std's examples already use.

## Measured

| Criterion | Result |
|---|---|
| SC-001 | `doc_examples/statements`: `let b = new Box { n: 2 }; twice(b) is 4` passes, `... is 5` fails naming `twice#2`; three statements before a count; a `;` inside a block and inside a string do not split. `statements_list` lists them; `statements_bad`: `let a = 1;` is E0605, an unknown name in a statement is E0201 at its place in the line. |
| SC-002 | `tests/example_forms.py`: all 562 std examples through the program parser, 112 with statements; 0 failures, 6 known exceptions (below). Before the change: 117 failures. |
| SC-003 | All 1,650 golden cases pass; changed: `doc_examples/form` and `form_json` (E0605's message). |
| SC-004 | Reference 15,200 of 15,200: "after any statements: `let b = ...; f(b) is 4`", paid for by the query section's list of ROLE values (the output shows them). |

## Known exceptions (follow-ups, not this spec's form)

`example_forms.py` lists six std examples the program parser refuses for other reasons:
- 4 in std.bits expect `-9223372036854775808`: the minimum `int` cannot be written as a literal in a
  program (E0105, `-` applied to a literal out of range); `doc_conformance.py` compares the value as text.
- 2 in std.time read `expiring("t", 1000).value_at(999)`: a function-valued field of a call's result
  called with `.name(...)`, which the program parser refuses as a method call (E0110).

Both are differences between std's examples and the language programs get, as finding 9 was; neither is
changed here.

## Deferred (the user's call: long-running tests after the feedback batch)

`make test`; the instrumented build; ARM64 and RISC-V; the gate.
