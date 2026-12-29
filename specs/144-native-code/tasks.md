---

description: "Task list for vo-lang spec 144: native code"
---

# Tasks: native code for the functions a program runs

**Input**: design documents in `specs/144-native-code/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R11), data-model.md, contracts/equivalence.md,
quickstart.md

**Tests**: required (constitution IV). They come first, and phase 1 is nothing else. They pass on the
interpreter from the start, since nothing observable changes, so each is instead shown to fail against a
deliberately broken sequence (plan, Complexity Tracking).

**Organization**: the plan's phases. Its speed phase is split into the two user stories, so from phase 3 on the
numbers here are one higher than there.

- **Phase 1 (setup):** what would catch a mistake.
- **Phase 2 (foundational):** the generator, x86-64, complete before fast.
- **Phase 3 (US2, P1):** it runs where executable memory is refused. Before US1, because it is what makes
  shipping US1 safe.
- **Phase 4 (US1, P1):** the same program runs faster.
- **Phase 5:** release on x86-64.
- **Phase 6:** ARM64.

## Conventions

- **After each task that changes `src/`:** `make quick`, `python3 tests/diff_engines.py --oracle
  build-interp/vo --count 2000`, and `tests/run.sh --stress 1 tests/cases/run tests/cases/tasks`.
- **At each checkpoint:** everything under "Behaviour" and "Safety" in quickstart.md.
- **Never two suites at once.** Speed is measured in three rounds (research R1).
- **`contracts/equivalence.md` is the rule** for every sequence: hand over before the first effect, no
  errors of its own, slots current.
- **Commits:** when the user asks.

---

## Phase 1: Setup (what would catch a mistake)

**Purpose**: the reference build, the cases and the safety checks, before there is anything to check.

- [X] T001 Add `NATIVE=0` to `Makefile`: `-DVO_NATIVE=0`, built in `build-interp/`, or in
  `BUILD-interp/` together with `STRESS`, `INSTRUMENTED`, `UBTRAP`, `PROFILE` or another `ARCH`
  (research R6 needs the instrumented one). Until phase 2 the result behaves as `build/vo`.
- [X] T002 [P] Golden case `tests/cases/run/native_int.vo`: each integer instruction that hands over
  (add, subtract, multiply, negate, divide, remainder; two slots and slot with constant) raising R0001 or
  R0002, inside a loop and three calls deep, so that the report lists locals changed in the loop.
- [X] T003 [P] Golden case `tests/cases/run/native_index.vo`: R0003 on reading and on writing a list
  element, at -1, at the length and at the smallest integer; R0004 on a map.
- [X] T004 [P] Golden case `tests/cases/run/native_values.vo`: the arithmetic whose machine form is
  subtle, printed rather than raised: division and remainder by constants (1, 2, 7, 10, 2^31, 2^62, the
  largest integer and negative ones) of values at both ends of the range, products near overflow, and
  comparisons and jumps at the ends of the range.
- [X] T005 [P] Golden case `tests/cases/run/native_slots.vo`: functions with more slots than registers,
  values kept across calls, builtins and nested loops, a parameter used after a call, `break` and
  `continue` out of loops whose variables are in registers, and offsets over 127 bytes.
- [X] T006 [P] Golden cases `tests/cases/run/native_calls.vo` and `native_stack.vo`: mutual recursion, a builtin that runs vo
  code which fails (`sort_by`, `map`, `filter`, `fold`, `any`), such a builtin inside another's callback,
  `try` passing an error through several calls, and R0005 from each kind of call.
- [X] T007 [P] Golden cases `tests/cases/run/native_steps.vo` and `native_steps_calls.vo` with `--timeout 1`:
  loops that only count, loops of builtins with and without callbacks, and code that only calls each stop with
  R0009. All pass their 65,536th step many times before.
- [X] T008 Create `tests/native.py` with three checks, and add it to `make test`'s scripts:
  - **values:** `native_values.out` is what Python computes;
  - **maps:** while a program runs, no line of `/proc/PID/maps` is both `w` and `x`;
  - **refused:** the `tests/cases/run` cases pass under `prctl(PR_SET_MDWE, PR_MDWE_REFUSE_EXEC_GAIN)`,
    which children inherit; skipped with a message when the kernel lacks it (before Linux 6.3).
- [X] T009 Show that the cases and checks can fail: run T002–T008 against the prototype
  (`prototype/native-x86-64.patch`), as it is and with one sequence broken at a time. Every breakage must
  be caught by at least one case or shown to be unobservable. Record the table in
  `specs/144-native-code/results.md`.
- [X] T010 Starting figures in `specs/144-native-code/results.md`: `tests/speed.py --vm` with
  `build-interp/vo` against `build/vo` in three rounds (the noise floor), helpdesk's start, and the
  executable's size.

**Checkpoint**: the suite passes on `build/vo` and `build-interp/vo`, and every breakage in T009 that can be
observed is caught.

---

## Phase 2: Foundational (the generator, x86-64)

**Purpose**: complete and correct. Speed isn't judged here.

- [X] T011 `SYS_mprotect` in `src/platform/x86_64.h` (10), `aarch64.h` and `riscv64.h` (226), and
  `sys_make_executable` in `src/sys.c`.
- [X] T012 The encoder `src/native_x86_64.c`, at most 800 lines, with its interface in `src/native.h`:
  moves, arithmetic with the overflow jump, the upper half of a product, compares, jumps and their
  later patching, loads and stores, calls. Bytes are written through `unsigned char *` only.
- [X] T013 The encoder's self-test (research R6): `tests/native/encoder_x86_64.c` emits every
  form with registers below and above 8, displacements and constants on both sides of 127 and 2^31, and
  `r12`/`r13` as bases, next to the text of each. `tests/native.py` assembles the text and compares the
  bytes.
- [X] T014 `CompiledFn` in `src/vo.h` gains `orig`, `nat` and `entry` (data-model.md); `CF_HDR` and its
  checks follow.
- [X] T015 `src/native.c`: the opcode of an instruction from its handler, what each instruction reads and
  writes, liveness, the choice of registers (research R5).
- [X] T016 `native_start` in `src/native.c`, called after `pure_calls_link` in `src/compile.c`: size, map,
  fill, protect, and only then write the entry handlers. Nothing is generated with `--trace`,
  `--coverage`, `--mutate`, `VO_NATIVE=0`, or without an encoder.
- [X] T017 `op_enter` in `src/vm.c`: run native code from here, then either return from the frame or go on
  with `orig` of the instruction handed over.
- [X] T018 Inline integers, comparisons, jumps and loop steps in `src/native.c`, with everything else
  handed over. The first point where programs run natively.
- [X] T019 Inline direct calls and returns, including remembered calls whose credit is gone.
- [X] T020 Inline fields, list elements, `len`, tags, payloads and floats. In `GC_STRESS_BUILD` a field
  read goes through a helper that checks the object, as `op_get_field` does (research R6).
- [X] T021 Helpers for the rest of research R4's kind 2. The one for builtins puts back the saved stack
  pointer, and every helper is followed by reading the step count again (research R7).
- [X] T022 `map`, `filter` and `fold` as a native loop around the call.
- [X] T023 The trial of research R8 on `cur_node`, its result in `results.md`.
- [X] T024 The breakages of T009 again, now on `src/native.c` and `src/native_x86_64.c`:
  `tests/native/breaks.py`, its result in `results.md`.

**Checkpoint**: everything under "Behaviour" and "Safety" in quickstart.md, `make instrumented` with and
without `NATIVE=0`, and `tests/gc_faults.py`.

---

## Phase 3: User Story 2 - It still runs where executable memory is refused (P1)

**Goal**: a host that forbids executable memory runs the program as before.

**Independent Test**: `python3 tests/native.py` passes, with the refused check exercising a build that has a
generator.

- [X] T025 [US2] In `tests/native.py`, prove that the refused run took the interpreter and the ordinary run
  didn't: the first has no anonymous executable mapping, the second has one.
- [X] T026 [US2] Steps cases under the same refusal in `tests/native.py`: a server with workers answers,
  and a recording made with native code replays without it, and the other way round.

---

## Phase 4: User Story 1 - The same program runs faster, unchanged (P1) 🎯 MVP

**Goal**: about twice as fast on CPU-heavy code.

**Independent Test**: `tests/speed.py --vm --baseline build-interp/vo` meets SC-001 and SC-002.

- [X] T027 [US1] Under `VO_PROFILE` in `src/vm.c`, count hand-overs by instruction, and print them per
  1,000 steps in `tests/vm_profile.py`.
- [X] T028 [US1] Hand-over counts for the speed programs and every example's tests, in `results.md`.
- [X] T029 [US1] Native generic calls in `src/native.c`, in the order T028 gives, each measured.
- [X] T030 [US1] Native calls of function values in `src/native.c`, likewise.
- [X] T031 [US1] Native `try` in `src/native.c`, likewise.
- [X] T032 [US1] SC-001, SC-002, SC-004 and SC-005 in `results.md`, in three rounds, beside Rust and Java.
- [X] T033 [US1] Requests per second on `examples/notes-api` with both builds, in `results.md`. (Planned for
  `helpdesk`, which isn't a server.)

**Stop point**: a VM-bound mean under 1.7× is reported before phase 5.

---

## Phase 5: Release on x86-64

- [X] T034 [P] `docs/security.md`: the 64th system call in S3, generated code in S4, and what happens when
  it is refused.
- [X] T035 [P] `docs/roadmap.md`: the status row, and native code out of "Out of scope for now" and the
  lines that point there.
- [X] T036 [P] `CHANGELOG.md`: the measured speedups, helpdesk's included.
- [X] T037 `make lint` in the `Makefile` fails when an encoder has over 800 lines (constitution 1.9.0).
- [X] T038 `make gate` in the `Makefile`: the hand-over limit (one per 1,000 steps), `diff_engines.py`
  against `build-interp/vo` with 10,000 programs plain and stressed, and the instrumented suite with
  `NATIVE=0`.
- [X] T039 `BASE_REV` in the `Makefile` moves to this spec's last engine commit; then `make gate`.

---

## Phase 6: ARM64

- [X] T040 The encoder `src/native_aarch64.c` with its self-test, and the cache flush in `src/native.c`
  (research R10).
- [X] T041 The full suite, `diff_engines.py` and `tests/native.py` under qemu.
- [X] T042 SC-003 on real hardware (the job `arm64` in `.github/workflows/gate.yml`). Until it is done, `native_start` generates nothing on ARM64 in a
  release.

---

## Dependencies

- T001 comes first. T002–T007 are independent of each other. T008 needs none of them. T009 needs
  T002–T008.
- Phase 2 needs phase 1's checkpoint. T012 → T013; T011, T014, T015 → T016 → T017 → T018 → T019–T022 → T023,
  T024.
- US2 (phase 3) and US1 (phase 4) both need phase 2, and not each other. Phase 5 needs both.
- Phase 6 needs phase 5 only for the gate; its encoder can be written any time after T012.

## Parallel work

T002–T007 are separate files. So are T034–T036. The rest is one file at a time by nature.

## Strategy

The MVP is phases 1 to 4 on x86-64. Phase 2 can already ship by itself if speed disappoints in one area,
since whatever has no native form still works.
