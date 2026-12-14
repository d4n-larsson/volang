# Research: a faster interpreter

Read against the tree at `8904cd6a` (vo 0.36.0). Each item is a decision with its reason and the
alternatives weighed.

## R1. What the VM already does

The draft's D3 list was written before the VM was read closely. Two of its four candidates are partly
in place.

| Technique | State at 0.36.0 | Where |
|---|---|---|
| Direct-threaded dispatch | Done: each instruction holds its handler's address, `NEXT` is `pc++; goto *pc->handler` | `src/vm.c` `NEXT`, `JUMP` |
| Fast path for a named, non-generic call | Done: `op_call_fast` builds the frame inline, without `vm_push` | `op_call_fast`, `inline_enter` |
| Generic call-site cache | Done: `GenericSite` reuses type arguments while the caller's are the same | `op_call_generic` |
| Compare and branch fused | Done: `jlt`…`jne`, and the `_k` forms against a constant | `op_jlt`…`op_jne_k` |
| `x op k` on integers | Done: `add_int_k`…`rem_int_k` | `op_add_int_k`… |
| Loop steps fused | Done: `for_step`, `for_list_step`, `for_str_step`, with `STEP_FAST` | `op_for_step`… |
| Hot builtins inline | Done: `len`, `push`, `has` | `op_len`, `op_push`, `op_has` |

**Decision:** D3's candidates 2 and 4 are narrowed to pairs and types the profile shows that aren't
covered yet (R4). The gains have to come mostly from the cost of a call and a return (R3), and from
pairs not yet fused.

**Consequence for the target:** SC-001's 1.5× over the six VM-bound programs is reachable only if the
call path gives most of it. `fib` is nearly all calls, which is why SC-002 targets it at 2×. If the
profile (R2) shows the call path is a smaller share than estimated here, the plan's step 1 says so
before code is written, as the spec's assumptions require.

## R2. Profiling without perf

`perf` is refused (`perf_event_paranoid` 4). The sweep's ptrace sampler was not kept.

**Decision:** a profiling build, `make PROFILE=1` (directory `build-profile`), as `STRESS=1` and
`UBTRAP=1` are made today. It counts:
- each opcode executed;
- each pair of consecutive opcodes, to pick fusions;
- calls, returns and frame slots zeroed, per call.

It writes the counts to stderr at exit as JSON, read by a script `tests/vm_profile.py` that prints the
top opcodes and pairs per speed program. The counting is in `NEXT` and `JUMP` under `#ifdef
VO_PROFILE`, so the shipped build has no trace of it.

- Rejected: rebuilding the ptrace sampler first. It gives time per C function, but nearly all time is in
  one function, `vm_run`, so it says little about which handler. It stays a fallback if the counts and
  the timings disagree.
- Rejected: hardware counters. They aren't available without perf.

The counts aren't times. Each technique is still accepted only on measured time (D3's bar).

## R3. What a call costs today

Per call through `op_call_fast` and back through `op_ret`, read from the code:
- three dependent loads to reach the callee's code (`pc->c.n` → `decl->a.n` → `b.fx` → `code`);
- the stack check, then the parameters copied and the remaining slots zeroed;
- eight header words stored (`parent`, `fn`, `call`, `targs`, `effects`, `code`, `rpc`, `rdst`);
- the globals `vsp` and `cur_frame` stored on the call and again on the return, and `steps`
  read-modify-written;
- on return, `rpc`, `rdst` and `parent` loaded, and the result stored into the caller's slot.

`fib(38)` makes 126 million calls in 1.46 s: about 11.6 ns, or 35–45 cycles, per call with its 6–8
instructions. Halving that needs the call and return themselves to get cheaper.

**Candidates, in the order the plan tries them:**
1. **The callee's `CompiledFn` in the instruction.** After `compile_program` has compiled every
   function, a link pass writes each `CALL_FAST` instruction's `CompiledFn *` into a field, which
   removes the three dependent loads. The declaration stays reachable through `cf->decl`, so error
   reports don't change.
2. **Fewer header stores.** `targs` is always 0 on the fast path. Measure whether storing it is free.
   `code` and `fn` are both derivable from `cf`. Whether one of them can be dropped depends on readers
   outside the VM (`frame_values`, `tr_call`, the effect walk), which the plan checks one by one before
   removing a field. Fewer stores also shrink each frame, which changes R0005's depth. The spec's D1
   allows that.
3. **Zeroing only what needs it.** The collector marks `vbase..vsp` conservatively (`gc.c`, the value
   stack is scanned as a range), so a stale word in a slot can only keep an object alive longer.
   Memory figures are excepted by D1, and the result is still deterministic. But error reports list
   locals (`frame_values`), and they must never show a stale value. The compiler can mark slots that
   are always written before any read, or that are never listed. Only the other slots are zeroed. This
   is tried only if the profile shows zeroing is a visible share (functions with many slots).
4. **`vsp`, `cur_frame` and `steps` kept in locals of `vm_run`**, written back before every call out of
   the loop (builtins, runtime errors, the collector, `call_fn`). This is the largest and riskiest
   change: about 60 handlers call out. It is tried last among the call candidates, on a prototype that
   covers only `call_fast` and `ret`, and kept only if it clears D3's bar. If it is kept, it goes into
   the plan's Complexity Tracking table.

- Rejected: dropping the per-call step. The contract counts a step per call (equivalence.md), and
  `--timeout` relies on it.
- Rejected: a separate native call stack. Frames on the value stack are what error reports, traces and
  the collector read.

## R4. Fused instructions

**Decision:** fusions are chosen from the pair counts (R2) over all eight programs, not guessed. A
fusion is emitted by a peephole step in `src/compile.c` where it emits the second instruction, and only
when no jump lands between the two.

**The rule for errors:** a fused instruction may contain at most one part that can raise (overflow,
division by zero, an index out of range). Its node is that part's node, so the report is unchanged
(the spec's edge case). A pair where both parts can raise is not fused.

Likely candidates, to be confirmed by counts:
- `ret` of a just-computed value: `add_int` + `ret` → `ret_add_int` (the last line of `fib`);
- `get_field` + an integer operation or comparison (`records.vo`, handlers);
- `index_list` + an integer operation (`list_work.vo`);
- `for_str_step` followed by `jeq_k` on a character (`text_scan.vo`, parsers).

## R5. Smaller instructions

An instruction is 32 bytes: `handler` 8, `a` 4, `b` 4, `c` 8, `node` 8. `pc->node` is read in 67 places
in `src/vm.c`. 30 of them set `cur_node` on every allocating instruction, so that an out-of-memory
report names the right place (bug sweep 2, finding 24).

**Decision:** tried last. Moving `node` to a side table gives 24 bytes, but `cur_node` would then be set
from a lookup on every allocation, or would hold the instruction and be resolved only when a report
needs it. The second changes what `cur_node` means for every reader (`rt_poll`, `rt_oom_live`, the
reports), which is a wide change. The speed programs' hot loops fit in L1 at 32 bytes per instruction
anyway (`fib` is 8 instructions). So this helps large programs (voke) more than the speed programs, and
is unlikely to clear D3's bar on them.
- If it is tried, the order is: 24 bytes, with `cur_node` holding the instruction and a resolver, on a
  branch, measured on voke's `vo test` as well as the speed programs.
- 16 bytes would also need `c` to shrink to 4 bytes (an index into a per-function constant table),
  doubling the change. Not attempted unless 24 bytes clears the bar with a margin.
- D6 (the code region must not grow) holds either way: fusions only remove instructions.

## R6. The speed programs

The six programs in `tests/speed` carry earlier targets:
- spec 004's `speed.py` checks against the tree walker, including the absolute `int_loop` ≤ 1350 ms;
- spec 008's checks of `build-asm/vo` under qemu, in `make speed-check` and in `make gate`'s speed step
  (the RISC-V build at most 10% slower on the geometric mean).

Enlarging them by 10 to 30 times would make the qemu runs in `make gate` take tens of minutes, and break
the absolute target.

**Decision:** the enlarged programs are new files in `tests/speed/vm/`: the six programs at sizes that
take 0.5–2 s on `build/vo` today, plus `records.vo` and `text_scan.vo`. Each has its `.out`, and a
`.py` where the old one has one. `tests/speed.py` gains `--vm`, which runs `tests/speed/vm` instead of
`tests/speed`. The old six stay as they are, for the old checks. The spec's D4 is amended to say so.

- Rejected: a size read from the environment or arguments. It would need an effect in the programs and
  change what they print.

## R7. The behavioural oracle

`tests/diff_engines.py` compares the current build with `build-oracle/vo`, the tree walker of spec 004.
That one reads the 0.4 language, so each generated program is migrated (`migrate_059.text_lambdas`)
for the new build.

**Decision:** `--oracle PATH` names another binary. With it, both binaries get the migrated program,
since the baseline reads the current language, and positions aren't stripped. FR-001's run is
`diff_engines.py --oracle build-base/vo --count 2000`, plus `--stress` against the same oracle.

## R8. The baseline and the gate

`BASE_REV` is `1ff166a` (spec 006, 14 November). `build-base/vo` is built once in a worktree, and
`clean` keeps it.

**Decision:**
- At the start, `BASE_REV` moves to the commit before the first engine change, and `build-base` is
  rebuilt. That binary is the oracle for R7 and the baseline for every measurement in `results.md`.
- At the end, `BASE_REV` moves to this spec's last commit (D5), and `make gate` gains a step:
  `python3 tests/speed.py --vm --baseline build-base/vo`.
- `make baseline` must notice that `BASE_REV` moved. Today it only checks that the worktree exists.
  The target checks out `BASE_REV` in the worktree and rebuilds when the worktree's HEAD differs.

## R9. Other platforms

D7 checks ARM64 and RISC-V only for regressions under qemu. That needs the baseline built for them.

**Decision:** `make baseline ARCH=aarch64` and `ARCH=riscv64` build `build-base/vo-aarch64` and
`build-base/vo-riscv64` from the same worktree. Each architecture is compared with `speed.py --vm
--baseline ... --new ...` under qemu, and only for "no program slower" (5%). The full suite runs on
both through the existing cross builds.

- `--vm` programs run 0.5–2 s natively, so under qemu each run takes about 10–40 s. That's acceptable
  for a one-off check at the end of the spec, not for `make gate`. The gate stays native x86-64 only.

## R10. How techniques are tried and recorded

**Decision:** one technique per commit. For each one:
1. `make test`;
2. GC stress at interval 1 (`tests/run.sh --stress 1`);
3. `diff_engines.py --oracle build-base/vo --count 2000`;
4. `speed.py --vm --baseline build-base/vo` for the eight programs.

It is kept if it meets D3's bar against the previous kept state. A technique that fails the bar is
reverted, and its numbers go into `results.md` under "Tried and dropped". The instrumented build
(ASan/UBSan) and the cross builds run at each kept commit, not on every attempt.
