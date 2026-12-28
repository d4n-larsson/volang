# Feature Specification: native code for the functions a program runs

**Feature Branch**: `144-native-code`

**Created**: 2026-12-28

**Status**: Planned. D1–D8 were accepted on 2026-12-28. A prototype was built and measured (below);
nothing is in `src/`.

**Input**: the gap list against larger languages, 2026-12-28: "start with speed: native code or a JIT".
Spec 125 took the interpreter as far as it goes and measured what is left: call-heavy code about 5× behind
Java and 10× behind Rust, and a loop "at the floor of a VM whose locals live in memory". The roadmap kept
native code out of scope "until that becomes the bottleneck"; this spec would lift that.

How it serves Principle VI: handlers written as plain loops and calls cost less to operate, with no change
to the program. It does nothing for time spent in the runtime's C (maps, sorting, JSON, SQLite, TLS), nor
for time spent waiting.

## What the prototype showed

`prototype/native-x86-64.patch` (625 lines in `src/jit.c`, x86-64 only, throwaway: no error handling and
fixed-size tables). CPU ms, minimum of 21 runs in alternating order, pinned to the fast cores, on a machine
with a load average of 7–8:

| Program | Interpreter | Native | Speedup |
|---|---|---|---|
| `text_scan` | 395 | 126 | 3.13× |
| `calls` | 464 | 164 | 2.84× |
| `int_loop` | 559 | 197 | 2.84× (2.1× in other rounds) |
| `records` | 518 | 261 | 1.99× |
| `list_work` | 488 | 377 | 1.29× |
| `closures_generics` | 380 | 352 | 1.08× |
| `map_count` | three rounds | | 1.03×, 1.07×, 1.05× |
| `str_build` | three rounds | | 0.95×, 1.13×, 0.94×: no difference (research R1) |
| geometric mean, the first six (VM-bound) | | | 2.0× (1.9× in an earlier round) |

`fib` isn't listed: since spec 140 it measures remembered results, not calls. Beside Rust and Java, minimum
of 25 runs, all four in turn (Java's figure includes its start):

| Program | Interpreter | Native | Rust (`rustc -O`, checked arithmetic) | Java 25 |
|---|---|---|---|---|
| `calls` | 422 | 153 | 69 | 90 |
| `int_loop` | 403 | 190 | 121 | 174 |

So calls go from 6× to 2.2× behind Rust, and from 4.7× to 1.7× behind Java.

**Behaviour.** Compared with the interpreter build:
- the golden suite: 1,777 passed, 0 failed, runtime error reports with their locals and traces included;
- `diff_engines.py` against the interpreter: 7,000 programs, 0 disagreements, 447 of them ending in a
  runtime error;
- `tests/run.sh --stress 64` on `run`, `tasks` and `test`: 268 passed, 0 failed. This says less than it
  seems to: the inline field read left out the stress build's check that the record is alive (research R6).

Not run: the rest of the stress suite, interval 1, the instrumented build, the other Python suites, servers
under load, record and replay beyond what the golden cases cover.

**Start.** `vo test` on `examples/helpdesk` with no test selected, minimum of 60: 2.8 ms before, 3.0 ms
after (medians 3.05 and 3.47).

**Executable memory refused** (`PR_SET_MDWE`): the program runs in the interpreter, with the right output.

**What it taught:**
- **Leaving native code costs about 20 ns.** The first version went back to the interpreter for the
  instructions it didn't know, and `map_count` ran at 0.66×. Every instruction that a normal program
  repeats must run natively or call the runtime directly.
- **Writing values through is cheap enough.** Keeping every slot in memory current costs stores, but the
  loop no longer waits for its own stores to come back.
- **A smaller frame isn't worth it.** Leaving two of the frame's eight fields out gave `calls` 13% at most
  and the others nothing beyond the noise, and error reports read those fields.

## Decisions (accepted 2026-12-28)

- **D1. Generated in memory when the program starts, not ahead of time.** `vo run`, `vo test` and
  `vo build` all get it from one place, after `compile_program`. An executable from `vo build` holds the
  toolchain and the source, so it needs nothing new. Ahead-of-time output would need an object format and
  a linker in the toolchain (it can't assume the user has a C compiler), would make `--base` for another
  architecture a cross-compiler, and would still need everything below.
- **D2. A template compiler from the bytecode, not an optimizer.** Each bytecode instruction becomes a
  fixed sequence. The most used slots of a function, loops weighted, live in registers. No profiling, no
  speculation, no inlining, no reordering: what runs stays a function of the source, which Principle III
  needs. An optimizing compiler is what the rest of the distance to Rust would take, and isn't proposed.
- **D3. The interpreter stays, and is the specification.** Native code uses the interpreter's frames, and
  each value is written to its slot when it is made. Whatever is unusual (an overflow, an index out of
  range, a full stack, the 65,536th step) is given to the interpreter as an instruction not yet begun,
  so the error is raised by the code that raises it today. This is why the reports came out identical.
  The collector finds everything in the slots and never needs to know about registers.
- **D4. Interpreter only** with `--trace`, `--coverage` and `--mutate`, and wherever memory can't be made
  executable (systemd's `MemoryDenyWriteExecute`, some SELinux policies). The program runs as today, only
  slower, with no message: a message would make output depend on the host.
- **D5. Never writable and executable at once.** The code is written, then the mapping is made read and
  execute before the program starts, and never changes. That needs one more system call, `mprotect`,
  and `docs/security.md` changes: S3 lists the system calls, and S4 gets the new risk, that a wrong
  instruction sequence is a memory-safety bug where a wrong bytecode handler was a C bug the sanitizers
  could see. Workers and tasks are forked after this, so they share the pages.
- **D6. x86-64 first, then ARM64. RISC-V keeps the interpreter** until someone needs more. The instruction
  selection is shared, and an architecture adds its encoder. The output is the same either way (D3), so
  the promise in `docs/stability.md` holds.
- **D7. An amendment to the constitution.** It says hand-written assembly is allowed only in the platform
  layer. Machine code emitted by C isn't assembly by the letter, but is by the spirit. Version 1.9.0: encoders
  are C, one file per architecture, at most 800 lines, and every emitted sequence has a golden case that
  runs it.
- **D8. Nothing for the user to set.** No option, no documentation beyond the changelog and the security
  model. The tests need to force the interpreter, which a build does (`NATIVE=0`), as `STRESS=1` does.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - The same program runs faster, unchanged (Priority: P1)

Someone with a CPU-heavy handler upgrades vo. It takes about half the time. Its output, errors, recordings
and `vo.effects` are identical.

**Independent Test**: `tests/speed.py --vm --baseline build-base/vo` shows the targets below, and the full
suite passes with no expected output changed.

**Acceptance Scenarios**:

1. **Given** `calls.vo`, **when** it runs on the new build, **then** it takes at most 40% of the time.
2. **Given** a program that overflows deep in a call chain, **when** it runs on both builds, **then** the
   reports are byte-identical.
3. **Given** a recording from the interpreter build, **when** the native build replays it, **then** the
   output is the same, and the other way round.

### User Story 2 - It still runs where executable memory is refused (Priority: P1)

A service runs under systemd with `MemoryDenyWriteExecute=yes`. It starts and behaves as before.

**Independent Test**: run the golden `run` cases under `prctl(PR_SET_MDWE)`, which makes the kernel refuse
to turn memory executable (Linux 6.3 and later; skipped with a message on an older one).

### Edge Cases

- **A builtin that calls back** (`sort_by`) enters native code again from inside a runtime call.
- **`--timeout` in a loop with no calls** fires within today's tolerance: steps are still counted.
- **R0005** fires at the same depth: the frames are the same.
- **A function too large for the tables** runs in the interpreter, and native code can still call it.
- **A handler's runtime error in a server** leaves native code by the same jump that leaves the
  interpreter, and the next request runs normally.

## Requirements *(mandatory)*

- **FR-001**: Behaviour is identical to the interpreter's, by the contract of spec 125 (D1 there).
- **FR-002**: The full suite, the instrumented build and the stress suites at intervals 64 and 1 pass on
  the native build, and the golden suite passes on the interpreter-only build too.
- **FR-003**: `diff_engines.py` compares native against interpreter-only on 10,000 generated programs, and
  runs in `make gate`.
- **FR-004**: No mapping is ever writable and executable (D5), checked by a test that reads
  `/proc/self/maps` of a running program.
- **FR-005**: `docs/security.md`, the constitution (D7), the roadmap's "Out of scope" and the changelog
  change with it.

## Success Criteria *(mandatory)*

- **SC-001**: x86-64, VM-bound geometric mean at least 1.9×, and `calls` at least 2.5×.
- **SC-002**: No speed program slower than the interpreter beyond the noise. An early figure of 0.89× for
  `str_build` came from timing the interpreter first in every round; it doesn't reproduce (research R1).
- **SC-003**: ARM64, on real hardware, VM-bound geometric mean at least 1.7×. This is a guess: nothing was
  measured there. Under qemu only correctness can be checked.
- **SC-004**: `examples/helpdesk` starts at most 0.5 ms later than today.
- **SC-005**: The executable grows by at most 100 KB.

## Assumptions

- The figures come from a loaded laptop with a power-saving governor. The plan measures again.
- No program in hand is known to be limited by the interpreter. The expected gain for a real service has
  not been measured, and services that mostly call SQLite, TLS or JSON will see little.
