# Contract: the faster engine behaves like the baseline

This spec adds no user-facing interface. The only contract is equivalence with the baseline binary,
`build-base/vo`, built from the commit before this spec's first engine change (research R8).

The rules are those of `specs/004-bytecode-compiler/contracts/equivalence.md`, with the baseline
binary as the reference instead of the tree walker:
- evaluation order;
- statements;
- frames, effects and generics;
- runtime error spans;
- R0005.

## Observable equality

For every program, input, argument list and environment:
- stdout, stderr and the exit status are byte-identical;
- `vo test`'s human and `--json` reports are byte-identical;
- `--trace` files are byte-identical;
- a recording made with either binary replays the same on both;
- a runtime error report lists the same locals with the same values, and the same `at` lines.

**Exceptions**, as in spec 004:
- **Memory figures:** `--mem-stats` and R0006's `in_use` may differ, and stay deterministic.
- **Timing:** with `--timeout`, the step at which time runs out depends on the clock.
- **Recursion depth:** R0005 may fire deeper. It never fires shallower.
  - The value stack grew from 32 to 40 MiB with `map`, `filter` and `fold` running in the VM.
  - Recursion only through those callbacks used to stop on the native stack. It now stops on the value
    stack, deeper than before.
  - In a cycle of two calls, which of the two no longer fits can change. So can the frame at the top of
    the report, as in `run/reentry_all`, `reentry_any` and `reentry_filter`, and the trace's frames
    shift by one.

## Rules this spec adds

- **Steps:**
  - A step is still counted for each call and each loop iteration, at the same nodes.
  - A fused instruction counts exactly the steps its parts did.
- **Fused instructions:**
  - A fused instruction contains at most one part that can raise.
  - Its error uses that part's node, and the locals are those visible at that node.
- **`cur_node`:**
  - Any allocation that can end the program with R0006 reports at the same node as before.
  - If Phase 3 changes how `cur_node` is held (research R5), the node it resolves to is the same.

## How it is checked

- `make test`: every golden case, unchanged.
- `tests/diff_engines.py --oracle build-base/vo --count 2000`, and with `--stress`.
- `tests/run.sh --stress 1`.
- For each fused family: a golden case with an overflow or a range error inside the fused part,
  comparing the report with the baseline.
