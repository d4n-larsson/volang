---

description: "Task list for vo-lang spec 115: Matrices and linear-algebra kernels"
---

# Tasks: Matrices and linear-algebra kernels

**Input**: design documents in `specs/115-matrix/`

**Prerequisites**: spec.md (amended 2026-12-13), plan.md (research R1–R10 inline)

**Tests**: required (constitution IV). Each story's golden cases land first and fail.

**Organization**:
- Phase 1 checks the plan's assumptions.
- Phase 2 builds the plumbing every story needs.
- Then one phase per story, in the plan's order of work:
  - US2 basics (P1, needed by the others);
  - US1 nearest (P1);
  - US3 solve (P2);
  - US4 bits and speed (P1, finished last because it covers every kernel);
  - US5 docs (P2).
- Each story is one change: tests, code, docs, then `make test` once.

## Changed during implementation (2026-12-13)

See results.md for the full list.
- `Match` is `Neighbor` (std.regex exports `Match`).
- Each shape rule is its own `requires` clause.
- The tests for all stories were written first, then the C file and the module.
- `matrix_seeds.py` runs the reference properties under seeds 2 to 10 in `make test`.
- `matrix_doc` is `tests/cases/doc/module_matrix`, beside the other module listings.
- `matrix_speed.py` measures solve at the spec's 200 x 200, and its `--quick` mode is a smoke check.

## Conventions

- **Surface:** exactly FR-002, with behaviour as in spec.md and arithmetic exactly as in plan R5.
  Any deviation from R5 is a plan change first.
- **The intrinsic:** `__matrix(op, a, b)` with the op numbers of plan R1. In `src/matrix.c`, one
  `enum` names the ops, and `std/matrix.vo` names them in a comment beside each call.
- **Preconditions:** private predicates in `std/matrix.vo` (`valid`, `inner_sizes_match`, ...),
  each used in a `requires`. Each R0012 path is its own small case,
  `tests/cases/library/matrix_err_<what>.*`, because a runtime error ends the program.
- **Errs:** `kind: detail`, with the texts of plan R7. They must pass `tests/message_style.py`.
- **C:**
  - Validate again before every memory access (R4).
  - Allocate first, with everything rooted, then loop without allocating (R6).
  - Call `POLL(n)` after each inner loop of `n` multiply-adds.
  - Zero warnings.
- **Doc comments:** every exported item gets one, in the house style: the first line says what it
  is, followed by `#     EXPR is VALUE` examples that `vo test` runs.
- **Golden cases:** `tests/cases/library/<name>.{vo,cmd,out,code}`, with `run {}` or `test {}` in
  `.cmd`, and one `print` per acceptance scenario, grouped by a comment line naming it.
- **Testing:**
  - `make quick AREA=matrix` between edits;
  - `make test` once at the end of each story;
  - never two suites at once;
  - `make gate` only when the user asks.
- **Reference:** `python3 tests/ref_examples.py` must report at most 15,200 tokens after every
  reference edit.
- **Commits:** one per story, only when the user asks.

---

## Phase 1: Setup and checks

- [X] T001 Confirm that spec 114 is committed and the working tree is clean in `src/check_expr.c`,
  `src/rt_call.c` and `src/vo.h`. Do not start while another session has uncommitted changes there.
  Then confirm that `B_LAST` is 144, so that 145 is free; if not, use the next free id throughout.
- [X] T002 Confirm plan R2: records are laid out in declaration order (`Record->fields[i]` is the
  i-th declared field). Find where record construction is compiled (`src/compile*.c`) and record
  the file and line in a comment at the top of `src/matrix.c`, written in T005.
- [X] T003 Confirm how `str` prints `-0.0`, `nan`, `inf` and `-inf`, by a scratch run. The
  reference's `same(x, y)` helper (T027) depends on it. If `str(-0.0)` is `"0.0"`, `same` tells the
  zeros apart with `1.0 / x`.
- [X] T004 Add the `matrix` area to `tools/quick.sh`:
  - `area_of`: `src/matrix.c|std/matrix.vo|tests/matrix_*.py` → `matrix`;
  - its case directories: the `tests/cases/library/matrix_*` cases;
  - its scripts: `matrix_speed.py --quick` (T031), which skips until it exists.

---

## Phase 2: Foundational (blocks every story)

- [X] T005 Create `src/matrix.c`:
  - a header comment (spec 115, plan R1–R7), the ops `enum`, and `Variant`/`List` helpers;
  - `long matrix_op(long op, long a, long b, Node *call)`, which switches on the op, with every op
    raising `rt_raise_c("R0007", "Unknown matrix operation.", call)` for now;
  - the R4 validators:
    - `static List *mat_data(Record *m, long *rows, long *cols, Node *call)`, which checks both
      sizes `>= 0`, `rows * cols` with `__builtin_mul_overflow`, and `len(data) == rows * cols`;
    - `static List *vec_data(List *v)`;
    - on failure, R0007 with "Internal: std.matrix wrapper passed an invalid argument.";
  - `Bits`-style double access (copy the union from `src/math.c`; do not share it).
- [X] T006 Register the builtin:
  - `src/vo.h`: `#define B_MATRIX (145)`, `B_LAST` 145, and the `matrix_op` prototype;
  - `src/check_expr.c`: `"__matrix"` in `builtin_names`, `B_COUNT` 145, and `B_MATRIX` added to
    the loose-typing branch beside `B_COLL` / `B_WORKER` / `B_ROOM_STATE`, keeping its `ponytail:`
    comment;
  - `src/rt_call.c`: `BU_MATRIX` at the end of the enum, the `_Static_assert` updated, and
    `case BU_MATRIX: return matrix_op(a0, a1, a2, call); /* spec 115 */`;
  - no `builtin_effects` entry (pure);
  - add `src/matrix.c` to the build in `Makefile` if sources are listed rather than globbed.
- [X] T007 Create `std/matrix.vo` with:
  - the module comment: what it is, the row-major layout, element access `m.data[i * m.cols + j]`,
    the advice to accept `list[list[float]]` and call `from_rows` for outside data, the errs, and
    that everything is pure;
  - `export record Matrix` (field order commented as fixed for `src/matrix.c`) and `export record
    Neighbor`;
  - the private predicates of plan R3.

  It has no functions yet.
- [X] T008 Check that `vo check` and `make quick AREA=matrix` pass with the empty module, and that a
  user file calling `__matrix` directly is refused, as for `__math`. Add that refusal as
  `tests/cases/library/matrix_err_intrinsic` only if no existing case covers std-only intrinsics in
  general.

**Checkpoint**: the plumbing compiles. No public function exists yet.

---

## Phase 3: User Story 2 - Build, read and reshape matrices (Priority: P1)

**Goal**: `zeros`, `identity`, `from_rows`, `to_rows`, `transpose`, `matmul` and `mat_vec`.

**Independent Test**: `tests/cases/library/matrix_basics`.

### Tests for User Story 2 (write first; they must fail with E0201)

- [X] T009 [P] [US2] `tests/cases/library/matrix_basics.vo` (`run {}`) covers spec US2 scenarios
  1–5:
  - `from_rows` on 2×3 and 3×1 matrices, on no rows (0×0) and on empty rows (n×0);
  - the `ragged:` err text;
  - the `to_rows(try from_rows(r)) == r` round trip;
  - `zeros(2, 3)` and `identity(3)`;
  - `transpose` of 2×3 and of 0×2;
  - `matmul` of 2×3 by 3×2, of 2×0 by 0×3 (zeros), and `matmul(a, a)` for a square `a`;
  - `mat_vec`, and arguments unchanged after each call;
  - element access through `data`.

  Write the expected `.out` by hand from the definitions, not from a run.
- [X] T010 [P] [US2] R0012 cases, one each:
  - `matrix_err_shape` (`matmul` of 2×3 by 2×3);
  - `matrix_err_invalid` (a `Matrix` built by hand with a wrong `data` length);
  - `matrix_err_size` (`zeros(-1, 2)`);
  - `matrix_err_overflow` (`zeros` with `rows * cols` past the `int` range);
  - `matrix_err_vec` (`mat_vec` with the wrong length).

  Each case's `.err` shows the condition's name and the caller's line.

### Implementation for User Story 2

- [X] T011 [US2] `src/matrix.c` ops 1 to 3, each allocating with `list_new` and setting the length:
  - op 1 `fill`: zeros;
  - op 2 `eye`;
  - op 3 `flatten`: validate every row's length first, giving the `ragged:` err with `make_err`,
    then allocate and copy.
- [X] T012 [US2] `src/matrix.c` op 4 `transpose`, op 5 `matmul` and op 6 `mat_vec`:
  - the i-k-j loop of plan R5, with a `ponytail:` comment ("plain loops, about 5–20× slower than
    tuned BLAS on large matrices; cache blocking that keeps R5's per-element order is the
    upgrade");
  - each result starts as zeros;
  - `POLL` per row (`matmul`: after each (i, k) inner loop).
- [X] T013 [US2] `std/matrix.vo`: `zeros`, `identity`, `from_rows`, `to_rows` (in vo, one `slice`
  per row), `transpose`, `matmul` and `mat_vec`, each with its `requires`, a doc comment and
  examples.
- [X] T014 [US2] `make quick AREA=matrix` until T009 and T010 pass, then `make test` once.

**Checkpoint**: US2 works on its own.

---

## Phase 4: User Story 1 - Rank stored embeddings against a query (Priority: P1)

**Goal**: `dot`, `norm` and `nearest`.

**Independent Test**: `tests/cases/library/matrix_nearest`.

### Tests for User Story 1 (write first)

- [X] T015 [P] [US1] `tests/cases/library/matrix_nearest.vo` (`run {}`) covers spec US1 scenarios
  1–4:
  - three to five small embeddings, ranked by a query, with the scores printed;
  - ties ordered by the lower row, including `0.0` against `-0.0`;
  - a zero row and a zero query, each scoring `0.0`;
  - a NaN in one row ranking last;
  - `k` above `rows`, `k` = 0, and 0 rows;
  - `dot` and `norm` on ordinary and empty lists.
- [X] T016 [P] [US1] R0012 cases `matrix_err_k` (k = -1) and `matrix_err_query` (a wrong query
  length).

### Implementation for User Story 1

- [X] T017 [US1] `src/matrix.c` op 7 `dot`, op 8 `norm` and op 9 `scores`, exactly as plan R5, with
  `POLL` per row. Return floats as bits, as `math_call` does.
- [X] T018 [US1] `src/matrix.c` op 10 `top`:
  - a bounded binary heap of size `min(k, n)` under the total order of plan R5 (NaN last, score
    descending, row ascending, `0.0` equal to `-0.0`);
  - then sort the heap by the same order;
  - return the row indexes.
- [X] T019 [US1] `std/matrix.vo`: `dot`, `norm` and `nearest`. `nearest` makes two crossings
  (scores, then top) and then builds `Neighbor` records in a loop over at most `k` items. Add doc
  comments with examples.
- [X] T020 [US1] `make quick AREA=matrix`, then `make test` once.

**Checkpoint**: the P1 service story works. **Stop here and ask the user whether to continue with
US3**, per the plan's Constitution Check (VI).

---

## Phase 5: User Story 3 - Solve systems and fit lines (Priority: P2)

**Goal**: `solve` and `least_squares`.

**Independent Test**: `tests/cases/library/matrix_solve`.

### Tests for User Story 3 (write first)

- [X] T021 [P] [US3] `tests/cases/library/matrix_solve.vo` (`run {}`) covers spec US3 scenarios
  1–5:
  - a 3×3 system that needs a row swap;
  - a 0×0 system;
  - a singular matrix with its `singular:` text;
  - NaN in `a` and an infinity in `b`, with their `not_finite:` texts;
  - a line fit through exact points, with the coefficients printed;
  - an overdetermined noisy fit;
  - a rank-deficient `a` with its `rank_deficient:` text.

  Work the expected bits out with the vo reference (T027) before `src/matrix.c` has the ops. Until
  then, US3 cases may take their `.out` from the reference run.
- [X] T022 [P] [US3] R0012 cases `matrix_err_square` (`solve` with a 2×3 `a`), `matrix_err_tall`
  (`least_squares` with 2×3) and `matrix_err_rhs` (a wrong `b` length).

### Implementation for User Story 3

- [X] T023 [US3] `src/matrix.c` op 11 `solve`:
  - allocate scratch copies of `a` and `b` and the result `x` first (R6);
  - the `not_finite:` scan, elimination with partial pivoting, and back substitution, exactly as
    plan R5;
  - `POLL` per eliminated row.
- [X] T024 [US3] `src/matrix.c` op 12 `least_squares`: Householder QR with the sign rule and the
  `rank_deficient:` test of plan R5, applied to `b` as a final column, then back substitution on
  the top `n` rows. `POLL` per column step.
- [X] T025 [US3] `std/matrix.vo`: `solve` and `least_squares`, with `requires`, doc comments and
  examples. The comments state that only an exact zero pivot is `singular:` and that badly
  conditioned systems give inaccurate answers.
- [X] T026 [US3] `make quick AREA=matrix`, then `make test` once.

---

## Phase 6: User Story 4 - Same bits everywhere, and fast (Priority: P1)

**Goal**: FR-008, FR-013 and SC-001 to SC-004 and SC-007.

**Independent Test**: `tests/cases/library/matrix_reference` and `tests/matrix_speed.py`.

Start T027 together with US2 and extend it with each story. It is listed here because it is
finished here.

- [X] T027 [US4] `tests/cases/library/matrix_reference.vo` (`test {}`):
  - one plain-vo function per kernel, following plan R5 line for line;
  - a `same(x, y)` helper (T003);
  - a `same_list` helper;
  - one `prop` per kernel, comparing C and vo on generated shapes (0–12 per side) and values drawn
    from a pool (ordinary values, `0.0`, `-0.0`, NaN, `±inf`, huge and tiny values built by
    arithmetic).

  For `solve` and `least_squares`, the props also compare the errs.
- [X] T028 [US4] FR-013's 1,000 inputs per kernel: run `matrix_reference` under `--seed 1` to
  `--seed 10` from the gate (Makefile, beside the math determinism line), unless the prop runner
  takes a count; check `vo test --help` first and use the simpler option.
- [X] T029 [US4] `tests/cases/library/matrix_timeout`: a 4000×4000 `matmul` under `--timeout 1` stops
  with R0009 within about 2 s (plan R6).
- [X] T030 [US4] `make gc-check`, with stress interval 1, passes on every `matrix_*` case (SC-007).
  If a rooting bug shows up, fix it in `src/matrix.c` and do not raise the interval.
- [X] T031 [US4] `tests/matrix_speed.py`, modelled on `tests/math_speed.py` and run on the native
  x86-64 build:
  - the median of 5 `vo run` processes, minus a run that only builds the inputs;
  - SC-001: `nearest`, 10,000 × 1,536, k = 10, at most 100 ms per call, averaged over 5 calls in
    one process;
  - SC-002: `matmul` of 500 × 500, at most 500 ms;
  - SC-003: the ratio to the vo versions from `matrix_reference`, measured at 1,000 × 256 for
    `nearest`, 120 × 120 for `matmul` and 80 × 80 for `solve` (the vo side is slow), with each
    ratio at least 30×;
  - `--quick` runs SC-003 only, at a quarter of those sizes.

  If SC-001 misses, apply plan R5's 4-rows-at-a-time option. Do not change the order of any sum.
- [X] T032 [US4] Add `python3 tests/matrix_speed.py` to `make gate` after `math_speed.py`.

---

## Phase 7: User Story 5 - Find the functions and their rules (Priority: P2)

- [X] T033 [US5] `tests/cases/library/matrix_doc`: a golden case of `vo doc std.matrix`. Confirm that
  `tests/doc_examples.py`, or whichever script runs std doc examples, picks up `std/matrix.vo`
  without a list to edit.
- [X] T034 [US5] Write the reference row (plan R9), cut the same number of tokens from the
  std.sqlite and std.web rows (the items `vo doc` shows anyway), and run
  `python3 tests/ref_examples.py` until it reports at most 15,200.
- [X] T035 [US5] Add a `## std.matrix` section to `site/docs/guide/standard-library.md`:
  - one runnable example (rank three embeddings, print the top two with scores);
  - a link to `../std/matrix.md`;
  - add the module to the list on line 59.

  It contains no spec numbers and no roadmap. Run `python3 tests/site_examples.py`.

---

## Phase 8: Polish

- [X] T036 Add a row to `docs/roadmap.md`'s spec table: 115 `std.matrix`, Done once T037 passes.
  Add a CHANGELOG line.
- [X] T037 `make test` once, then `make gc-check`. `make gate` (which runs all three platforms and
  the speed check) only when the user asks.
- [X] T038 Write `specs/115-matrix/results.md`:
  - the measured SC-001 to SC-003 figures;
  - the reference token count;
  - the binary size increase;
  - any deviation from plan R5 (there should be none).

  Set the spec status to Implemented.

---

## Dependencies

- T001 blocks everything: spec 114 must have landed.
- Phase 2 (T005–T008) blocks every story.
- US2 (T009–T014) blocks US1 and US3, because they use `Matrix`, `from_rows` and the plumbing.
- US1 and US3 are independent of each other. The plan runs US1 first and stops for the user's
  answer after it.
- T027 grows with each story. T028–T032 need every kernel the user chose to build.
- US5 (T033–T035) needs the final surface.

## Parallel opportunities

- The tests marked [P] within a story are separate files.
- C tasks within a story touch one file (`src/matrix.c`), so they run in sequence.
- Do not run two test suites at once.
