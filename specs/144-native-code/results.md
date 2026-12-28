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
