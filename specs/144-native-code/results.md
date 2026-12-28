# Results: native code

Figures and checks, by phase. The method for timing is research R1: three rounds, and a surprising figure is
repeated.

## Phase 1: what would catch a mistake

### The cases find broken native code (T009)

`prototype/breaks.py` breaks one sequence of the prototype at a time and runs the eight `native_*` cases (and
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
