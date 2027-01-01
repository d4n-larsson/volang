# Feature Specification: any and all as fast as filter

**Created**: 2027-01-01

**Status**: Implemented (2027-01-01), see [results.md](results.md)

**Input**: the notes of the agent that built vodling, point 2: "`any(xs, fn(v) => v > 0)` is far slower than the loop it replaces. Run over
four lists of 1156 numbers in each tick, it took half of the program's time. Nothing hints at it: I found it by trying."

Spec 125 made `map`, `filter` and `fold` loops in the VM, and spec 144 made them native code. `any` and `all` were left out of both: each
element still entered the VM anew from C. 10 million calls took 210 ms with them and 50 to 60 ms with the other three.

## Requirements

- **FR-001**: `any` and `all` run as `map`, `filter` and `fold` do, in the interpreter and in native code.
- **FR-002**: nothing else changes: the same results, order of calls, early stop, effects, steps, errors, traces, and the list's length and
  element read afresh before each call.
- **FR-003**: recursion through `any` and `all` may stop at another depth than before (R0005), as spec 125 allowed for the other three.

## Success Criteria

- **SC-001**: `any` and `all` over a list take no more than 1.2 times what `filter` takes with the same function when it keeps nothing.
- **SC-002**: no program of `tests/speed/vm` is more than 2% slower.

## Out of scope

- `sort_by` and `map_err` still call from C. `map_err` calls once; `sort_by` also sorts. When a program is held up by it.
- Putting the function's code into the loop (inlining), which would bring all five near a written loop.
