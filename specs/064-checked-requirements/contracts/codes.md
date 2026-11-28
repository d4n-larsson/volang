# Contract: catalog codes (spec 064)

Each new code gets an entry in `docs/errors.md` with a broken and a fixed example, and at least one
golden case. No existing code changes meaning.

| Code | Name | Exit | Fixable | Trigger |
|---|---|---|---|---|
| E0123 | `unreadable_spec_line` | 65 | sometimes | a line of `vo.spec` that is not a comment, an entry or a budget as contracts/vo-spec.md writes them: no sentence, an ID of the wrong shape, `uses` or `pure` as an ID, a budget with no entry above it or a second budget, a budget that does not parse, an effect parameter in a budget, wrong spacing, a control character, a line over 1,024 bytes, a file over 1 MiB (at 1:1; nothing else is read). The message names the mistake. Fix: the line with its spacing put right. |
| E0124 | `repeated_requirement` | 65 | no | an ID defined a second time in `vo.spec`; a related note points at the first. |
| E0125 | `unknown_requirement` | 65 | sometimes | an ID in `@spec` or in `todo` that `vo.spec` does not define. At the ID. Fix: the closest defined ID, when its distance is at most 2, no other ID is as close and it has the same digits (other digits mean another requirement, not a typo); otherwise the message says to add the requirement to `vo.spec` or correct the ID. |
| E0514 | `outside_budget` | 65 | no | a function annotated with a budgeted requirement uses an effect the budget does not cover. At the function's name; names the requirement, the budget and the effects outside it; related notes at the calls that bring them in (as E0504). Reported by `check`, `build` and `spec status`. |
| T0015 | `no_spec_file` | as a missing input file | no | `vo spec status` on a program with no `vo.spec`. The message says how to start one: a file `vo.spec` beside the entry file with lines `ID sentence`. |

## Changed triggers of existing codes

| Code | Change |
|---|---|
| E0117 | `@spec` is also accepted above a `fn`; the message for other items reads "`@spec` goes on a `fn`, `test` or `prop`, on the line right above it." |
| E0118 | also: the first of two `todo` arguments is not a string literal with the shape of an ID. |
| E0506, E0509 | may point into `vo.spec`: an invalid scope or an unknown effect in a budget. |
| T0011 | also: `vo spec status ENTRY ID` with an ID that `vo.spec` does not define. |
| W0601, R0011 | message and record carry the hole's ID (contracts/vo-spec.md). |
