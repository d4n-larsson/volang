# Data Model: Queries and edits see the names in examples

Nothing is stored. Added to what spec 066 derives:

## Reading mode (per check of a program)

| Mode | When | Examples | Their diagnostics |
|---|---|---|---|
| off | `vo check`, `vo run`, `vo build`, `vo fmt` | not read | none exist |
| loud | `vo test` | tests | reported (spec 066) |
| quiet | the reference log is on and the run is not `vo test`: `vo query`, `vo impact`, `vo edit`, `vo doc ENTRY NAME` | tests in the log only | dropped |

## Example span (quiet mode)

| Field | Value |
|---|---|
| file, start, end | the text of one example line, as spec 066 parses it |
| unread | set when an error diagnostic positioned in the span was dropped |

State: *read* (it parsed and checked: its names and expressions are in the reference log, its test
node is among its file's items) or *unread* (removed from the log and from the items after the check).

## Reference in an example

A reference log entry like any other: target, role, the node (positioned in the comment), and the item
it is in, which is the example's test node. Printed with `in` as `example "ITEM#N"`.

## Unread line note

Diagnostic W0604 `example_not_read`, severity warning, at the span of an unread example line of the
edited text; no fix. Made by `vo edit` only.
