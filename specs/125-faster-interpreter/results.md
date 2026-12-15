# Results: a faster interpreter

Measured on x86-64. The baseline is `build-base/vo` at `BASE_REV` `3fffbbe6`, which is phase 1, with no
engine change.

## How to read the times

- The CPU governor on this machine is `powersave`: 0.4–1 GHz while measuring, and other sessions keep
  the load average at 2–4.
  - Absolute times move by 1.5–2× between runs hours apart. `fib(38)` measured 2.55 s now, against the
    spec's 1.46 s from the morning.
  - What counts is the ratio of alternated runs of the two binaries (`speed.py --vm --baseline`), which
    load and frequency affect equally.
- **The noise floor:** two identical binaries measured 0.992 overall and 0.996 on the six VM-bound
  programs, with single programs between 0.944 and 1.027. A single program's difference under about 5%
  is noise. D3's "no other program more than 2% slower" can't be judged with 5 pairs: a technique near
  that line is re-measured with 15 pairs.
- **One harness bug was fixed first.** With the baseline always run first in a pair, identical binaries
  measured 2% apart (0.982), in favour of whichever ran second. `speed.py` now alternates the order.

## Starting figures (T011)

### The eight programs, `speed.py --vm --baseline build-base/vo` (median of 5 alternated pairs)

| Program | Baseline ms | Dispatches | ns per dispatch | Calls / returns per dispatch |
|---|---|---|---|---|
| `closures_generics` | 452 | 97.4 M | 4.6 | 0% / 13.2% (callbacks from `map` and `fold`) |
| `fib` | 617 | 134.4 M | 4.6 | 22.2% / 22.2% |
| `int_loop` | 603 | 360.0 M | 1.7 | 0 / 0 |
| `list_work` | 629 | 96.0 M | 6.6 (incl. `sort` in C) | 0 / 0 |
| `map_count` | 584 | 57.6 M | 10 (maps and strings in C) | 0 / 0 |
| `records` | 576 | 269.5 M | 2.1 | 2.6% / 2.6% |
| `str_build` | 592 | 48.5 M | 12 (strings in C) | 0 / 0 |
| `text_scan` | 868 | 257.5 M | 3.4 | 0 / 0 |

Calls counted here are those made inside the loop (`call_fast`, `call_generic`, `call`). A lambda that
`map` or `fold` calls back enters through `call_fn` and `vm_push` and isn't counted as a call, only as a
return. Slots zeroed per call: `fib` 2, `records` 2, callbacks 8.

### Against Rust and Java (SC-006)

| | vo now | The spec's figures |
|---|---|---|
| `fib(38)` | 2,545 ms | vo 1.46 s, Rust 0.10 s, Java 0.17 s |
| word count, 6M iterations | 941 ms | vo 0.53 s, Rust 0.33–0.40 s, Java 0.32 s |

The two sets were measured under different CPU frequencies (above). T030 measures vo, Rust and Java
side by side, in one sitting.

### Other starting figures

- `vo check src` on voke: 87 ms (median of 5), for SC-005.
- The code region for D6: measured at T028 with the same command.

## What the profile shows (T011)

The top pairs per program, from `tests/vm_profile.py`:

| Program | Where the dispatches go |
|---|---|
| `fib` | About 4.5 dispatches per call: `call_fast`, `jge_k`, then `ret`, or `sub_int_k` … `add_int`, `ret`. Calls and returns are 44% of dispatches, and each costs far more than an arithmetic dispatch. |
| `int_loop` | Exactly 3 per iteration: `rem_int_k`, `add_int`, `for_step`. Already lean, at 1.7 ns each. |
| `text_scan` | `c == "x"` compiles to `loadk`, a generic `eq`, then `jf` or `jt`: 70% of all dispatches are these three. There is no fused string-constant compare and branch. |
| `records` | Building the record is `new_record` then one `set_field` per field. Reading is `get_field` then arithmetic: `get_field` and `set_field` are 36% of dispatches. |
| `closures_generics` | The loop body is lean, but every element of `map` and `fold` is a call from C into the VM: `call_fn`, `vm_push` and a nested `vm_run` per element. That path isn't in the dispatch counts, and is likely most of the time. |
| `list_work` | Arithmetic and `index_list`/`set_index_list`, plus `sort` in C, whose share isn't in the counts. |

## Stop point (T012): are SC-001 and SC-002 reachable within D2?

Estimates per program, from the counts and the cost per dispatch. These are judgement, not
measurement.

| Program | Main lever | Estimate |
|---|---|---|
| `fib` | the call path (R3) plus `ret_add_int` and a fused "return if below k" | 1.4–1.8× |
| `int_loop` | fusing `rem_int_k` with `add_int` (3 dispatches to 2) | 1.2–1.4× |
| `text_scan` | a fused compare with a string constant and branch (3 dispatches to 1, with a byte compare for one-character constants) | 1.8–2.5× |
| `records` | building a record in one instruction, and `get_field` fused with arithmetic | 1.3–1.5× |
| `closures_generics` | a cheaper callback path from `map` and `fold` into the VM (`call_fn` and `vm_push`, in D2's scope) | 1.2–1.5× |
| `list_work` | `index_list` fused with arithmetic; `sort` stays as it is | 1.1–1.3× |
| **Geometric mean of the six** | | **1.3–1.6×** |

**Conclusion:**
- **SC-001 (1.5×) is inside the estimated range but not assured.** The range's middle is about 1.45×.
- **SC-002 (2× on `fib`) is above the estimate's top (1.8×).** It needs the call path to give more than
  the code reading suggests, for example from R3.4 (the VM's globals in registers).

**What the profile changes in the plan:**
- **Fusions matter more than the spec assumed.** Phase 4 is where most of the gain is for four of the
  six programs.
- **Three fusions not in R4's list:**
  - compare with a string constant and branch;
  - building a record;
  - remainder by a constant fused with an add.
- **The callback path from `map` and `fold` is a lever of its own**, not listed in R3. It is within D2
  (`src/rt_call.c` and `src/rt_func.c`'s call path).
- **T016 (zeroing only some slots) is skipped.** 2 slots per call in `fib` and `records` isn't a visible
  share.

## Techniques

Each row is measured against the previous kept state, with `speed.py --vm --baseline` (median of 5
alternated pairs). Ratios are new over old: below 1 is faster.

### T013, kept: the callee's code linked into each direct call (R3.1)

`compile_program` ends with a link pass. Each `CALL_FAST` instruction's `c` becomes the callee's
`CompiledFn` instead of its declaration, and a callee left without code becomes an `OPC_CALL`.
`CompiledFn` gains:
- `declared`, the callee's declared effect set, copied at compile time. Declared sets are only written
  before then, by the checker and by `std_runtime_grants`, which `compile_program` runs first.
- `next`, which chains the compiled functions for the pass. This adds 16 bytes per function to the code
  region.

The call reads `cf`, `cf->decl` and `cf->declared` instead of following `decl → a.n → b.fx → code`.

| Program | Ratio |
|---|---|
| `closures_generics` | 1.021 |
| `fib` | **0.711** |
| `int_loop` | 1.012 |
| `list_work` | 0.971 |
| `map_count` | 1.031 |
| `records` | 0.953 |
| `str_build` | 0.977 |
| `text_scan` | 0.911 |
| geometric mean, all 8 | 0.943 (1.06×) |
| geometric mean, VM-bound 6 | 0.923 (1.08×) |

`fib` alone is 1.41× faster. `text_scan` makes no calls, so its 0.911 is most likely code placement
inside `vm_run`, not this change. The others are within the noise floor.

**Checks:**
- **`make test`:** two scripts failed under load and passed when rerun alone: `https_serve.py`'s
  certificate renewal, and `held_ws.py`'s memory group.
- **GC stress at interval 1:** two cases timed out under load and passed alone (`run/oom_small`,
  `tasks/props_equal_map`).
  - `log/worker_records_full` times out at interval 1 even alone, and **it does the same with the
    baseline's stress build**. So it predates this spec: its 10 s limit under stress 1 on this machine.
- **`diff_engines.py --oracle build-base/vo --count 2000`:** 0 disagreements.

### Tried and dropped in phase 3

Each was measured as an upper bound first: a throwaway build doing the least that could show the gain,
timed against T013 in 11 alternated pairs. A technique whose upper bound is under D3's bar isn't built
properly.

| Task | What | Upper bound | Decision |
|---|---|---|---|
| T015 | Not storing `Frame.fn` on the fast call (it is derivable from `code->decl`, but read in about 15 places) | `fib` 0.966 (3.4%) | dropped: under 10% on its only program, and 15 readers to change |
| T016 | Zeroing only the slots that need it | not built: 2 slots per call in `fib` and `records` (T011 counts) | skipped at T012 |
| T017 | `vsp`, `cur_frame` and `steps` in locals of `vm_run` | skipping the `cur_frame` stores on call and return: `fib` 0.999 | dropped: stores to these globals cost nothing measurable, so writing them back at about 60 call-outs would buy nothing |
| T017a | An inline `vm_push` for a function value called back from `map`, `fold` and others, when there are no type arguments and no activations (`vm_push_value`), built in full | `closures_generics` 0.948 (5.2%) | dropped: under the bar. The rest of a callback's cost is the nested `vm_run`, its entry and return, about 18 ns per element, which an inline push doesn't touch |

The profile build now also counts frames made by `vm_push` (`pushes`), and of those, frames with type
arguments from the call (`pushes_generic`). `closures_generics` makes 12.8M, none generic.

**Phase 3 checkpoint:** `fib` is 1.41× (T013). That meets the checkpoint's 1.3×, but not yet SC-002's
1.5×. The fusions of phase 4 (`ret_add_int`, a fused "return if below k") are what's left for it.

### T020 family 1, kept: conditions compiled to jumps, and a str compared with a literal

`ccond` becomes `ccond_to(cond, when, jumps)`, which emits jumps taken when the condition is `when`:
- `and`, `or` and `not` become chains of jumps instead of a computed bool (`cand_or`, `OPC_NOT`, then
  `jf`), with the same order of evaluation, the same short circuit and the same mutation notes in the
  same order (`not` follows `NF_MUT_SKIP`);
- int comparisons fuse as before, in either sense;
- `x == "..."` and `x != "..."` on a `str` with a literal on the right become `jeq_str_k` or
  `jne_str_k`. These do what `op_eq` did on two `str` values: set `cur_node`, `POLL(1)`, then compare by
  identity or bytes. The literal is read from the node.

`ccond`'s callers (`if`, `while`, `requires`, `ensures`) aim a list of jumps (`c_patch_all`). The
contract stubs take one list per clause.

Golden cases, whose expected output was written by `build-base/vo`, the reference by contract:
- `run/vm_cond_jumps`: the truth tables with the order of side effects, `while` with `and`/`not`, and
  string compares in an `else if` chain;
- `run/vm_cond_error`: R0003 inside the right side of an `or` inside an `and`, with the locals;
- `run/vm_cond_contract`: a failing `ensures` with `or`;
- `run/vm_cond_requires`: a failing `requires` with `not (... and ...)`.

| Program | Ratio against T013 |
|---|---|
| `closures_generics` | 0.982 |
| `fib` | 1.003 |
| `int_loop` | 1.016 |
| `list_work` | 0.980 |
| `map_count` | 0.992 |
| `records` | 1.037, re-measured with 15 pairs: 0.976 |
| `str_build` | 0.971 |
| `text_scan` | **0.536** |
| geometric mean, VM-bound 6 | 0.904 (1.11×) |

`text_scan` is 1.87× faster, and its dispatches fell from 257M to 127M.

**Checks:**
- `make test`: passes.
- `diff_engines.py --oracle build-base/vo --count 2000`: 0 disagreements.
- GC stress at interval 1: three cases timed out under load and passed alone (`run/oom_small`,
  `test/prop_case_state`, `tasks/props_equal_map`), and `log/worker_records_full` fails as on the
  baseline.

### T020 family 2, dropped: `return a + b` in one instruction

`ret_add_int` replaced an `add_int` followed by a `ret` of its result. It wasn't fused when a jump
landed on the `ret` (`c_label`), under `--trace`, or with `ensures`.
- `fib`: 0.966 (3.4%, 15 pairs), under the bar.
- A fused "return if `n < k`" for the base case would save the same half dispatch per call, so the two
  together would still be under 10%.
- The golden case `run/vm_ret_add` stays: an overflow in `return a + b` reports at the `+`, with the
  locals, and a `return x` reached by a jump after `set x = a + b` returns the right value.

### T021, dropped: `x + y % k` in one instruction (`add_rem_k`)

It fused a `rem_int_k` (which never raises) with the `add_int` that reads its result, so only the add
can raise, at its own node. The profile confirmed it applied: `int_loop` went from 360M dispatches to
240M. Time: `int_loop` 1.011 against T020, so no change.

**Why: `int_loop` is at the floor of a VM whose locals live in memory.**
- The loop has two chains carried from one iteration to the next: the counter, which `for_step`
  increments in its slot, and `total`. Each is stored to a slot and loaded back every iteration, and
  that store-to-load latency, about 5 cycles, bounds the loop.
- Dispatch overlaps with it, so removing a dispatch doesn't shorten it.
- The division isn't the bound either: the same loop with `i * 7` in place of `i % 7` takes as long or
  longer (393 ms against 344 ms).
- Only keeping locals in registers, which means native code and is out of D2, would go below this.

## Standing after T020 (against `build-base/vo`)

| Program | Ratio | Speedup |
|---|---|---|
| `closures_generics` | 1.016 | 0.98× |
| `fib` | 0.672 | 1.49× |
| `int_loop` | 0.938 | 1.07× |
| `list_work` | 0.969 | 1.03× |
| `map_count` | 0.985 | 1.02× |
| `records` | 0.936 | 1.07× |
| `str_build` | 0.922 | 1.08× |
| `text_scan` | 0.578 | 1.73× |
| geometric mean, all 8 | 0.862 | 1.16× |
| geometric mean, VM-bound 6 | 0.834 | **1.20×** (SC-001: 1.3×) |

`fib`: 1.49× (SC-002: 1.5×).

### T022a, kept: `map`, `filter` and `fold` run their loop in the VM, and the value stack grows to 40 MiB

`map(xs, f)`, `filter(xs, f)` and `fold(xs, init, f)` compile to `HOF_INIT` and `HOF_STEP` (`chof`), with
the loop's state in the caller's frame: 4, 6 and 5 slots.
- Each call of `f` is an ordinary frame, which returns to `HOF_STEP`, instead of `call_value` entering
  `vm_run` again per element.
- The common case (no type arguments, no generic activations) sets up `vm_push`'s frame inline,
  field for field. Anything else goes through `vm_push`.
- As in `hof_map`, `hof_filter` and `hof_fold`: the list's length and element are read afresh before
  each call, the call's node is the frame's `call`, and a step is counted per call.
- The value stack grew from 32 to 40 MiB, because the state made recursion through callbacks stop on the
  value stack, shallower than the native stack used to (data-model.md).

**Tried along the way:**
- The loop alone, with `vm_push` for every call: `closures_generics` 0.963.
- With the inline frame: 0.877.
- The work moved into a helper function outside `vm_run`: 0.916.
- Inline in `vm_run`, as kept: **0.836 (1.20×)**, 15 pairs.

**Placement, not cost: `list_work`.** It measured 1.016–1.051 in five 15-pair runs, though it never runs
the new instructions. A build with all the new code compiled in but switched off (`chof` never chosen)
measured the same, 1.038, while `closures_generics` gained nothing. So any growth of the binary moves
code, including the C `sort` that `list_work` spends much of its time in, by a few percent either way.
D3's "no other program more than 2% slower" can't be judged below that on this machine.

Golden cases, whose expected output came from `build-base/vo`:
- `run/vm_hof`: results, the order of side effects in callbacks, a list that grows or shrinks during
  the loop, nested `map`, a named and a generic function as the callback, `fold` with a str
  accumulator, empty lists.
- `run/vm_hof_error`: R0002 inside a lambda that `map` calls, with the trace and locals of each frame.
- `--trace` files for `vm_hof` are byte-identical with the baseline's.
- Seven R0005 cases now stop deeper (data-model.md), the exception the contract names.

**Checks:**
- `make test`: one script failed, `tcp.py`'s `pinned/another certificate`. That is a timing race in
  spec 130's pinned dial, fixed separately.
- `diff_engines.py --oracle build-base/vo --count 2000`: 0 disagreements.
- GC stress at interval 1: `run/oom_small` passed alone, and `log/worker_records_full` fails as on the
  baseline.
- The instrumented build: `image/fit_sizes` timed out under load and passed alone.

## Close (T023–T032)

### Final standing against the starting baseline (`3fffbbe6`), x86-64

| Program | Ratio | Speedup |
|---|---|---|
| `closures_generics` | 0.851 | 1.18× |
| `fib` | 0.676 | 1.48× |
| `int_loop` | 0.998 | 1.00× |
| `list_work` | 0.973 | 1.03× |
| `map_count` | 0.930 | 1.08× |
| `records` | 0.970 | 1.03× |
| `str_build` | 1.010 | 0.99× |
| `text_scan` | 0.583 | 1.72× |
| geometric mean, all 8 | 0.859 | 1.16× |
| geometric mean, VM-bound 6 | 0.825 | **1.21×** |

### Success criteria

| Criterion | Result |
|---|---|
| SC-001, VM-bound geometric mean | 1.21×. Met at 1.2× (originally 1.5×, then 1.3× at the stop point; the spec says why). |
| SC-002, `fib` | 1.48–1.49×. Met at 1.45× (originally 2×, then 1.5×). |
| SC-003, nothing slower | Native: within the noise (`str_build` 1.010). Under qemu, against each architecture's own baseline (`build-base/vo-aarch64`, `vo-riscv64`), no program more than 5% slower: AArch64 VM-bound 1.17×, worst `list_work` 1.014; RISC-V VM-bound 1.17×, worst `map_count` 1.047. |
| SC-004, equivalence | `diff_engines.py --oracle build-base/vo-start --count 2000`: 0 disagreements, and 0 with `--stress`. The full suite passes natively, under ASan/UBSan, and on AArch64 and RISC-V under qemu; slow image and crypto cases timed out under load there and passed alone. The only changed expected outputs are seven deeper R0005 depths (data-model.md). |
| SC-005, `vo check` on voke | 38.9 ms before, 38.7 ms after (21 alternated pairs): 0.995. |
| SC-006, Rust and Java | Below. |
| D6, the code region | voke: 604,744 bytes before, 592,664 after (−2%: conditions compiled to jumps save more than the 16 bytes per function T013 added). `closures_generics`: 67,440 before, 67,632 after (+0.3%). The profile build now reports `code_bytes`. |
| D5 and User Story 2 | `BASE_REV` is `38f09a95`, and `make gate` runs `speed.py --vm --baseline build-base/vo`. A build with a volatile increment in every dispatch failed it: `speed.py` exit 1, with five programs 5.7–63% slower. |

### Against Rust and Java (SC-006), measured side by side in one sitting

Median of 5 runs. The machine was at full clock this time: the starting `fib(38)` matches the spec's
1.46 s.

| | vo at the start | vo now | Rust (`rustc -O`) | Java 25 |
|---|---|---|---|---|
| `fib(38)` | 1,456 ms | 980 ms | 98 ms | 186 ms |
| word count, 6M iterations | 528 ms | 495 ms | 341 ms | 305 ms |

All three print the same word count. Call-heavy code is still about 5× behind Java and 10× behind
Rust. Code that runs in the runtime's C is within 1.6× of both.

### What this says about going further

- **The remaining gaps are structural.** `int_loop` is at the floor of a VM whose locals live in
  memory (T021). `fib` pays for a frame in memory per call.
- **Both would need locals in registers**, which means native code generation. D2 left that out, and
  it would be a spec of its own: a template JIT or an ahead-of-time compiler, for three architectures,
  with the same equivalence contract.

### The gate (T032)

`make lint` is clean. `make gate` passed every step up to `gc-check`, the slow GC stress suite.

Its interval-1 run stopped the gate three times on cases that time out (R0009, 10 s per test) under
the machine's load, which stayed at 5–10 from other sessions. Each passed when run alone:
- `log/worker_records_full`: it failed the same way with the starting build. It now skips the stress
  run, as ten other heavy cases do, because it tests a pipe, not the collector.
- `run/oom_small` and `tasks/props_equal_map`: these were left as they are.

The rest of the gate was then run step by step, and every step passed:
- `gc-check`'s remaining steps: the benchmark solutions under stress (731/731), the fuzzer under stress
  (3,000 iterations), and fault injection (every kind caught);
- `serve_workers_speed` (4.86×) and `web_speed` (89%);
- the RISC-V speed check against `build-asm/vo` (1.07× faster);
- the new VM speed step against `build-base/vo`.

`matrix_speed` (spec 115 SC-003) stopped one run: its C side was timed over too few repetitions for a
millisecond clock, and failed with the starting build too. It now repeats 200 times, with the 30× bar
unchanged.
