# Implementation Plan: `vo fmt` breaks groups that hold a block function literal

**Branch**: `095-fmt-block-lambdas` | **Date**: 2026-12-10 | **Spec**: [spec.md](spec.md)

## Summary

Every group (`N_CALL`, `N_CALL_VALUE`, `N_LIST`, `N_NEW_RECORD`) asks `fm_wrapped(n)` whether to write
its items one per line. `fm_wrapped` also answers 1 when an item before the last spans lines: a
function literal written with a block (the condition `fm_lambda` uses to choose `=>`), or a call, list,
record or `try` with such an item anywhere in it (`fm_spans`). The rest of the formatter is unchanged:
`fm_items` already writes a block literal's body one level deeper than its item.

**FR-002 without a change to `fm_pick`** (research): after FR-001, the lines a group writes after a
body are its closing lines or lines starting another group, which `fm_pick` already considers.
Scanning every line of a group's span instead would also see the body's own lines, so an unbreakable
long line in a handler (a long string) would break `concurrent_map(xs, 2, fn(u) {` apart, changing
canonical files. Not done.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One rule: an item that spans lines, before the last, puts the group one item per line. | Pass |
| II. Machine-readable feedback | No diagnostics change. | Pass |
| III. Determinism | Output depends on the tree only; idempotent (tested). | Pass |
| IV. Test-first | `fmt/block_lambda_items` first, failing. | Pass |
| V. Minimal surface | No option; one canonical form. | Pass |
| VI. Backend services | Records of handlers (std.security, std.web) format readably. | Pass |

## Project Structure

`src/fmt.c` (`fm_spans`, `fm_wrapped`), `tests/cases/fmt/block_lambda_items.*`,
`examples/secure-notes/src/store.vo` (formatted), CHANGELOG.

## Complexity Tracking

None. ponytail: `fm_spans` follows calls, lists, records and `try` only; a block literal deeper in
another expression (an operand, a field access on a call) is not seen, and its group keeps today's
layout.
