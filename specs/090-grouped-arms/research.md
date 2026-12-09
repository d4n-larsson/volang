# Research: Several cases in one match arm

As of `6e55d342`. Arms are `N_ARM` nodes in the `N_MATCH`'s list (`src/parse.c` `T_MATCH`), each with
one pattern (`a`: a case name or, spec 060, a value), an optional binding (`b`), a body (`c`), the case
index (`d`, set by the checker) and the binding's slot (`e`). The checker (`check_arm`,
`check_value_match` in `src/check.c`) marks each case seen (E0402 on a repeat), reports missing ones
(E0401, fix: one arm per case) and checks each body; the compiler (`cmatch`, `src/compile.c`) emits one
test (`OPC_JTAG_NE` or a value compare) per arm, then its body; `vo fmt` prints each arm
(`src/fmt.c`); `check_structure.c` normalizes arms for structural comparison.

## R1. Representation: one `N_ARM` per pattern, the group's arms sharing the last one's body

**Decision**: the parser turns `case a, b, c { B }` into three consecutive `N_ARM`s: `a` and `b` with no
body (`c` = 0) and a new flag `NF_ARM_JOINED` ("this case runs the next arm's body"), `c` with the body
`B`. Each `N_ARM` keeps its own span (the pattern, and for a joined one the `, ` after it).

**Rationale**: every per-case rule already works on `N_ARM`s: exhaustiveness and repetition (`seen`),
unknown-case suggestions, the query references (`q_note`, so `vo query refs` and `vo edit rename` find a
case in a group), coverage marks (`c_cover`). Only the places that use the body learn about joined arms:
the checker skips checking a missing body and counts the group's termination once; the compiler jumps
from a joined arm's match to the group's body; the formatter prints `case a, ` and goes on.

**Alternatives**: a list of patterns in one `N_ARM` (every per-case loop changes to a nested loop, and
`d`/`e` become per-pattern); sharing one body node among three arms (the body would be checked and
compiled three times: triple diagnostics, slots allocated thrice).

## R2. The binding rule: E0416

A joined arm, or the last arm of a group, that binds a name (`case a(x), b`) is **E0416
grouped_arm_binding**: "`x` would not exist when `b` matched: an arm with several cases binds nothing;
write `case a(x) { ... }` as its own arm." `name(_)` and `name()` (spec 009) bind nothing and are allowed.
Cases with fields (spec 060, `case moved { ... }`) are written with a block that binds the fields by
name, so they cannot be grouped: the parser reads the block as the arm's body, and a joined arm must be a
plain or `(_)` case (anything else after `,` is a syntax error, E0110, naming the expected forms).

## R3. Codegen

Variant/result arms: for a joined arm, `OPC_JTAG_NE` to the next arm (as today), then `c_cover`, then a
forward `OPC_JMP` to the group's body label; the body arm compiles as today, and the group's pending
jumps are patched to its body's start. Value arms (spec 060): the same with `c_value_arm`. No new opcode.

## R4. Formatting

`vo fmt` prints a group on one line, `case a, b, c {`, when it fits the line width (the formatter's
existing limit for expressions), else one case per line after `case`, indented once more, the `{` after
the last. Idempotent. Golden cases without groups are unchanged (no arm becomes a group by formatting:
spec Assumption).

## R5. Tree-sitter

`match_arm` becomes `'case', commaSep1(pattern), optional(binding), body` with the pattern choice as
today (identifier, type identifier, number, string, `name(_)`, `name()`); `make grammars` regenerates the
parser and the hash `tests/grammars.py` compares; the grammar's corpus gains a grouped arm.

## R6. Reference and catalog

Reference `match` rule: "...each case once (E0401 ...; E0402 if repeated); several cases or values may
share an arm, `case a, b { }`, binding nothing (E0416)..." and the statements table row's example. About
15 words: a cut of the same size. Catalog: E0416 with an example (a golden case triggers it). E0402's
and E0401's entries mention groups in one clause each.

## R7. Evidence check after implementation

The 12 groups found (veamo html/view/people/keys/events, vo-postgres link, vositegen main) are rewritten
in test programs of the same shapes (spec SC-002), and veamo's `on_key` shape falls under W0703's limit
(SC-001).
