# Implementation Plan: native code for the functions a program runs

**Branch**: `144-native-code` | **Date**: 2026-12-28 | **Spec**: [spec.md](spec.md)

## Summary

When a program starts, its bytecode is translated once into machine code, which runs on the interpreter's
own frames and gives anything unusual back to it. CPU-heavy vo code should run about twice as fast, with
every observable behaviour unchanged.

A prototype has shown that both halves of that hold on x86-64. The plan is to build it properly, from the
tests outwards: first what would catch a mistake in generated code, then the generator, then speed.

Decisions are in [research.md](research.md) (R1–R11), the behaviour in
[contracts/equivalence.md](contracts/equivalence.md), and the structures in [data-model.md](data-model.md).

## Technical Context

**Language/Version**: C11, freestanding; Python 3 for test scripts

**Primary Dependencies**: none

**Storage**: N/A

**Testing**: the golden suite on both builds; `diff_engines.py` against `NATIVE=0`; GC stress at intervals
64 and 1; fault injection; the instrumented build; a new `tests/native.py`; `make gate` at the end

**Target Platform**: Linux x86-64, then ARM64. RISC-V 64 keeps the interpreter.

**Project Type**: compiler/toolchain (the bytecode engine)

**Performance Goals**: SC-001, 1.9× on the VM-bound geometric mean and 2.5× on `calls`; SC-002, nothing
slower; SC-004, 0.5 ms at start

**Constraints**: byte-identical behaviour; no memory writable and executable; at most 800 lines per encoder;
the executable at most 100 KB larger

**Scale/Scope**: about 700 lines in `src/native.c` and 400–800 per encoder, judged from the prototype's 625
in all; small changes in `src/vm.c`, `src/compile.c`, `src/vo.h`, `src/sys.c` and the Makefile

## Constitution Check

Against version 1.9.0, amended for this spec.

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | No change to the language or the commands. | Pass |
| II. Machine-readable feedback | No output changes. Errors are raised by the code that raises them today. | Pass |
| III. Determinism | No profiling, timing or speculation decides what is generated. Where memory is refused the output is the same, only slower. | Pass |
| IV. Test-first through the CLI | The cases that make each instruction hand over are written first and pass on the interpreter. They can't fail before the generator exists, as the principle asks, because nothing observable changes. Each is shown to catch a deliberately broken sequence instead. | Pass, see Complexity Tracking |
| V. Minimal surface | Nothing user-facing. No reference tokens. | Pass |
| VI. Backend services | Handlers' own code costs less to operate. Little changes for time in SQLite, TLS or JSON, as the spec says. | Pass |
| Generated machine code | The interpreter stays complete; write, then execute; one encoder per architecture within 800 lines; every sequence run by a golden case. | Pass |
| No undefined behaviour in C | The generator writes bytes through `unsigned char *` and `memcpy`-style helpers, not the prototype's unaligned `int *` stores. | Pass |
| Zero warnings; instrumented build | Both, with the limit in research R6. | Pass |
| Three platforms | RISC-V runs the interpreter, with the same output. | Pass |

Re-checked after the design: unchanged.

## Project Structure

### Documentation (this feature)

```text
specs/144-native-code/
├── spec.md
├── plan.md              # this file
├── research.md          # R1–R11
├── data-model.md
├── contracts/equivalence.md
├── quickstart.md
├── prototype/           # the throwaway patch the figures came from
├── results.md           # written during implementation
└── tasks.md             # /speckit-tasks
```

### Source Code (repository root)

```text
src/
├── native.c             # new: liveness, registers, selection, helpers, start
├── native_x86_64.c      # new: the encoder
├── native_aarch64.c     # new, phase 5
├── vm.c                 # op_enter; hand-over counts under VO_PROFILE
├── compile.c            # native_start after pure_calls_link
├── vo.h                 # CompiledFn's fields
└── platform/*.h         # SYS_mprotect
tests/
├── native.py            # new: encoder self-test, memory maps, memory refused
├── cases/run/native_*   # new: one per instruction that can hand over
└── vm_profile.py        # hand-overs per 1,000 steps, with a limit
Makefile                 # NATIVE=0 → build-interp; gate steps
docs/security.md, docs/roadmap.md, CHANGELOG.md
```

**Structure Decision**: selection and helpers are shared; only encoders know an architecture.

## Phases

### Phase 1: what would catch a mistake

1. `make NATIVE=0`, building `build-interp/vo`. Until phase 2 it equals `build/vo`.
2. Golden cases for every instruction that can hand over, with the error at different depths, in loops,
   and in functions with more slots than registers. Their expected output comes from the interpreter.
3. `tests/native.py` with the memory-map and `PR_SET_MDWE` checks.
4. Starting figures in `results.md`, in three rounds.

### Phase 2: the generator, x86-64, complete before fast

1. The encoder with its self-test.
2. Generation, the write-then-execute switch and the fallback.
3. The inline instructions and the helpers of research R4, one group per commit, each with the suite and
   `diff_engines.py`.
4. The trial of research R8.

**Checkpoint:** everything under "Behaviour" and "Safety" in the quickstart passes, whatever the speed.

### Phase 3: speed

1. The hand-over counts. Then generic calls, calls of function values and `try` get native forms, in the
   order the counts on the speed programs and the examples give.
2. The measurements for SC-001, SC-002, SC-004 and SC-005.
3. Requests per second on `examples/helpdesk`, before and after: the first figure for a real service.

**Stop point:** if the VM-bound mean is under 1.7×, report it before going on.

### Phase 4: release on x86-64

1. `docs/security.md`: S3's system call, S4's new risk, and what a refused mapping does.
2. The roadmap's "Out of scope", and the changelog with the measured figures, the real service included.
3. `BASE_REV` moves, the gate gains the hand-over limit, and `make gate` passes.

### Phase 5: ARM64

1. The encoder and its self-test, the cache flush, and the full suite under qemu.
2. Timing on real hardware. Until that is possible, ARM64 stays on the interpreter in releases (research
   R10).

## Risks

| Risk | What limits it |
|---|---|
| A wrong sequence corrupts memory silently | few sequences, a self-test against the assembler, stress at interval 1, 10,000 generated programs |
| A later spec adds an instruction and forgets the native form | it still works, by handing over; the gate's limit shows it |
| The gain doesn't matter to real services | phase 3 measures one before anything is released |

## Complexity Tracking

| Violation | Why Needed | Simpler Alternative Rejected Because |
|---|---|---|
| Two engines run the same bytecode | the interpreter is at its floor (spec 125) | replacing the interpreter would leave no fallback, no RISC-V and no reference to compare with |
| New golden cases that pass before the change | the feature is defined as no observable change | each case is shown to fail against a deliberately broken sequence, recorded in `results.md` |
