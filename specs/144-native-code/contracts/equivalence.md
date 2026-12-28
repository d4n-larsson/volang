# Contract: native code behaves like the interpreter

No user-facing interface is added. The contract is `specs/125-faster-interpreter/contracts/equivalence.md`,
with the same source built with `NATIVE=0` as the reference. Its exceptions stand: memory figures, and the
step at which time runs out. Recursion depth isn't an exception here: R0005 fires at the same call.

## Rules for generated code

1. **Hand over before the first effect.** A sequence that may hand its instruction to the interpreter does
   so before it has written a slot, a frame, the heap or the step count. The interpreter then runs the
   whole instruction. A sequence that has counted a step takes it back first.
2. **No errors of its own.** Generated code never raises. It hands over, or it calls a helper that raises
   through the same runtime function as the interpreter's handler, after the frame, the stack end and the
   step count have been written.
3. **Slots are current.** After each instruction, every slot holds what the interpreter would have there.
4. **Steps** are counted at the same instructions. The 65,536th is always the interpreter's.
5. **Calls and returns** keep the frames the interpreter would have. A return from the frame that
   `vm_run` was entered with is the interpreter's.
6. **No watching.** With `--trace`, `--coverage` or `--mutate` nothing is generated.

## Safety

7. No mapping is ever writable and executable.
8. An address in generated code is a slot of the running or the called frame, an object reached through a
   slot, a global of the runtime, or generated code. List indexes are compared with the length, unsigned,
   before use.
9. When executable memory is refused, the program runs in the interpreter, with the same output and exit
   status, and nothing is reported.

## How it is checked

| Rule | Check |
|---|---|
| 1–6 | the golden suite; `diff_engines.py` native against `NATIVE=0`, 10,000 programs, plain and `--stress` |
| 1, 4 | for each instruction that can hand over, a golden case that makes it: overflow, range, division by zero, a full stack |
| 3 | `tests/run.sh --stress 1`; `tests/gc_faults.py` still notices every fault |
| 7 | a test reads `/proc/PID/maps` of a running program |
| 8 | the encoder's self-test (research R6) |
| 9 | the `run` cases under `PR_SET_MDWE` |
