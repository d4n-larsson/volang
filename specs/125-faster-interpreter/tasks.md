---

description: "Task list for vo-lang spec 125: a faster interpreter"
---

# Tasks: a faster interpreter

**Input**: design documents in `specs/125-faster-interpreter/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R10), data-model.md, contracts/equivalence.md,
quickstart.md

**Tests**: required (constitution IV, spec FR-001). Each engine change is checked by:
- the full suite, unchanged;
- GC stress at interval 1;
- 2,000 generated programs against the baseline binary;
- the eight speed programs.

Each fused family also gets golden cases for an error inside the fusion.

**Organization**:
- **Phase 1 (setup):** the measuring tools.
- **Phase 2 (foundational):** the starting figures and the stop point. Every engine change depends on
  these.
- **US1 (P1), the same program runs faster:** phases 3 to 5, one per family of techniques (calls,
  fusions, instruction size).
- **US2 (P2), the speed stays:** phase 6, the baseline moves and the gate checks it.
- **Phase 7:** the other platforms, SC-005, the CHANGELOG and the gate.

## Conventions

- **One technique per commit**, each with its own `results.md` row (research R10).
- **Before a technique is kept:** `make test`, `tests/run.sh --stress 1`,
  `python3 tests/diff_engines.py --oracle build-base/vo --count 2000`, and
  `python3 tests/speed.py --vm --baseline build-base/vo`.
- **Keeping a technique:** it is kept if it meets D3's bar against the previous kept state: at least 5%
  on the geometric mean of the eight, or at least 10% on one program with no other program more than 2%
  slower.
  - Otherwise revert it and record its numbers under "Tried and dropped" in `results.md`.
- **At each kept commit:** `make instrumented`, `make ARCH=aarch64` and `make ARCH=riscv64`.
- **Layout changes:** a change to `Instr`, `Frame` or `CompiledFn` updates its `CHECK_OFFSET` and
  `CHECK_SIZE` lines in `src/vo.h`. Their layout and rules are in data-model.md.
- **Behaviour:** what must stay byte-identical is `contracts/equivalence.md`.
- **Timing:** measure on an idle machine, and never with two suites running at once.
- **Commits:** only when the user asks, as in earlier specs.

---

## Phase 1: Setup (the measuring tools)

**Purpose**: measure the VM rather than startup, compare against a baseline that follows `BASE_REV`,
and count opcodes.

- [X] T001 [P] Create `tests/speed/vm/` with copies of the six `tests/speed/*.vo` programs, scaled so
  each takes 0.5–2 s with `bin/vo run` on `build/vo` today (research R6).
  - `fib.vo` runs `fib(35)`, as the spec's D4 says.
  - `int_loop`, `list_work`, `closures_generics`, `map_count` and `str_build`: raise the outer loop count
    only, keeping each loop body as it is.
  - Each gets a `.out` with the expected output and a `.py` that prints the same, as the old ones do.
  - Leave `tests/speed/*.vo` untouched: spec 004's and 008's checks use them.
- [X] T002 [P] Create `tests/speed/vm/records.vo`, `.py` and `.out`: building and reading records, as
  handlers do with requests (D4).
  - In a loop, build a record of five or six fields (ints and a str), passing it to a function that
    reads three fields and returns an int computed from them.
  - Also set a field with `set r.f = ...`, and keep a running checksum modulo 1000000007.
  - Size it to 0.5–2 s. No maps or string building in the loop, so that it measures the VM.
- [X] T003 [P] Create `tests/speed/vm/text_scan.vo`, `.py` and `.out`: a character loop over a string
  with `match` on characters, as a hand-written parser does (D4).
  - Build one text of about 200 KB once, from a fixed mix of words, digits, spaces and punctuation.
  - Then, in a loop of rounds, scan it with `for c in text`, using a `match` or an `if` chain on `c` to
    count words, digits and lines, and a small state machine (in a word or not).
  - Print the counts. Size it to 0.5–2 s.
- [X] T004 Add `--vm` to `tests/speed.py`: it reads programs from `tests/speed/vm/` instead of
  `tests/speed/`, for every mode that takes a program list (`--baseline` at least).
  - Check each program's output against its `.out` before timing it.
  - Update the docstring.
- [X] T005 [P] Add `--oracle PATH` to `tests/diff_engines.py` (research R7).
  - With it, run `one()` with that binary in place of `build-oracle/vo`, give both binaries the migrated
    source (`new_src`), and skip `without_positions`.
  - Without it, the behaviour is unchanged.
  - Update the docstring and `--help`.
- [X] T006 Make `make baseline` follow `BASE_REV` in `Makefile` (research R8).
  - When `build-base/src` exists but its `HEAD` isn't `BASE_REV`, run
    `git -C build-base/src checkout --detach $(BASE_REV)` and rebuild `build-base/vo`.
  - Keep it built once otherwise, and keep `clean` leaving it alone.
- [X] T007 Add a `PROFILE=1` build to `Makefile` (directory `build-profile`, `-DVO_PROFILE`), alongside
  `STRESS` and `UBTRAP` (research R2).
- [X] T008 Under `#ifdef VO_PROFILE` in `src/vm.c`, count each dispatch by opcode and each pair of
  consecutive opcodes in `NEXT` and `JUMP`, plus calls, returns and slots zeroed (data-model.md
  "Profile counts").
  - At exit, write one JSON object to stderr: `{"ops": {...}, "pairs": {...}, "calls": N, "returns": N,
    "slots_zeroed": N}`. Names are the handler names without `op_`.
  - A non-profile build must compile to the same code as before: check that `build/vo` is
    byte-identical with and without the change.
- [X] T009 Create `tests/vm_profile.py`. It runs `build-profile/vo` on each `tests/speed/vm/*.vo` and
  prints, per program, the top 20 opcodes and top 20 pairs with their shares, and the share of
  dispatches that are calls and returns.

**Checkpoint**: `speed.py --vm --baseline build/vo` runs all eight with ratios of about 1.00;
`diff_engines.py --oracle build/vo --count 200` reports 0 disagreements; `vm_profile.py` prints counts.

---

## Phase 2: Foundational (starting figures, stop point)

**Purpose**: the baseline that every later step is measured against, and the decision whether the
targets are reachable.

⚠️ No engine change starts before this phase is done.

- [X] T010 Set `BASE_REV` in `Makefile` to the commit that contains Phase 1, the last one before any
  engine change, and run `make baseline`.
- [X] T011 Create `specs/125-faster-interpreter/results.md` with the starting figures:
  - the eight programs on `build-base/vo` (median of 5 alternated runs);
  - `fib(38)` and the 6M-iteration word count, against the spec's Rust and Java figures (SC-006);
  - voke's `vo check` time (SC-005), and voke's `--mem-stats` code region (D6);
  - the `vm_profile.py` output for all eight.
- [X] T012 Write the stop-point analysis in `results.md`:
  - from the counts, estimate the share of time in calls and returns, and in the most frequent
    unfused pairs, for the six VM-bound programs;
  - say whether SC-001 (1.5×) and SC-002 (2× on `fib`) look reachable within D2.
  - **If they don't, stop and report to the user with a proposed smaller target, before any engine
    change** (spec, Assumptions).

**Checkpoint**: the user has seen the starting figures and the stop-point analysis. Phase 3 starts only
on a "go".

---

## Phase 3: User Story 1, calls and returns (Priority: P1) 🎯 MVP

**Goal**: cheaper `op_call_fast`, `op_call_generic`, `inline_enter` and `op_ret` (research R3), with
`fib` as the main measure.

**Independent Test**: each kept step passes the conventions' checks, and `speed.py --vm --baseline
build-base/vo` shows its gain.

- [X] T013 [US1] Link each call's callee code into its instruction (R3.1) in `src/compile.c` and
  `src/vm.c`.
  - After `compile_program` has compiled every function, a pass over every `CompiledFn` rewrites each
    `OPC_CALL_FAST` instruction's `c` from the callee's declaration to its `CompiledFn *`.
  - `op_call_fast` reads `cf = pc->c.p` and `decl = cf->decl`.
  - Code compiled later (`call_fn` paths, tests, properties) still links, or keeps the declaration and a
    flag; check every caller of `compile_program` and of the function compiler.
  - Measure and record.
- [X] T014 [US1] Check each `Frame` field's readers (R3.2) and record them in `results.md`: `fn`,
  `code` and `targs` across `src/vm.c` (`frame_values`, `tr_call`, `tr_return`, `capture_trace`),
  `src/rt_effects.c`, `src/interp.c`, `src/gc.c` and `src/rt_call.c`.
- [X] T015 [US1] Trim the frame header in `src/vo.h` and `src/vm.c`, as far as T014 allows (R3.2).
  - Candidates:
    - not storing `targs` on the fast path where it's provably 0 and nothing reads it there;
    - deriving `fn` from `code->decl`, or `code` from what the return path already has.
  - Update `CHECK_OFFSET` and `CHECK_SIZE`. Spec 004's contract, which names a 64-byte header, stays as
    history; record the new size in `results.md`.
  - The `vm_recursion_200k` golden case must still pass.
  - Measure and record. Drop the change if it doesn't meet the bar.
- [X] T016 [US1] (Skipped at T012: 2 slots zeroed per call in `fib` and `records` is no visible share.) Zero only the slots that need it (R3.3), only if T011's counts show `slots_zeroed` per
  call is above the parameter count by a visible share.
  - The compiler records in `CompiledFn` which slots can be read before they are written, or which
    `frame_values` can list. Only those are zeroed.
  - Golden cases first, in `tests/cases/run/`: a runtime error inside a function with many locals,
    some not yet assigned at the error, called after another call left other values in those slots.
    Its report must be identical on `build-base/vo`.
  - Measure and record, or record why it was skipped.
- [X] T017 [US1] Prototype keeping `vsp`, `cur_frame` and `steps` in locals of `vm_run` (R3.4), on a
  scratch branch, for `op_call_fast`, `inline_enter` and `op_ret` only, written back before every
  `goto` to a handler that calls out.
  - Measure `fib` and `int_loop`.
  - If the gain on `fib` is under 10%, drop it and record the numbers.
  - If it is over 10%, extend it to every handler that calls out of the loop, as one commit. Every
    handler that calls a C function, can raise, or allocates must write back first, and GC stress at
    interval 1 must pass. Enter it in plan.md's Complexity Tracking with its measured gain.

- [X] T017a [US1] A cheaper callback path from `map`, `fold`, `filter` and `sort_by` into the VM (found
  at T012): profile `closures_generics` with a count of `call_fn` entries per element. Look for work in
  `call_fn` (`src/rt_call.c`, `src/rt_func.c`) and `vm_push` that doesn't change between elements of one
  builtin call, such as resolving the closure's code and effects, and do it once per builtin call.
  Measure and record.

**Checkpoint**: `fib` is at least 1.3× on its own, or `results.md` says why not and what is left for
Phase 4.

---

## Phase 4: User Story 1, fused instructions (Priority: P1)

**Goal**: fuse the most frequent unfused pairs from T011's counts (research R4).

**Independent Test**: each family's error golden cases pass, report for report, against
`build-base/vo`, and its speed gain is recorded.

- [X] T018 [US1] From the T011 counts, list in `results.md` the candidate pairs, most frequent first,
  with the count share of each across the six VM-bound programs.
  - Mark which ones may be fused: at most one part can raise, and no jump target can fall between the
    two.
- [X] T019 [P] [US1] Before each family's fusion, add golden cases in `tests/cases/run/` (one `.vo`,
  `.cmd`, `.out`, `.code` each) that raise inside the part that can raise.
  - Examples: an overflow in `return a + b` for `ret_add_int`, and an index out of range in
    `xs[i] + k` for an `index_list` fusion.
  - Write the expected output from `build-base/vo`'s run, which is the reference by contract.
- [X] T020 [US1] Implement the first family. `ret_add_int` and `ret_sub_int` (R4) are expected to lead
  for `fib`.
  - The peephole goes in `src/compile.c`, where the second instruction is emitted, with new `OPC_*`
    values in `src/vo.h` and handlers in `src/vm.c` (`ops[]` table and `vm_ops_trace`).
  - Under `--trace`, `ret` fusions must still write the `return` record: give each fused return a
    tracing handler, or don't fuse when `tr_on`.
  - Measure and record.
- [X] T021 [US1] Implement the next families in count order, one commit each, until a family no longer
  meets D3's bar.
  - Candidates from R4: `get_field` with an integer operation or comparison; `index_list` with an
    integer operation; `for_str_step` with `jeq_k`.
  - Added at T012, in order of expected gain:
    - a compare with a string constant and branch (`loadk` + `eq` + `jf`/`jt`), with a byte compare
      when the constant is one character (`text_scan`);
    - building a record in one instruction (`new_record` + its `set_field`s);
    - `rem_int_k` (with k not 0 or -1, so it can't raise) fused with `add_int` (`int_loop`).
  - Each gets T019's golden cases first. Record each, kept or dropped.

**Checkpoint**: SC-001 and SC-002 are measured. If they are met, Phase 5 is skipped and recorded as
"not needed".

---

## Phase 5: User Story 1, instruction size (Priority: P1, only if a gap remains)

**Goal**: 24-byte instructions with the node in a side table (research R5), only if Phases 3 and 4
leave SC-001 or SC-002 unmet.

- [X] T022 [US1] (Not attempted: the speed programs' hot loops fit in L1 at 32 bytes per instruction, and `int_loop` showed that the remaining cost is memory latency, not instruction fetch; results.md.) On a scratch branch, move `Instr.node` to a per-function side table in `CompiledFn`.
  - `cur_node` then holds the instruction, and is resolved to its node only when a report or a poll
    needs it.
  - Check every reader of `cur_node` (`rt_poll`, `rt_oom_live`, the runtime error paths and `tick`).
  - Measure on the eight programs and on voke's `vo test`.
  - Keep it only by D3's bar. Record `--mem-stats` before and after (D6) either way.

---

## Phase 6: User Story 2, the speed stays (Priority: P2)

**Goal**: a later change that slows the VM by more than 5% fails `make gate` (D5).

**Independent Test**: a deliberately slowed build fails the gate's new speed step.

- [X] T023 [US2] Set `BASE_REV` in `Makefile` to this spec's last engine commit, and update the comment
  above it (spec 125 D5).
- [X] T024 [US2] Add the step `@echo "== gate: VM speed against the baseline (spec 125)" && $(MAKE) -s
  baseline && python3 tests/speed.py --vm --baseline build-base/vo` to the `gate` target in `Makefile`.
- [X] T025 [US2] Run the User Story 2 check once and record it in `results.md`, but don't commit the
  slowed build.
  - Add a no-op volatile increment to `NEXT` in `src/vm.c`, rebuild, run the T024 step, and confirm it
    exits 1.
  - Then revert.

---

## Phase 7: Polish and cross-cutting

- [X] T026 [P] Compare speed on ARM64 and RISC-V under qemu (R9).
  - Build the baseline for each (`make baseline ARCH=aarch64`, `ARCH=riscv64`, producing
    `build-base/vo-aarch64` and `build-base/vo-riscv64`; extend `Makefile` for it).
  - Run `speed.py --vm --baseline <base> --new <new>` with `VO_BIN` for each.
  - Record the results. No program may be more than 5% slower (SC-003).
- [X] T027 [P] Run the full suite on the AArch64 and RISC-V builds, and `make instrumented`, on the
  final commit.
- [X] T028 [P] Measure SC-005 (voke's `vo check` within 5% of T011) and D6 (code region not larger), and
  record them in `results.md`.
- [X] T029 Run `python3 tests/diff_engines.py --oracle build-base/vo-start --count 2000`, and with
  `--stress`, on the final commit: against the starting baseline, not T023's.
  - Before T023, copy T010's binary to `build-base/vo-start` for this.
- [X] T030 Finish `results.md`:
  - the final table for the eight programs;
  - SC-001 to SC-006, each with its figure;
  - `fib(38)` and the word count against Rust and Java;
  - every technique, kept or dropped, with its numbers.
- [X] T031 Add a CHANGELOG entry under "## Unreleased" in `CHANGELOG.md`: "faster function calls and
  loops", with the measured speedups for `fib` and the geometric mean (FR-008).
  - No user-facing docs change.
- [ ] T032 Run `make gate` and `make lint`, and set the spec's **Status** to Implemented in
  `specs/125-faster-interpreter/spec.md`.

---

## Dependencies and execution order

- **Phase 1:** T001–T003 and T005 are independent [P]. T004 needs T001–T003. T008 needs T007, and
  T009 needs T008.
- **Phase 2** needs all of Phase 1. **T012 is a stop point that needs the user's go.**
- **Phase 3** needs Phase 2. Its steps run in order (T013 → T017), each measured against the previous
  kept state.
- **Phase 4** needs Phase 3, because the pair counts change once calls change: rerun `vm_profile.py`
  before T018.
- **Phase 5** only if a gap remains after Phase 4.
- **Phase 6** needs all engine work (Phases 3–5) to be finished.
- **Phase 7:** T026–T028 are independent [P], and T029–T032 follow in order.

### Parallel opportunities

- Phase 1: T001, T002, T003 and T005 touch different files.
- Phase 4: T019's golden cases for different families can be written together.
- Phase 7: T026, T027 and T028.
- **Speed measurements never run in parallel with each other or with a suite.** Timing needs an idle
  machine.

### Parallel example: Phase 1

```text
T001 tests/speed/vm/ copies
T002 tests/speed/vm/records.*
T003 tests/speed/vm/text_scan.*
T005 tests/diff_engines.py --oracle
```

## Implementation strategy

- **MVP:** Phases 1–3. The tools, the baseline and the call-path changes. `fib` alone should show most
  of the gain, so this is the first point worth a release.
- **Then** Phase 4 fusions, until a family no longer pays.
- **Phase 5** only if a gap remains.
- **Phase 6 always**, so whatever was gained stays.
- **At every phase boundary** the suite, stress, the generated programs and `results.md` are current,
  so the work can stop at any boundary with a correct, faster VM.
