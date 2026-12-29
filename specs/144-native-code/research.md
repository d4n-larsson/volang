# Research: native code

Read against the tree at `01d6e2a5` (vo 0.45.0) and the prototype in `prototype/`. Each item is a decision
with its reason and what was weighed against it.

## R1. `str_build` isn't slower, and what that says about measuring

The first table had `str_build` at 0.89×. The script behind it timed the interpreter first in every round,
the bias spec 125 found in its own harness. With the order alternating, minimum of 21 runs:

| Round | Interpreter | The same binary again | Native |
|---|---|---|---|
| 1 | 377 | 389 (0.97×) | 397 (0.95×) |
| 2 | 566 | 516 (1.10×) | 499 (1.13×) |
| 3 | 511 | 510 (1.00×) | 542 (0.94×) |

A build with the generator compiled in but switched off measured 0.99×, so code placement isn't visible
either.

**Decision:** nothing to fix. Speed claims come from `speed.py --vm`, which alternates. A difference under
10% is judged over three separate rounds beside a copy of the same binary, and only a difference larger than
that copy shows in all three counts.

**Consequence:** the gate's 5% limit per program can fail on noise here. R9 adds a check that doesn't depend
on time.

## R2. When code is generated

**Decision:** every function, once, at the end of `compile_program`, before the program starts.

- Helpdesk, with the standard library it imports, takes 0.2–0.4 ms. SC-004 allows 0.5.
- Request workers and tasks are forked later, so they share the pages.
- The mapping can then be made executable once and never touched again (R3).

Rejected: generating a function when it has run often. It saves part of that 0.3 ms, and costs counters in
the interpreter, a second mapping of the same pages or `mprotect` during the run, and a copy per worker.

## R3. Executable memory

**Decision:** map read and write, generate, `mprotect` to read and execute. Only when that succeeds are the
entry handlers written into the bytecode. If either call fails, the bytecode is untouched and the
interpreter runs it.

- Checked with the prototype: no mapping of the running program was writable and executable, and under
  `prctl(PR_SET_MDWE, PR_MDWE_REFUSE_EXEC_GAIN)` the program ran in the interpreter with the right output.
  An earlier version that ignored the failure crashed there, so the test can fail.
- `PR_SET_MDWE` is inherited by child processes, so a Python test can set it before starting `vo`. It
  needs Linux 6.3.
- ARM64 has separate instruction and data caches: `__builtin___clear_cache` after writing, from libgcc,
  which is linked already. x86-64 needs nothing.
- `mprotect` is the 64th system call (the security page still said 43): 10 on x86-64, 226 on ARM64.

## R4. What runs where

The cost of leaving native code and coming back, about 20 ns, decides this: `map_count` with three such
instructions per iteration ran at 0.66×.

**Decision:** three kinds of instruction.

1. **Inline**: integer and float arithmetic, comparisons, jumps, loop steps, fields, list elements, `len`,
   variant tags and payloads, direct calls, returns, and comparing a `str` with a literal when the pointer,
   the length or a single byte decides it.
2. **A call to the runtime** through a C helper: builtins, `push`, maps, building records, lists and
   variants, joining strings, collections, comparisons on an `ordered` type parameter, closures, function
   values, and the first and next call of `map`, `filter` and `fold`.
3. **The interpreter**: whatever is left, as an instruction not yet begun. At first that is remembered
   calls while they have credit, generic calls, calls of function values and `try`. The prototype left more
   there (maps being made, variants, collections, closures), which kind 2 takes.

Kind 3 shrinks by measurement: an instruction moves up when a counting build shows it on a speed program or
an example. Generic calls, calls of function values and `try` are expected to, since handlers use them on
every request and the speed programs hardly do.

**Since phase 4:** they have moved. `try` is inline. For the calls a helper makes the frame, and native code
goes on in the callee. `push` is inline unless the list must grow. `map`, `filter` and `fold` call again in
the frame their callee just returned from, where only the parameters change. Left to the interpreter are
remembered calls while they have credit, and calls with over 32 parameters.

## R5. Registers, and why the slots stay current

**Decision:** the slots with the most uses, each loop level counting eight times, get the free registers for
the whole function (9 on x86-64). Every write goes to the slot too. After anything that can change slots or
registers (a call, a helper), the registers still needed are loaded again, by an ordinary liveness pass.

- The interpreter, the collector, error reports and recordings read slots, so all of them work unchanged.
- The gain comes from reads: a loop no longer waits for its own store to come back (spec 125, T021).

Rejected: keeping values only in registers and writing them out where needed. It needs a map per
instruction for the collector and for reports, which is the hard part of most JITs and the likeliest
source of silent corruption.

Later, only if measured: leaving out stores to temporaries that nothing can observe.

## R6. What the tests can't see, and how to see it

- **ASan and UBSan don't look inside generated code.** The instrumented build runs the suite twice: with
  native code, for the C around it, and with `NATIVE=0`, so the interpreter keeps the coverage it has now.
- **The stress build's checks are in the interpreter's handlers.** `op_get_field` and `op_call_value` check
  that the object is alive. The prototype's inline field read had no such check, so its stress result
  missed that kind of mistake. **Decision:** in `GC_STRESS_BUILD`, field reads go through a helper that
  checks. `tests/gc_faults.py` must still notice every kind of fault with native code on.
- **A wrong encoding can pass.** A displacement over 127 bytes, a register numbered 8 or above, a constant
  over 32 bits and `r12`/`r13` as a base each change the encoding. **Decision:** the encoder has a
  self-test that emits every form with low and high registers and with small and large operands, and
  compares the bytes with what the assembler produces for the same text. It runs in `make test`.

## R7. Two builtins that need care

- **A builtin that runs vo code** (`sort_by`, `serve`, `with_deadline`) enters native code again below the
  first entry. The saved stack pointer that a bail returns to is a global, so the outer one must be put back.
  - `op_enter` does it when the inner entry returns. The plan had only the builtin helper do it, and that
    was wrong: an ordered collection with its own comparator runs vo code from other helpers too, and two
    golden cases crashed or hung (`ordered/comparators`, `tasks/result_order`).
  - The builtin helper does it as well, since a runtime error in a request handler jumps past `op_enter`.
- **The step count** is in a register while native code runs. It is written before each helper and read
  back after, since the builtin may have run vo code that counted.

## R8. `cur_node`

Interpreter instructions store the source node for reports that have no other way to know it (R0006,
R0009). **Decision:** helpers store it, as the handlers they stand for do. Inline integer comparisons
don't, although `op_eq_int` and the `jeq` family do. Every instruction that allocates or polls sets its own
since bug sweep 2, so nothing should read theirs. To confirm, the interpreter's stores in those handlers
are removed in a trial build and the suite is run: any case that changes means the inline code must store.

## R9. How to know it stays fast

**Decision:** two checks in `make gate`.

- `speed.py --vm --baseline build-base/vo`, as today. `BASE_REV` moves to this spec's last commit at the
  end.
- **A count that isn't a time:** `PROFILE=1` counts how often native code hands over to the interpreter,
  by instruction. The gate fails when a speed program does it more than once per 1,000 steps. This catches
  the most likely regression, a new instruction nobody gave a native form, without depending on load.

The baseline for this spec's own figures is the same source built with `NATIVE=0`.

## R10. ARM64

The same selection and liveness, another encoder: 31 registers, three-operand arithmetic, and `mul` with
`smulh` for the overflow check. Correctness is checked under qemu, as the platform's suite is now.

**Open:** no ARM64 machine is at hand, and CI runs only on x86-64, so SC-003 can't be measured today.
GitHub offers hosted ARM64 runners to public repositories; the job `arm64` in `.github/workflows/gate.yml` uses one.
**Decision:** ARM64 is the last phase and ships only after it has been timed on real hardware. x86-64
doesn't wait for it.

## R11. Files

**Decision:** `src/native.c` holds the liveness, the register choice, the selection and the helpers.
`src/native_x86_64.c` and later `src/native_aarch64.c` hold the encoders, each empty on other architectures
by `#if`, since the Makefile compiles every file in `src/`. An architecture without an encoder gets a
`native_start` that does nothing.
