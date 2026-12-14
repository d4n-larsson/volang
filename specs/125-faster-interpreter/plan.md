# Implementation Plan: a faster interpreter

**Branch**: `125-faster-interpreter` | **Date**: 2026-12-14 | **Spec**: [spec.md](spec.md)

## Summary

The goal is to make code that runs in vo's VM (calls, integer arithmetic, loops, fields) 1.5× faster on
the geometric mean of six programs, and `fib` 2× faster, with every observable behaviour unchanged.

The VM already has direct-threaded dispatch, an inline fast call, fused compare-and-branch and
constant-operand arithmetic (research R1). So the remaining gains are in:
1. the cost of a call and a return (R3);
2. pairs of instructions not yet fused, chosen from counts (R4);
3. last and least likely, smaller instructions (R5).

The work starts with measuring tools:
- a profiling build that counts opcodes and pairs;
- larger speed programs in `tests/speed/vm/`;
- a baseline oracle for the generated-program check.

Then the techniques are tried one per commit, each kept only if it clears D3's bar. It ends by moving
the baseline and adding the comparison to `make gate`.

Decisions are in [research.md](research.md) (R1–R10). The behaviour contract is
[contracts/equivalence.md](contracts/equivalence.md). The structures that change are in
[data-model.md](data-model.md).

## Technical Context

**Language/Version**: C11, freestanding (`src/vm.c`, `src/compile.c`, `src/vo.h`); Python 3 for test
scripts

**Primary Dependencies**: none

**Storage**: N/A

**Testing**:
- `make test` per technique;
- `tests/run.sh --stress 1` (GC stress at interval 1);
- `tests/diff_engines.py --oracle build-base/vo --count 2000`, plain and `--stress`;
- the instrumented build (ASan/UBSan) and the AArch64 and RISC-V cross builds at each kept commit;
- `make gate` at the end.

**Target Platform**: Linux x86-64 (speed targets, native), ARM64 and RISC-V 64 (suite and regressions,
under qemu)

**Project Type**: compiler/toolchain (the bytecode engine)

**Performance Goals**:
- SC-001: 1.5× geometric mean over `fib`, `int_loop`, `closures_generics`, `list_work`, `records` and
  `text_scan`;
- SC-002: 2× on `fib`;
- SC-003: no program slower, natively or under qemu.

**Constraints**:
- byte-identical behaviour (D1, contract);
- no assembly and no native code;
- no undefined behaviour: fused arithmetic keeps its explicit overflow checks;
- the code region doesn't grow (D6);
- `vo check` on voke within 5% (SC-005).

**Scale/Scope**:
- `src/vm.c` (1,343 lines) and `src/compile.c` (1,116 lines), with expected growth of 200–400 lines
  between them;
- `tests/speed.py`, `tests/diff_engines.py` and a new `tests/vm_profile.py`;
- eight programs in `tests/speed/vm/`;
- the Makefile's `baseline`, `PROFILE` and `gate`.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | No language or CLI change. Agents keep writing straightforward code, and it gets faster. | Pass |
| II. Machine-readable feedback | No output changes. Error spans, locals and `at` lines are byte-identical (contract). The profiling build's JSON is a developer tool, never in the shipped binary. | Pass |
| III. Determinism | Same output, same step counting (one per call and per loop iteration), same `--timeout` rule. Memory figures may change but stay deterministic, as spec 004 already allows. | Pass |
| IV. Test-first through the CLI | The speed programs and the baseline comparison land first and show the starting figures. Every technique is checked by the full suite and by 2,000 generated programs against the baseline binary. | Pass |
| V. Minimal surface | Nothing user-facing is added. `--vm`, `--oracle` and `PROFILE=1` are test and build options. | Pass |
| VI. Backend services | Handlers' own code (loops, calls, fields) gets cheaper to run, unchanged. | Pass |
| C11, freestanding, no UB | Portable C. Fused integer instructions use the same `__builtin_*_overflow` checks as the separate ones. | Pass |
| Assembly ≤ 300 lines per platform | No assembly. | Pass |
| Zero warnings; instrumented build | Each kept commit builds clean, and the suite passes under ASan/UBSan. | Pass |
| Three platforms | Portable C. The suite runs on all three, and speed regressions are checked under qemu (R9). | Pass |
| Developer scripts not shipped | `tests/vm_profile.py` and the script options are tests only. `VO_PROFILE` code is compiled only in `build-profile`. | Pass |

Re-checked after design: unchanged. The one candidate that could need justification is R3.4 (`vsp`,
`cur_frame` and `steps` kept in locals of `vm_run`). If it is kept, it is entered in Complexity
Tracking with its measured gain.

## Project Structure

### Documentation (this feature)

```text
specs/125-faster-interpreter/
├── spec.md
├── plan.md              # this file
├── research.md          # R1–R10
├── data-model.md        # Instr, Frame, CompiledFn, the profile counts
├── contracts/
│   └── equivalence.md   # what must stay identical, and against which binary
├── quickstart.md        # how to reproduce the figures and checks
├── results.md           # written during implementation: each technique's numbers
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
src/
├── vm.c            # handlers: call/return path, fused handlers, VO_PROFILE counting
├── compile.c       # peephole fusions, the call-link pass after compile_program
└── vo.h            # Instr/Frame/CompiledFn layout, new OPC_* values, CHECK_OFFSET lines
tests/
├── speed/vm/       # new: eight programs at 0.5–2 s, with .out (and .py where the old one has it)
├── speed.py        # --vm
├── diff_engines.py # --oracle PATH
└── vm_profile.py   # new: runs build-profile/vo over the programs, prints top opcodes and pairs
Makefile            # PROFILE=1 → build-profile; baseline rebuilds on a moved BASE_REV; gate step
```

**Structure Decision**: one engine (bytecode compiler plus VM) in place. No new source file in `src/`.

## Phases

### Phase 0: tools and starting figures

1. `tests/speed/vm/`: copies of the six programs at sizes giving 0.5–2 s on `build/vo`, plus `records.vo`
   and `text_scan.vo`. Their outputs are checked against the `.py` versions where one exists.
2. `speed.py --vm`, and `diff_engines.py --oracle PATH` (R7).
3. `make baseline` that follows `BASE_REV` (R8). Move `BASE_REV` to the commit before the first engine
   change, and build it.
4. `make PROFILE=1` and `tests/vm_profile.py` (R2).
5. `results.md`:
   - starting times for the eight programs, the Rust and Java figures for `fib(38)` and the word count
     (SC-006), and voke's `vo check` time;
   - the opcode and pair counts per program;
   - from those, the share of each program spent in calls and returns.
   - **Stop point:** if the counts make SC-001 or SC-002 look out of reach within D2, report that and
     propose a smaller target before writing engine code (spec, Assumptions).

### Phase 1: calls and returns (R3, in order)

1. The callee's `CompiledFn *` linked into `CALL_FAST` (R3.1).
2. Header stores trimmed, after checking each field's readers (R3.2).
3. Zeroing only slots that need it, if the profile shows zeroing is visible (R3.3).
4. Globals in locals, as a prototype on `call_fast` and `ret` first (R3.4).

Each step is one commit, measured and kept or dropped by D3's bar (R10).

### Phase 2: fused instructions (R4)

Pairs are taken from the counts, most frequent first, under the rule that a fusion contains at most one
part that can raise. Each fusion, or each small family such as `ret_add_int` and `ret_sub_int`, is one
commit with its measurements. Error-in-fusion cases are added to `tests/cases/run/` for each family:
overflow in the fused part, and the report's locals and `at` lines.

### Phase 3: instruction size (R5), only if Phase 1 and 2 leave a gap

Tried on a branch at 24 bytes with `cur_node` resolved lazily, measured on the speed programs and on
voke's `vo test`. Kept only by D3's bar. The `--mem-stats` figures before and after go into
`results.md` (D6) either way.

### Phase 4: close

1. `BASE_REV` moves to the last commit (D5). `make gate` gains `speed.py --vm --baseline build-base/vo`.
2. The User Story 2 check: a build slowed on purpose (one extra no-op in `NEXT`) fails that step. This is
   run once and recorded in `results.md`, not committed.
3. The ARM64 and RISC-V regression comparison under qemu (R9).
4. SC-005: voke's `vo check` time.
5. The CHANGELOG entry with the measured speedups (FR-008).
6. `make gate`.

## Complexity Tracking

Nothing at plan time. R3.4 is entered here only if it is kept:

| Violation | Why Needed | Simpler Alternative Rejected Because |
|-----------|------------|-------------------------------------|
| (R3.4, if kept) VM globals cached in locals, written back before every call out | its measured gain | — |
