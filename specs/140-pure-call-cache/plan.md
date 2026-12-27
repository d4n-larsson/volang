# Implementation Plan: a cache for pure calls

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-27

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | No syntax, no option | Pass |
| II. Feedback | No new code or field | Pass |
| III. Determinism | The table's contents depend only on the calls and the collections, both deterministic. Hits compare whole keys | Pass |
| IV. Test-first | Golden cases for each rule (T2) | Pass |
| V. Minimal surface | One reference sentence is corrected within the budget | Pass |
| VI. Network services | Repeated work in handlers is skipped without anyone finding it first | Pass |
| C rules | Portable C, no assembly, no new dependency | Pass |

## Design

- **R1. Repeatability is decided on compiled code**, after the link pass (`src/pure_calls.c`). There every
  call, builtin and function-value call is an instruction, contracts included. A function is repeatable
  until its code has a function-value call, a builtin that isn't, or a call of a function that isn't. The scan
  repeats until nothing changes. Rejected: the checker's effect sets alone (the prototype's bug), and a
  call-graph structure (it would sit in memory the collector scans).
- **R2. The builtin table** is two lists of ids in `src/rt_call.c`, for repeatable and not. Static assertions
  check that together they are exactly 1 to `B_LAST` and share none, so a new builtin doesn't compile until it is listed.
  Builtins that call a function value (`map`, `sort_by`, …) are not repeatable.
- **R3. The entry** is one cache line: function, cost, result, four argument words. The table grows from 1,024 to
  65,536 of them (D6) in the code region, which is mapped on first touch and never scanned.
- **R4. (Dropped with strings, SC-006.)** An entry with a string was valid only while no collection had
  happened since it was stored. That worked, and is what spec 141 can start from.
- **R5. The frame carries the entry's index** in the unused upper half of `rdst`. The return stores without
  hashing again, and a frame made another way (a callback, `main`) carries none and stores nothing. The
  frame doesn't grow, so R0005 is never shallower.
- **R6. Two instructions**: `CALL_PURE` replaces `CALL_FAST` at calls of a cached function and turns itself back
  into it when the budget is gone. `RET_PURE` replaces `RET` in the function.
- **R7. The two instructions jump into no other handler**, and `vm_run` keeps no local whose address is
  taken. Either one made every plain call about 5% slower, by the code gcc then gave `CALL_FAST` and `RET`
  (results.md).

## Tasks

- [x] T1 Speed programs: `calls.vo` in `tests/speed/vm`, whose calls never repeat, takes `fib`'s place among the VM-bound (FR-006)
- [x] T2 Golden cases (FR-007)
- [x] T3 The builtin table (R2) and `src/pure_calls.c` (R1)
- [x] T4 The instructions, the table and the budget (R3–R7)
- [x] T5 The profile build reports hits and misses per function
- [x] T6 Measure: SC-001 to SC-003, SC-005, SC-006 (strings dropped)
- [x] T7 `make test`, `diff_engines.py`, stress at 64 and 1, the instrumented build, ARM64, RISC-V (SC-004)
- [x] T8 Reference, guide, `equivalence.md`, CHANGELOG, roadmap, `results.md`
