# Data model: native code

Nothing here is visible to a program or in any output.

## CompiledFn (`src/vo.h`), new fields

| Field | Meaning |
|---|---|
| `orig` | the handler of each instruction before entry handlers were written: what the interpreter runs when native code hands an instruction over |
| `nat` | per instruction, the address where native code can be entered there, or 0 |
| `entry` | the address of the function's first instruction, for native calls; for a function that wasn't generated, a stub that hands over to the interpreter |

`CF_HDR` grows by 24 bytes. `orig` and `nat` take 16 bytes per instruction beside the 32 it has.

## Frame

Unchanged. Native code writes the same eight fields, so walks of the frames see no difference.

## Entry points

An instruction gets an entry (`nat`), and the handler `op_enter`, when the interpreter can arrive there:
- the first of a function;
- the target of a jump;
- the one after an instruction that ran in the interpreter, or after a call;
- the second half of `map`, `filter` and `fold` (`HOF_STEP`), where their callee returns.

An entry loads the registers that are live there, then jumps to the instruction's code.

An instruction the interpreter always runs keeps its own handler. A handler can't rely on `pc->handler` being
itself, so `op_for_str` tells itself from `op_for_str_step` by the direction of its jump.

## Registers, x86-64

| Register | Holds |
|---|---|
| `rbx` | the running frame's slots |
| `r15` | `steps` |
| `r14` | the stack pointer across a helper call, which needs it aligned |
| `rsi rdi rbp r8`–`r13` | slots of the running function |
| `rax rcx rdx` | scratch |

`vsp` and `cur_frame` follow from `rbx` and the function's slot count. They are written only before a helper
and on leaving.

## The code region

One mapping, sized from the instruction count before generation. States, in order:
1. mapped read and write;
2. filled;
3. read and execute, for the rest of the process;

or, when 1 or 3 is refused, unmapped and unused.

A program too large for the region leaves the functions that didn't fit to the interpreter.
