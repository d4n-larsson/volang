# Results: native code

Figures and checks, by phase. The method for timing is research R1: three rounds, and a surprising figure is
repeated.

## Phase 1: what would catch a mistake

### The cases find broken native code (T009)

A script broke one sequence of the prototype at a time and ran the eight `native_*` cases (and
`tests/native.py` for the last two). Unbroken, the prototype passes all of them. 61 of 63 breakages are caught;
the two others can't be observed.

| Broken | Caught by |
|---|---|
| add: overflow ignored | int |
| subtract: overflow ignored | int |
| multiply: overflow ignored | int |
| add constant: overflow ignored | int |
| subtract constant: overflow ignored | int |
| multiply by constant: overflow ignored | int |
| divide: zero not tested | int (crash), calls (crash) |
| divide: -1 not tested | int (crash) |
| divide: short form for values of 33 bits | values (crash) |
| divide by constant: not rounded towards zero | int, values, slots |
| divide by constant: shift one too small | int, values, slots, steps |
| divide by constant: reciprocal one too small | int, values, slots |
| remainder by constant: quotient given | int, values, slots, calls |
| index: signed compare on reading | index |
| index: the length allowed on reading | index (crash), calls (crash) |
| index: signed compare on writing | index |
| index: the length allowed on writing | index |
| encoder: a constant of 128 to 255 in one byte | values (crash), slots (crash), calls (crash) |
| encoder: a constant under -128 in one byte | values |
| encoder: an offset of 128 to 255 in one byte | int (crash), index (crash), values (crash), slots (crash), calls (crash), steps (crash), steps_calls |
| encoder: a constant over 31 bits cut | int (crash), index (crash), values (crash), slots (crash), calls (crash), stack (crash), steps (crash), steps_calls (crash) |
| jump: < unsigned | values |
| jump: <= as < | values |
| jump: > as >= | values |
| compare: < unsigned | values |
| compare: >= as > | values |
| compare: == as != | values, calls |
| float: subtract as add | values, slots |
| store: the slot not written | int, index (crash), values (crash), slots, calls (crash), stack (crash), steps (crash), steps_calls |
| store: the register not written | int (crash), index (crash), values, slots (crash), calls (crash), stack |
| registers not read again after a call or helper | index, values (crash), slots (crash), calls (crash), steps (crash) |
| registers not read again on entry | int, index (crash), values (crash), slots (crash), calls, stack (crash), steps |
| liveness: a call's arguments forgotten | values, calls (crash), stack (crash) |
| liveness: the jump's target forgotten | values (crash), slots (crash), calls (crash) |
| call: full stack not tested | stack (crash) |
| call: without a step | steps_calls (hangs) |
| call: slots not cleared | **no**, see below |
| call: last argument not passed | int (hangs), index (crash), values, slots (crash), calls (crash), stack |
| call: frame without its function | int (crash), index (crash), calls (crash), stack (crash) |
| call: frame without its call | int, index (crash), calls (crash), stack (crash) |
| call: frame without its parent | int (crash), index (crash), values (crash), calls (crash), stack (crash) |
| call: frame without its return address | int (crash), index (crash), values, slots, calls (crash) |
| call: frame without its result slot | int, values (crash), slots (crash), calls |
| call: frame without its code | int (crash), index (crash), values (crash), slots (crash), calls (crash), stack (crash), steps (crash) |
| return: nothing given back | int, index (crash), values (crash), slots (crash), calls (crash) |
| steps: a loop without a step | steps (hangs) |
| steps: a range without a step | steps (hangs) |
| steps: the 65,536th counted twice | steps (hangs), steps_calls (hangs) |
| steps: not read again after a helper | steps (hangs) |
| helper: steps not written before | steps (hangs) |
| helper: current frame not written before | index, slots (hangs), calls |
| helper: stack top not written before | slots (crash) |
| builtin: saved stack pointer not put back | slots (crash), calls (crash) |
| range: the index not kept at the end | **no**, see below |
| list loop: goes one too far | slots (crash) |
| text loop: a wide character as one byte | slots (crash) |
| text match: length not compared | slots |
| text match: always unequal | slots |
| variant: tag compared with another | calls |
| not: gives its operand | calls |
| map: result in the wrong slot | slots (crash), calls (crash) |
| memory writable and executable | maps |
| refusal ignored | refused |

- **Slots not cleared:** marking takes every word of a frame as a possible pointer, so an old value there only
  keeps garbage alive longer. No output changes.
- **The index not kept at the end of a range:** nothing reads that hidden slot after the loop.

The first run of this missed five more, all holes in the cases and now closed: constants under -128 (only a
`const` puts one in an instruction), a collection loop that goes one too far, text that starts as the
constant does, the stack top under nested native calls, and steps used inside a builtin's callbacks.

Not shown by this, because the prototype hands them to the interpreter: negation, float division, generic
calls, calls of function values, `try`, and pair loops over maps. Their cases exist; T024 breaks them
once `src/native.c` has them.

### A crash in the interpreter

`native_stack` crashed `vo` before any native code existed: a generic function that calls itself without
end jumped to the wrong place when the stack was full (`op_call_generic` in `src/vm.c`). It now stops with
R0005. In the changelog.

### Starting figures (T010)

`build/vo` against `build-interp/vo`, which are the same code until phase 2, so this is the noise.
`tests/speed.py --vm --baseline build-interp/vo`, pinned to two fast cores, load 5 to 7:

| Program | ms | ratio, round 1 | 2 | 3 |
|---|---|---|---|---|
| calls | 389 | 1.029 | 1.015 | 0.992 |
| closures_generics | 293 | 1.014 | 1.001 | 0.999 |
| int_loop | 424 | 0.993 | 0.987 | 0.997 |
| list_work | 441 | 0.997 | 0.985 | 0.997 |
| map_count | 402 | 0.997 | 0.990 | 0.989 |
| records | 411 | 0.998 | 0.985 | 1.018 |
| str_build | 419 | 1.007 | 0.992 | 1.005 |
| text_scan | 360 | 1.011 | 0.998 | 0.998 |
| mean, VM-bound | | 1.007 | 0.995 | 1.000 |

One program moves by up to 3%, the mean by under 1%.

- **Helpdesk's start** (processor time, least and median of 60, three rounds): `build/vo` 3.1 to 3.3 and
  3.5 to 3.8 ms, `build-interp/vo` 2.8 to 3.4 and 3.5 to 3.8 ms.
- **Size:** 14,115,784 bytes, of which 3,923,282 are code and read-only data.

## Phase 2: the generator for x86-64

### Behaviour and safety

On the final code unless it says otherwise:

| Check | Result |
|---|---|
| `make test` | 1,785 cases, and 99 of 100 scripts; the last, `workers.py`, after the change below |
| `run.sh --stress 1`, the whole suite | 1,785 pass |
| `diff_engines.py`, 10,000 programs, plain and `--stress` | 0 disagreements in each |
| The suite on the sanitizer build | 1,784 pass, 1 fails: `security/h11_cyclic_eq` |
| The same with `NATIVE=0`, before the last changes to the generator | 1,784 pass, the same 1 fails |
| `gc_faults.py`, before the last changes to the generator | every kind is caught |
| `native.py` | the encoder's 25,110 forms, the maps, 140 programs with executable memory refused |
| `run` and `ordered` cases on ARM64 and RISC-V under qemu (interpreter) | 153 pass on each |

- **`h11_cyclic_eq`** takes 46 s in the sanitizer build and has 10. It took 47 s before this spec, and takes
  as long with `NATIVE=0`. So `make instrumented` stops there, and its second half has to be run by hand.
- **`workers.py`** asks that four workers are 2.5 times as fast as one process, and measured 2.1. The machine
  has two fast cores and eight slow ones, and the slowest worker sets the time. The check's loop takes 1.95
  times as long on a slow core in native code, 1.4 in the interpreter. Four copies at once on equal cores take
  what one takes. The check now runs on cores of one kind, with the same limit: 3.97 to 3.99 times.

### Broken native code is caught (T024)

`tests/native/breaks.py`: 83 of 89 breakages are caught, the other 6 can't be observed. "Only the whole
suite" means that no `native_*` case notices, but the golden suite does.

| Broken | Caught by |
|---|---|
| add, subtract, multiply: overflow ignored | int |
| add constant: overflow ignored | int |
| subtract constant: overflow ignored | int |
| multiply by constant: overflow ignored | int |
| negate: overflow ignored | int |
| subtract: operands the wrong way | int |
| divide: zero not tested | calls (crash), int (crash) |
| divide: -1 not tested | int (crash) |
| divide: short form for values of 33 bits | values (crash) |
| divide: remainder as quotient | calls, int, values |
| divide by constant: not rounded towards zero | int, slots, values |
| divide by constant: shift one too small | int, slots, steps, values |
| divide by constant: reciprocal one too small | int, slots, values |
| divide by constant: the sign of a negative one lost | values |
| divide by constant: remainder by 1 and -1 | values |
| float: subtract as add | slots, values |
| float: divide as multiply | slots, values |
| float: the register not read again | slots |
| float: negation keeps the sign | calls, slots, values |
| float: NaN is less | values |
| float: < as <= | values |
| not: gives its operand | calls |
| jump and compare: < unsigned | values |
| jump and compare: <= as < | values |
| jump and compare: > as >= | values |
| compare: == as != | calls, slots, values |
| jump if true as jump if false | slots |
| index: signed compare on reading | index |
| index: the length allowed on reading | calls (crash), index (crash), slots (crash) |
| index: signed compare on writing | index |
| index: the length allowed on writing | index |
| bytes: the length allowed | index |
| variant: tag compared with another | calls |
| variant: the payload not stored | calls (crash) |
| record: a field not stored | calls (crash), slots (crash) |
| store: the slot not written | calls (crash), index (crash), int, slots, stack (crash), steps (crash), steps_calls, values (crash) |
| store: the register not written | calls (crash), index (crash), int (crash), slots (crash), stack, steps, values |
| registers not read again after a call or helper | calls (crash), index, slots (crash), stack (crash), steps (crash), values |
| registers not read again on entry | calls (crash), index (crash), int, slots (crash), stack (crash), steps, values |
| registers not read again after a wide character | slots (crash) |
| registers not read again after comparing with a literal | slots |
| registers not read again after a map loop's value | slots |
| liveness: a call's arguments forgotten | calls (crash), slots (crash), stack (crash) |
| liveness: the jump's target forgotten | calls (crash), slots (crash), values (crash) |
| liveness: the next instruction forgotten | calls (crash), index (crash), int, slots (crash), stack (crash), steps, values (crash) |
| call: full stack not tested | stack (crash) |
| call: without a step | steps_calls (hangs) |
| call: many slots, one too many cleared | slots |
| call: last argument not passed | calls (crash), index (crash), int (hangs), slots (crash), stack, values |
| call: frame without its function | calls (crash), index (crash), int (crash), stack (crash) |
| call: frame without its call | calls (crash), index (crash), int, stack (crash) |
| call: frame without its parent | calls (crash), index (crash), int (crash), stack (crash), values (crash) |
| call: frame without its return address | calls (crash), values |
| call: frame without its result slot | int, values |
| call: frame without its code | calls (crash), index (crash), int (crash), stack (crash), values (crash) |
| call: frame without its effects | only the whole suite: 196 cases, bytes/utf8_forms |
| return: nothing given back | calls (crash), index (crash), int, slots (crash), stack, values (crash) |
| steps: a while loop without one | steps (hangs) |
| steps: a range without one | steps (hangs) |
| steps: the 65,536th counted twice | steps (hangs), steps_calls (hangs) |
| steps: not read again after a helper | steps (hangs) |
| helper: steps not written before | steps (hangs) |
| helper: current frame not written before | calls, index, slots (hangs) |
| helper: stack top not written before | calls (crash), slots (crash), steps (crash) |
| the saved stack pointer not put back | only the whole suite: 2 cases, ordered/comparators |
| the stack top not put back for the interpreter | calls, int (crash), stack (hangs), steps_calls (hangs) |
| list loop: goes one too far | slots (crash) |
| text loop: a wide character as one byte | slots (crash) |
| text loop: goes one too far | slots |
| map loop: a key that is gone not skipped | only the whole suite: 1 cases, run/for_pair_map |
| a deque's loop taken for a map's | only the whole suite: 1 cases, run/for_pair_list |
| map, filter, fold: the result in another slot | calls (crash) |
| literal: length not compared | slots |
| literal: != as == | slots |
| literal: a long one never equal | slots |
| encoder: a constant of 128 to 255 in one byte | calls (crash), index (crash), int (crash), slots (crash), steps (crash), steps_calls, values (crash), encoder, refused |
| encoder: a constant under -128 in one byte | values, encoder, refused |
| encoder: a constant over 32 bits cut | calls (crash), index (crash), int (crash), slots (crash), stack (crash), steps (crash), steps_calls (crash), values (crash) |
| encoder: a constant over 31 bits signed | int, values, encoder, refused |
| encoder: r12 as a base | encoder, refused |
| encoder: an index in r8 and up | calls, index (crash), slots (crash), values, encoder, refused |
| memory writable and executable | maps |
| refusal ignored | refused |

Not observable:

- call: few slots not cleared: marking takes every word for a possible pointer.
- call: many slots not cleared: as the one before.
- call: frame without its type arguments cleared: read only for type parameters, which such a callee has none of.
- call: a remembered function never handed over: only slower.
- return: a remembered result not stored: only slower.
- range: the index not kept at the end: nothing reads it.

The first run found holes in the cases, closed since: comparisons of floats and NaN, a jump on a true
condition, a call of a function with many slots, and steps used only inside a builtin's callbacks.

### `cur_node` (T023)

The interpreter's stores of the source node were removed from the integer compare and jump handlers, `len`,
the comparisons with a literal, list reads, and a range's step. Nothing changed: 1,785 cases, 3,000 generated
programs, and `steps.py` but for three `init` cases that failed because the trial's copy lacked a template
file. Inline code needn't store it.

### Speed

`speed.py --vm --baseline build-interp/vo`, pinned to two fast cores, new time over old:

| Program | round 1 | 2 | 3 |
|---|---|---|---|
| calls | 0.400 | 0.402 | 0.402 |
| closures_generics | 0.931 | 0.932 | 0.933 |
| int_loop | 0.483 | 0.497 | 0.493 |
| list_work | 0.779 | 0.790 | 0.786 |
| map_count | 0.970 | 0.961 | 0.958 |
| records | 0.485 | 0.494 | 0.500 |
| str_build | 0.958 | 0.959 | 0.978 |
| text_scan | 0.376 | 0.385 | 0.373 |
| VM-bound mean | 1.84× | 1.82× | 1.82× |

- **SC-001** asks for 1.9× and `calls` at 2.5×: the mean is short of it, `calls` is there. Generic calls and
  calls of function values still go to the interpreter (phase 4).
- **SC-002:** nothing is slower than the interpreter.
- **SC-004, helpdesk's start:** 0.3 to 0.4 ms later in the median of 80 (limit 0.5). It was 0.6 until the
  encoder wrote words instead of bytes.
- **SC-005, size:** 67,968 bytes more (limit 100 KB), with line numbers only as debug information.
- **The interpreter** is as fast as before the generator (VM-bound mean 0.998 and 0.999).

## Phase 3: where executable memory is refused (US2)

`tests/native.py` refuses it with `PR_SET_MDWE`, as systemd's `MemoryDenyWriteExecute` does. On `build/vo`:

- **Which engine ran (T025):** an ordinary run has one executable mapping that is no file's, a refused run has
  none. So the 140 `run` programs that do the same both ways were run once natively and once not.
- **A server with two workers** answers and stops cleanly when refused (T026).
- **Recordings** made with native code replay without it, and the other way round, to the same output, exit
  status and runtime error (T026).

Broken on purpose with `tests/native/breaks.py`:

| Broken | Caught by |
|---|---|
| memory writable and executable | maps |
| never executable, so nothing native | maps |
| refusal ignored | recordings, refused, refused server |

## Phase 4: speed (US1)

### Hand-overs (T027, T028)

`make PROFILE=1 NATIVE=1 && python3 tests/vm_profile.py --native`: how often native code gave an instruction to
the interpreter, per 1,000 steps. The other speed programs were under 0.3 before and after; `fib` is all
remembered calls.

| Program | before | mostly | after |
|---|---|---|---|
| closures_generics | 1.25 | generic calls | 0.02 |
| match-lobby (its tests) | 308.81 | generic calls, `try` | 0 |
| notes-api | 308.05 | generic calls, `try`, function values | 0 |
| avatars | 255.92 | generic calls, `try` | 0 |
| rates | 202.95 | `try`, generic calls | 0 |
| live-status | 193.55 | generic calls, `try` | 0 |
| secure-notes | 192.94 | generic calls, function values | 0 |
| status-board | 106.38 | `try` | 0 |
| expenses | 53.34 | remembered calls, function values | 28.87, remembered calls |
| helpdesk | 15.46 | generic calls, `try` | 0 |
| job-queue | 1.28 | remembered calls | 1.28 |

### What moved (T029 to T031)

Processor time of small programs that do little else, least of 5:

| | interpreter | phase 3 | now |
|---|---|---|---|
| 10 M generic calls | 188 ms | 312 ms | 147 ms |
| 10 M calls of a function value | 172 ms | 334 ms | 130 ms |
| 6 M calls with `try` | 214 ms | 271 ms | 158 ms |

So such code was slower with native code than without it, which no speed program showed. (The phase 3 column is
from an earlier sitting, where the interpreter took 176, 165 and 212 ms.)

Two changes the plan didn't have, both found by timing parts of `closures_generics`:

- **`push` inline**, unless the list must grow. The helper made it slower than the interpreter.
- **`map`, `filter` and `fold` call again in the same frame.** Only the callee has touched the frame it returned
  from, so its header and captured values still hold. 200 elements 32,000 times: `map` 72 to 31 ms, `fold` 64
  to 24 ms. Anything unusual, and the first and last call, go through the helper as before.

Half of `list_work` is `sort`, C on both builds. The rest of it is twice as fast.

### Speed, start and size (T032)

`speed.py --vm --baseline build-interp/vo`, pinned to two fast cores, new time over old:

| Program | round 1 | 2 | 3 |
|---|---|---|---|
| calls | 0.395 | 0.389 | 0.398 |
| closures_generics | 0.506 | 0.502 | 0.502 |
| int_loop | 0.503 | 0.494 | 0.502 |
| list_work | 0.781 | 0.776 | 0.786 |
| map_count | 0.972 | 0.968 | 0.986 |
| records | 0.495 | 0.499 | 0.496 |
| str_build | 0.893 | 0.903 | 0.892 |
| text_scan | 0.381 | 0.378 | 0.374 |
| VM-bound mean | 2.02× | 2.03× | 2.02× |

- **SC-001 is met:** 2.02× (1.9×), and `calls` 2.5× (2.5×).
- **SC-002 is met:** nothing is slower than the interpreter.
- **SC-004 is met:** helpdesk starts 0.36 to 0.44 ms later in the median of 80, three rounds (0.5).
- **SC-005 is met:** 76,752 bytes more (100 KB).
- **The interpreter** is as fast as in phase 3: VM-bound mean 1.005.

Beside other languages, median of 5, whole process:

| | interpreter | native | Rust | Rust, overflow checked | Java 25 |
|---|---|---|---|---|---|
| calls | 353 ms | 142 ms | 44 ms | 62 ms | 67 ms |
| int_loop | 383 ms | 187 ms | 104 ms | 113 ms | 141 ms |

### Requests per second (T033)

`examples/notes-api` (helpdesk, which the plan named, isn't a server), 20 notes, `ab` with 8 at once, 5 rounds in
turns. Median 11,624 on the interpreter, 10,707 in phase 3, 11,920 now, with rounds from 10,222 to 15,974: no
difference that can be measured. HTTP and SQLite are C on every build.

### Behaviour

| Check | Result |
|---|---|
| `run.sh --stress 1`, the whole suite | 1,787 pass |
| `diff_engines.py`, 10,000 programs against phase 3's interpreter; 10,000 with `--stress` | 0 disagreements in each |
| The suite on the sanitizer build, with native code and with `NATIVE=0` | 1,786 pass on each, `h11_cyclic_eq` fails (phase 2) |
| `gc_faults.py` | every kind is caught |
| `tests/native/breaks.py` | 100 of 110 caught, the other 10 can't be observed |
| `make test` | passes: 1,787 cases, 350 of them three times over, 100 scripts |

What was broken in the new code:

| Broken | Caught by |
|---|---|
| push: a full list written to | only the whole suite: 5 cases, web/ready_steps |
| push: in the next place | callees (crash), calls (crash), index (crash), slots (crash), values |
| push: registers not read again when it grew | callees (crash), slots (crash), steps_calls (crash) |
| try: an err unwrapped | callees, calls |
| generic call: the last call's type arguments | callees |
| generic call: full stack not handed over | stack (crash) |
| function value: the result in another slot | callees (crash), calls, stack |
| function value: without a step | steps_calls (hangs) |
| again: a callee without code for it | callees (crash) |
| again: one element too many | callees (crash), calls (crash) |
| again: map into a full list | callees (crash) |
| again: filter into a full list | callees (crash) |
| again: filter keeps all | callees (crash), calls (crash) |
| again: without a step | steps_calls (hangs) |
| again: fold without its value | callees, calls |
| again: the callee's captured values cleared | callees (crash), calls, slots (crash) |
| memory: never executable, so nothing native | maps |

`native_callees` is new, and `native_steps_calls` counts steps through function values, generic calls and `fold`.
`run.sh --repeat` no longer compares output that a case marks as depending on time.

### A leak in generic calls

A case written for this phase ran out of memory on the interpreter too, as a build from 15 December does. Type
arguments made at run time were remembered by the address of the caller's, and a recursive generic call got new
ones each time, never freed: about a million calls ended with R0006. Equal ones are now the same (`targs_of` in
`src/types.c`, case `generic/recursion_memory`). In the changelog.

---

## Phase 5: release on x86-64

### What the gate checks now (T037 to T039)

| Check | Result |
|---|---|
| An encoder has at most 800 lines (`make lint`) | 382; fails when the limit is set to 300 |
| Hand-overs per 1,000 steps, at most 1 (`vm_profile.py --native`) | at most 0.02; fails when the limit is set to 0.01 |
| `diff_engines.py` against `build-interp`, 10,000 programs plain and 10,000 with `--stress` | 0 disagreements in each |
| The suite on both sanitizer builds | 1,787 of 1,787 on each |
| VM speed against the new baseline, `26f993b5`, at most 1.05 | mean 1.006, highest 1.046 (`calls`) |

`h11_cyclic_eq` no longer fails there: it wasn't stuck, but slow (47 s). AddressSanitizer searched its full pool of
saved frames on every call. With the smallest pool (`__asan_default_options` in `src/platform/hosted.c`) the case
takes 4.2 s.

The whole gate passed on GitHub on 2026-12-29, for commit `c96b960e`, in 67 minutes; the nightly gate had stopped
early on `main` for at least the eight nights before. There the VM-bound mean against the new baseline was 0.999.

### Two older requirements

Two checks compared something with plain vo code, and failed because that code is now faster:

| | Limit | Interpreter | Native code |
|---|---|---|---|
| Spec 018, SC-004: a test run with `--coverage` | at most 2× the time | 1.14× | 4.7× |
| Spec 115, SC-003: `nearest` against plain vo | at least 30× as fast | 36× | 22× |
| Spec 115, SC-003: `matmul` | at least 30× | 61× | 20× |
| Spec 115, SC-003: `solve` | at least 30× | 36× | 9× |

Coverage and the kernels take as long as before. Decided by the user on 2026-12-29: both are measured on the
interpreter build, with the same limits, and both specs say so. What is no longer promised: how they compare with a
program that runs as native code.

### A time limit in the collector's stress run

`test/prop_case_state` failed once in `make gc-check` with a full collection at every allocation: 10 s were not enough
for one of its tests while something else was compiling on the machine. It takes 6.7 to 8.3 s with native code and 6.9 to
7.4 s without, so native code isn't the reason. The case, which isn't about time, now has 50 s.

---

## Phase 6: ARM64

`src/native_aarch64.c` has 345 lines. Until it had been timed on real hardware only `make ARCH=aarch64 NATIVE=1` made
native code; since then every ARM64 build does.

`src/native.c` needed two changes, both without effect on x86-64:

- **Reach:** a conditional jump crosses at most 1 MB and any other 128 MB. A function whose code would be larger than
  the first runs in the interpreter, and so does a program whose code could be larger than the second.
- **Caches:** the instruction cache is flushed before the memory is made executable. qemu can't show whether that works; the
  ARM64 machine below can.

### Behaviour, under qemu (T041)

| Check | Result |
|---|---|
| Every form of the encoder against the assembler, now in `tests/native.py` | 6,635 of 6,635 equal; a wrong opcode put in is reported |
| The whole suite | 1,786 of 1,787, and `image/fit_sizes` passes alone |
| The cases three times over, and the scripts | 350 of 350, and 100 of 100 |
| `diff_engines.py` against x86-64's interpreter: 10,000 programs, and 10,000 with a collection every 64 allocations | 0 disagreements in each |
| `run.sh --stress 1`, `run/native_*` and `generic/*` | 54 of 57; the other three print what they should without a time limit |

The four that failed took too long: `image/fit_sizes` decodes images in C (5.3 s of its 10 s alone, 5.4 s without native
code). `generic/run_time_types`, `generic/infer_avl` and `run/native_slots` take 22, 21 and 70 s with the collector
stressed, and 20, 20 and 92 s on ARM64's interpreter.

Not done for ARM64: `tests/native/breaks.py`, whose breakages of an encoder are x86-64's.

### On an ARM64 machine (T042)

GitHub's `ubuntu-24.04-arm`, 2026-12-29, the job `arm64` for commit `cd358ca2`: 1,787 of 1,787 cases; `tests/native.py`
with the memory maps and refused memory; 10,000 generated programs, 0 disagreements. The times are medians, both builds
in turns:

| | interpreter | native | ratio |
|---|---|---|---|
| calls | 405 ms | 203 ms | 0.503 |
| closures_generics | 316 ms | 172 ms | 0.545 |
| int_loop | 455 ms | 292 ms | 0.641 |
| list_work | 482 ms | 278 ms | 0.577 |
| map_count | 352 ms | 348 ms | 0.990 |
| records | 383 ms | 235 ms | 0.614 |
| str_build | 390 ms | 376 ms | 0.965 |
| text_scan | 262 ms | 137 ms | 0.523 |
| VM-bound mean | | | 0.565, 1.77× |

- **SC-003 is met:** 1.77× (1.7×), in one run on one kind of machine.
- **SC-002 is met there too:** nothing is slower.
- **Size:** 36,536 bytes more than ARM64's interpreter.
- **Not measured on ARM64:** how much later a program starts (SC-004). `fib`, which is nearly all start, takes 5 ms on both.

The job stays in the nightly gate, and fails when the mean over all nine programs is below 1.25× (it was 1.47×).
