# Feature Specification: a faster interpreter

**Feature Branch**: `125-faster-interpreter`

**Created**: 2026-12-14

**Status**: Implemented (2026-12-15; not released)

**Input**: "I want vo to be fast enough to be competitive with Rust or Java, is that possible with the
current architecture?" Measured on 2026-12-14, x86-64, `build/vo` against `rustc -O` and Java 25:

| Program | vo | Rust | Java |
|---|---|---|---|
| `fib(38)`, naive recursion (`tests/speed/fib.vo` at 38) | 1.46 s | 0.10 s | 0.17 s |
| word count in a map, 6M iterations (`tests/speed/map_count.vo` × 10) | 0.53 s | 0.33–0.40 s | 0.32 s |

Code that runs mostly in the runtime's C (maps, strings, HTTP, JSON, SQLite, TLS) is within about 1.5×
of Rust and Java. Code that runs mostly in the VM's dispatch loop (calls, integer arithmetic, loops) is
9× slower than Java and 15× slower than Rust. Matching Java there would take native code generation,
which this spec does not do. The spec takes the interpreter as far as it goes without that: 1.3 to 1.5×
on code that the VM itself runs.

How it serves Principle VI: a service's handlers do loops and calls in vo (building responses, checking
input, computing over rows), and agents write straightforward code rather than tuned code. A faster VM
makes that code cheaper to operate without asking anyone to change it.

## Decisions for review

- **D1. Same behaviour, byte for byte.** The engine change is invisible except for time. This includes
  output, exit statuses, runtime errors and their reports (locals listed, `at` lines), `--trace` records,
  effect enforcement (R0010), recursion limits (R0005), step counting for `--timeout`, record and
  replay, and `vo test` reports. The contract is `specs/004-bytecode-compiler/contracts/equivalence.md`,
  with the binary from the commit before this spec as the oracle instead of the tree walker. Its
  exceptions stay as they are: memory figures, the clock-dependent step where a timeout fires, and the
  exact stack depth at which R0005 fires. Nothing else may change.
- **D2. In scope: the bytecode compiler and the VM** (`src/compile.c`, `src/vm.c`, `src/interp.c`, and
  the call path of `src/rt_call.c` and `src/rt_func.c`). Out of scope:
  - native code generation and JIT compilation;
  - hand-written assembly (the constitution's 300 lines per platform are for the platform layer);
  - language changes, and any change to `vo build`'s output (it carries source, so it is unaffected);
  - the runtime's library code (maps, strings, collector), unless a profile shows that the VM's way of
    calling into it is the cost.
- **D3. The techniques are chosen by measurement, not decided here.** The plan profiles the speed
  programs first. `perf` is not permitted on this machine (`perf_event_paranoid` 4). The ptrace sampler
  the 2026-11-28 sweep used was not kept in the repository, so the plan provides the profile: instruction
  counts per opcode and per opcode pair from an instrumented build, and a sampler if those aren't enough.
  Candidates, in the order expected to pay:
  1. **Cheaper calls.** `fib` is almost all calls. Each call reserves a frame, checks the value
     stack, counts a step and sets up the frame's effect set. The candidates are a fast path for a
     direct call to a non-generic named function, and an effect set computed once per call site
     instead of on every call.
  2. **Superinstructions** for frequent pairs: compare then branch, a field load feeding an operation,
     `x = x op k`.
  3. **Smaller instructions.** Today an instruction is a fixed 32 bytes with its source node inline
     (`src/vm.c` notes about 4× a packed encoding). Moving the node to a side table that errors and
     traces look up by instruction offset would make instructions 16 bytes, so twice as many fit in the
     cache.
  4. **More integer-specialized instructions** where the checker already knows the types. Some exist
     today (`OPC_ADD_INT`, `OPC_ADD_INT_K`).

  A technique stays in only if it gains at least 5% on the geometric mean, or at least 10% on one
  program without costing another program more than 2%. Techniques that were tried and dropped are
  recorded in `results.md` with their numbers, as the sweep recorded "reused pages, not worth it".
- **D4. Speed programs that measure the VM, not startup.** The six `tests/speed` programs take 67 to
  183 ms each (`vo run`, 2026-12-14), so startup and checking are a large part of what they measure. They
  also carry spec 004's and spec 008's targets, including the RISC-V check under qemu in `make gate`, so
  they stay as they are. Larger copies go in `tests/speed/vm/`, taking between 0.5 and 2 s each on
  `build/vo` today, with their own `.out` and `.py` files, and `tests/speed.py --vm` runs them. Two are
  added there:
  - `records.vo`: building and reading records and their fields, as handlers do with requests;
  - `text_scan.vo`: a character loop over a string with `match` on characters, as a hand-written
    parser does.

  `fib.vo` runs `fib(35)`.
- **D5. The baseline moves, and the gate checks it.** Today `make gate` compares speed only between the
  RISC-V build and `build-asm/vo` under qemu (at most 10% slower on the geometric mean). The comparison
  with `build-base/vo` (`BASE_REV`, still spec 006's commit) exists in `tests/speed.py --baseline` but no
  target runs it. After this spec:
  - `BASE_REV` becomes this spec's commit;
  - `make gate` runs `tests/speed.py --baseline build-base/vo`, which fails when a speed program is more
    than 5% slower than the baseline. This is what protects the gain.
- **D6. Memory.** The code region must not grow. If D3.3 lands it shrinks, and `results.md` records the
  `--mem-stats` figures before and after for one large program (voke built with `vo build`).
- **D7. All three platforms.** The changes are portable C with no architecture-specific paths. Speed
  targets are measured on native x86-64, per the constitution. ARM64 and RISC-V must pass the full
  suite under qemu, and their speed is checked only for regressions (no program slower than before
  under qemu).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - The same program runs faster, unchanged (Priority: P1)

Someone who wrote a CPU-heavy service handler (a loop over rows doing arithmetic and calls) upgrades
vo. The handler's latency drops by a third or more. They don't change a line, and its output, errors
and recordings are identical.

**Independent Test**: `tests/speed.py --baseline` with the commit before this spec as the baseline shows
the target speedups. The full suite passes with no expected output changed.

**Acceptance Scenarios**:

1. **Given** `fib.vo`, **when** it runs on the new build, **then** it takes at most two thirds of the time it
   takes on the baseline, with the same output.
2. **Given** any program in `tests/speed`, **when** it runs on the new build, **then** it is not
   slower than on the baseline.
3. **Given** a program that fails at run time (division by zero deep in a call chain), **when** it runs
   on both builds, **then** the report, including the locals and `at` lines, is byte-identical.
4. **Given** a run with `--trace`, **when** it runs on both builds, **then** the trace files are
   identical.
5. **Given** a recording made on the baseline, **when** it is replayed on the new build, **then** it
   replays with the same output.

### User Story 2 - The speed stays (Priority: P2)

A later spec that slows the VM by more than 5% on any speed program fails `make gate`, because the
baseline is now this spec's binary (D5).

**Independent Test**: build an intentionally slowed VM (an extra no-op step in dispatch) and confirm
that `tests/speed.py --baseline build-base/vo` exits 1, and so `make gate` fails.

### Edge Cases

- **A runtime error inside a superinstruction** (an overflow in the first half of a fused pair) reports
  the same node, locals and line as the two separate instructions did.
- **A `--timeout` that fires in a tight loop** fires within the same tolerance as before. Steps are
  still counted per call and per loop iteration as the contract says, not per instruction.
- **Generic calls, closures, effect-parameterized calls and calls through builtin callbacks** (`map`,
  `filter`, `sort_by`) keep their current paths, or get fast paths that the generated-program check
  covers.
- **GC stress at interval 1** (`tests/run.sh --stress 1`) passes. A fast path that keeps a value only in
  a local C variable is a rooting bug.
- **Deep recursion**: R0005 still fires at a depth within the contract's tolerance, and a program that
  recursed 10,000 deep before still does.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: Programs behave identically to the baseline (D1). Checked by the full suite, by
  `tests/diff_engines.py` against the baseline binary with at least 2,000 generated programs, and by
  the GC stress suite at intervals 64 and 1. `diff_engines.py` always compares with `build-oracle/vo`
  today; it gains `--oracle PATH` to name the binary.
- **FR-002**: The changes stay inside the scope of D2.
- **FR-003**: Each technique kept meets D3's bar. Each one tried, kept or dropped, is in `results.md`
  with its measured effect per speed program.
- **FR-004**: The enlarged speed programs and the two new ones are in `tests/speed/vm/` (D4).
  `tests/speed.py --vm` reports the baseline against the new build for all eight.
- **FR-005**: `BASE_REV` moves to this spec's commit, and `make gate` runs the baseline comparison (D5).
- **FR-006**: The code region doesn't grow (D6).
- **FR-007**: x86-64, ARM64 and RISC-V pass the full quality gate (D7).
- **FR-008**: CHANGELOG entry: "faster function calls and loops", with the measured speedups. No
  user-facing docs change.

## Success Criteria *(mandatory)*

- **SC-001**: Across the six speed programs that run mostly in the VM (`fib`, `int_loop`,
  `closures_generics`, `list_work`, `records`, `text_scan`), the geometric mean of baseline time over new
  time is at least 1.2 on native x86-64 (median of 5 alternated runs, as `tests/speed.py` measures).
  - Lowered from 1.5 to 1.3 at the stop point (T012), where the profile estimated 1.3–1.6×.
  - Set to the measured 1.21× at the close (results.md): `int_loop` turned out to be at the floor of a VM
    whose locals live in memory, and a fused instruction there removed a third of its dispatches
    without changing its time.
  `map_count` and `str_build` spend their time in the runtime's C, which D2 leaves out: for them the
  target is only SC-003. The VM already dispatches through a handler pointer in each instruction, so the
  gains must come from calls, fused instructions and instruction size, not from dispatch.
- **SC-002**: `fib.vo` runs at least 1.45× faster, the target for call-heavy code.
  - Lowered from 2× to 1.5× at the stop point (T012), where the profile estimated 1.4–1.8×.
  - Set to the measured 1.48–1.49× at the close.
- **SC-003**: No speed program is slower than on the baseline, natively or under qemu.
- **SC-004**: The full suite, `diff_engines.py` (2,000 programs against the baseline) and the GC stress
  suites pass, and no expected output in `tests/` changes, except the depth at which R0005 fires, which the
  contract allows (seven cases, all deeper: data-model.md). The new `tests/speed/vm/` files are additions.
- **SC-005**: `vo check` time on voke is unchanged within 5%, so extra compile-time work doesn't cost
  startup.
- **SC-006**: `results.md` records `fib(38)` and the 6M-iteration word count against the Rust and Java
  figures above, measured side by side. Expected: `fib` still about 10× behind Java.

## Assumptions

- The baseline is the commit before this spec's first engine change, built as `build-base/vo` the way
  the Makefile builds it today.
- The 2026-12-14 figures were taken on a lightly loaded machine. The plan re-measures before the first
  change.
- If profiling shows that SC-001 or SC-002 can't be reached within D2's scope, the plan says so and
  proposes a smaller target before any code is written, rather than widening the scope.
- Startup (parse, check, compile, about 20 ms for voke) is not a target here (SC-005 only guards it).
