# Implementation Plan: Matrices and linear-algebra kernels

**Branch**: `115-matrix` | **Date**: 2026-12-13 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/115-matrix/spec.md`

## Summary

The plan adds a new module `std.matrix`, written in vo over one new std-only intrinsic,
`__matrix(op, a, b)`, implemented in a new C file, `src/matrix.c`. The vo side holds the types, the
preconditions and the docs. The C side holds the loops. Each kernel's arithmetic is fixed to the
operation (R5), so a plain-vo version of every kernel in the tests must give the same bits.

Decisions are in "Research" below (R1–R10), kept in this file because each is short. Three of them
change the spec; see "Spec amendments".

## Technical Context

**Language/Version**: C11, freestanding, for `src/matrix.c` and the builtin tables; vo for
`std/matrix.vo` and the reference implementations in the tests; Python 3 for the speed check (dev
only).

**Primary Dependencies**: none. No vendored code: BLAS, LAPACK and FFTW are ruled out (spec
Assumptions).

**Storage**: N/A

**Testing**:
- golden cases in `tests/cases/library/`:
  - `matrix_basics`, `matrix_nearest` and `matrix_solve`, one per story;
  - `matrix_reference`, which compares C with vo bit for bit (R8);
  - `matrix_errors`, with one case per R0012 precondition and per err kind;
  - `matrix_doc` (`vo doc std.matrix`);
- `tests/matrix_speed.py`: SC-001 to SC-003, in the gate after `math_speed.py`;
- `make gc-check` (stress interval 1), because kernels allocate while they hold their arguments;
- `make quick` (new `matrix` area) between edits, and `make test` once per story.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64.

**Project Type**: compiler, runtime and standard library of a programming language, as a CLI.

**Performance Goals**:
- SC-001: `nearest` on 10,000 × 1,536 rows takes at most 100 ms;
- SC-002: `matmul` of 500 × 500 takes at most 500 ms;
- SC-003: every kernel is at least 30× faster than its vo version;
- programs that do not import `std.matrix` pay nothing;
- the speed gate stays under 1.10.

The targets are measured on the native x86-64 build.

**Constraints**:
- constitution III and the floating-point rule: `-ffp-contract=off` already applies to every file
  in `src/`;
- the reference is at its 15,200-token budget, so the new row must be paid for (R9);
- C must stay memory-safe, even if a std wrapper forgets a check (R4).

**Scale/Scope**:
- `src/matrix.c`, about 350 lines;
- the builtin tables, about 10 lines;
- `std/matrix.vo`, about 200 lines, mostly `vo doc` comments;
- the vo reference implementations, about 250 lines;
- 6 golden cases and 1 speed script;
- the binary grows by about 8 KiB.

## Constitution Check

*GATE: must pass before tasks. Re-checked after the design below.*

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One function per operation. No overloading: vectors are `list[float]`, matrices are one record. Misuse fails a `requires` at the caller's line (R3), as in std.decimal and spec 114. Element access is plain `m.data[i * m.cols + j]`, shown in the docs; there is no accessor function to learn. | Pass |
| II. Machine-readable feedback | No new codes: R0012 for misuse, R0006 and R0009 as today, and errs with a fixed `kind:` prefix, as in std.image. | Pass |
| III. Determinism | Each kernel's operations and their order are fixed (R5), there is no FMA (the flag is already global), and nothing depends on the CPU or on threads. A plain-vo version of each kernel in the tests checks the C result bit for bit (R8). | Pass |
| IV. Test-first | Each story's golden case lands first and fails with E0201 (unknown module) before `std/matrix.vo` exists. `matrix_reference` lands with story 2 and grows with each kernel. | Pass |
| V. Minimal surface | Twelve functions, one intrinsic and one table row, paid for by cuts (R9). The spec declines FFT, statistics, inverse and element-wise operations. YAGNI: no vo program uses matrices yet (see VI). The plain loops carry a `ponytail:` comment: cache blocking that keeps R5's order is the upgrade. | Pass, justified under VI |
| VI. Backend services | See the table below. This is the weakest gate: no current vo app asks for this, so the case rests on what services commonly do. | Pass, flagged |
| Implementation: C rules | No undefined behavior: every size product is checked before use (R4); a stride is computed only from sizes already checked. Zero warnings, and the instrumented build covers it. | Pass |
| Implementation: no assembly, no vendoring | Plain C loops. | Pass |

**How each story serves an agent-written network service (VI):**

| Story | Write | Review | Operate |
|---|---|---|---|
| 1 nearest | Semantic search over embeddings from an API, in-process, without a vector database or a hand-written cosine loop | One audited ranking (ties and NaN defined) instead of one per program | Milliseconds per request instead of seconds; `--timeout` still stops it |
| 2 basics | Matrices from JSON rows, back to rows for the answer | Shapes are checked at the call (R0012), not discovered as wrong output | — |
| 3 solve | Trend lines and small models over metrics, without unpivoted hand-written elimination | `singular:` and `rank_deficient:` are errs the code must handle | — |
| 4 same bits | — | Golden tests of numeric output pass on every platform | Recorded runs replay to the same numbers |

The honest weak point is that no vo program in `~/dev/priv` uses any of this today. If the user
wants evidence first, ship story 1 alone (`dot`, `norm`, `nearest` and the `Matrix` basics it
needs), and leave `solve` and `least_squares` until a program asks for them.

## Spec amendments

These were made in `spec.md` on 2026-12-13, when the plan was accepted:

1. **Misuse is R0012, not R0007** (R3). FR-009, the stories' "R0007" mentions and SC-005 change
   accordingly. The point stays the same: a stop at the caller's line, naming the condition.
2. **`zeros`, `identity` and `from_rows` also run in C** (R1). FR-004 lists them as allowed in vo,
   but a 15-million-element `push` loop in the VM takes about a second at service start. Only
   `to_rows` stays in vo; it uses `slice`, which already copies in C.
3. **The reference costs net zero tokens**, not "under 40" (SC-006), because the budget is already
   full (R9).

## Research

### R1: One loosely typed intrinsic, `__matrix(op, a, b)`

- **Decision**: one builtin, id 145, `__matrix(op, a, b)`.
  - `op` is an int literal.
  - `a` and `b` are a `Matrix`, a `list[float]` or an `int`, depending on `op`.
  - The result takes the expected type, as with `__coll` and `__worker` (`src/check_expr.c`:
    std-only, and the vo wrapper declares the public types).
- **Ops**:

  | op | call | C returns |
  |---|---|---|
  | 1 | `fill(rows, cols)` | `list[float]` of zeros (`zeros`) |
  | 2 | `eye(n, _)` | `list[float]`, the identity (`identity`) |
  | 3 | `flatten(rows, _)` | `result[list[float]]`, `ragged:` err |
  | 4 | `transpose(a, _)` | `list[float]` |
  | 5 | `matmul(a, b)` | `list[float]` |
  | 6 | `mat_vec(a, x)` | `list[float]` |
  | 7 | `dot(x, y)` | `float` |
  | 8 | `norm(x, _)` | `float` |
  | 9 | `scores(m, q)` | `list[float]`, cosine per row |
  | 10 | `top(scores, k)` | `list[int]`, row order (R5) |
  | 11 | `solve(a, b)` | `result[list[float]]` |
  | 12 | `least_squares(a, b)` | `result[list[float]]` |

  The wrapper builds the `Matrix` or `Neighbor` records around what C returns. `nearest` is ops 9 and
  10 plus a k-element loop in vo, which is still a constant number of crossings (FR-004).
- **Why**:
  - `builtin_call` takes three words (`src/rt_call.c:69`), and `matmul` needs six numbers and
    pointers if the fields are passed one by one. Passing the records keeps the call to three
    words.
  - The sig-code table cannot name a std record type, and loose typing is the existing,
    `ponytail:`-marked pattern for this.
- **Rejected**:
  - Several typed builtins with a new `F` (`list[float]`) code: they would still need 4–6
    arguments for `matmul`, and would add 12 table entries instead of 1.
  - Top-k in vo over all the scores: about 10,000 VM steps per request, a large share of SC-001's
    budget, for no gain.

### R2: Reading a `Matrix` in C

- **Decision**: `Record->fields[0]`, `[1]` and `[2]` are `rows`, `cols` and `data`. That is the
  declaration order in `std/matrix.vo`, which no user can change.
  - A comment in `std/matrix.vo` and one in `src/matrix.c` point at each other.
  - `data` is a `List *`, and its `W` words are read as doubles through the same union pun
    `src/math.c` uses (`Bits`).
- **Check**: the reference comparison fails at once if the field order is wrong. The plan does not
  rely on that alone: the first task confirms in `src/compile*.c` that records are laid out in
  declaration order.

### R3: Misuse is a `requires` in the wrapper (R0012)

- **Decision**: every shape rule is a `requires` on the exported function, written with small named
  predicates, so the report reads as a sentence:
  - `requires valid(a)`
  - `requires inner_sizes_match(a, b)`
  - `requires len(x) == m.cols`
  - `requires k >= 0`
- **The predicates**:
  - `valid(m)` is `m.rows >= 0 and m.cols >= 0 and (m.cols == 0 or m.rows <= max_int / m.cols) and
    len(m.data) == m.rows * m.cols`.
  - The division guard comes first, so the product never overflows (R0001) inside the check
    itself.
  - Like std.decimal's `places_0_to_18`, they are private functions.
- **Why**:
  - Spec 114 (R4 there) and std.decimal and std.time use R0012 for misuse: the report points at
    the user's call, the trace starts at the caller and shows the arguments, and C needs no message
    templates.
  - R0007 is for a value outside a builtin's domain, which this is not.
- **The spec's example message** ("the inner sizes 3 and 2 differ") becomes the precondition's name
  plus the shown arguments. That is less specific, but it is how every other std precondition
  reads.

### R4: C rechecks before it touches memory

- **Decision**: `src/matrix.c` validates every argument again, in O(1) per argument, before it reads
  or writes `data`:
  - the length against `rows * cols`, with `__builtin_mul_overflow`;
  - the shape agreement between `a` and `b`;
  - `k >= 0`.

  A failure is `rt_raise_c("R0007", "Internal: std.matrix wrapper passed an invalid argument.", ...)`.
- **Why**: memory safety must not depend on vo code in std being right. The check costs nothing
  next to the loops, and only a std bug can reach it. A golden case cannot reach it either, because
  `__matrix` is std-only; this is an assertion, not a feature.

### R5: The arithmetic, to the operation

Every sum starts from `0.0` and adds terms in increasing index order. Each operation is a separate,
rounded double operation. `sqrt` is `__builtin_sqrt`, which is correctly rounded and so equals
`std.math.sqrt`.

- **`dot(x, y)`**: `s = 0.0; for k: s = s + x[k] * y[k]`.
- **`norm(x)`**: `sqrt(dot(x, x))`.
- **`matmul`**: the result starts as zeros; then `for i, for k, for j: c[i][j] = c[i][j] + a[i][k] *
  b[k][j]`.
  - This i-k-j order gives every `c[i][j]` exactly the terms of `dot(row i of a, column j of b)`,
    added in k order, starting from `0.0`.
  - It reads `b` and `c` along rows, so it is cache-friendly without blocking.
  - The inner loop has no dependency between j's, so GCC may vectorize it, and each lane still
    does the same operations.
- **`mat_vec`**: `y[i] = dot(row i, x)`.
- **`transpose`**: copies only.
- **`scores(m, q)`**:
  - `nq = norm(q)`;
  - per row, `d = dot(r, q)` and `nr = norm(r)`;
  - the score is `0.0` if `nr == 0.0 or nq == 0.0`, else `d / (nr * nq)`.
  - Row norms are recomputed per call. Caching them would need a new field or a second type, and
    SC-001 has room without it.
  - If SC-001 misses, compute 4 rows at a time (4 independent sums, each still in k order) for
    instruction-level parallelism. That is allowed under FR-007.
- **`top(scores, k)`**:
  - The order is: a NaN is after every number; otherwise by score, highest first; on a tie
    (including `0.0` against `-0.0`), the lower row first.
  - It is a bounded binary heap of size `min(k, n)`, followed by a sort of the heap by the same
    order: O(n log k).
  - The order is total, so the result does not depend on how the heap was built.
- **`solve(a, b)`**:
  - `a` and `b` are copied into scratch (R6). If any element is not finite, the result is
    `err("not_finite: ...")`.
  - For each column `c` in ascending order:
    - the pivot `p` is the first row `r >= c` with the largest `|A[r][c]|` (a strict `>` scan
      finds it);
    - if `A[p][c] == 0.0`, the result is `err("singular: column C has no non-zero pivot")`;
    - swap rows `p` and `c` of `A` and `b`;
    - for each `r > c` in ascending order: `f = A[r][c] / A[c][c]`; for each `j > c` in ascending
      order, `A[r][j] = A[r][j] - f * A[c][j]`; then `b[r] = b[r] - f * b[c]`.
  - Back substitution, for `i` from `n-1` down to 0:
    - `s = b[i]`;
    - for each `j > i` in ascending order, `s = s - A[i][j] * x[j]`;
    - `x[i] = s / A[i][i]`.
  - Updating `b` alongside the elimination performs exactly the operations of Doolittle LU followed
    by forward substitution, in the same order, so this matches FR-007's wording.
  - Inputs that are finite but overflow during elimination give IEEE results (`inf`, NaN) in `x`.
    This is documented, not an err.
- **`least_squares(a, b)`**: `m >= n` (a precondition). The not-finite check is as for `solve`.
  - For each column `k` from 0 to `n-1`:
    - `s` = the sum of `A[i][k]^2` for `i >= k`, in ascending order;
    - if `s == 0.0`, the result is `err("rank_deficient: column K is zero below the diagonal")`;
    - `alpha = sqrt(s)`, negated when `A[k][k] >= 0.0` (the sign opposite to the diagonal, so
      there is no cancellation);
    - the vector `v` is `A[k..m-1][k]`, with `v[0] = A[k][k] - alpha`;
    - `vv` = the sum of `v[i]^2`, in ascending order;
    - for each column `j > k` and then for `b`:
      - `t` = the sum of `v[i] * A[k+i][j]`, in ascending order;
      - `f = (2.0 * t) / vv`;
      - `A[k+i][j] = A[k+i][j] - f * v[i]`, for each `i` in ascending order;
    - set `A[k][k] = alpha`.
  - Then back substitution, as in `solve`, on the top `n` rows.
  - `vv` is never `0.0` once `s > 0.0`, because `v[0]` and `alpha` have opposite signs, or `v[0]` is
    `-alpha` when the diagonal is 0.
  - `rank_deficient:` is therefore exact: R's diagonal entry is `alpha`, which is `0.0` only when
    `s == 0.0`.

### R6: Memory, the collector and `--timeout`

- **The collector does not move objects**: it is a non-moving mark-sweep (`src/gc.c`). A `double *`
  into a list stays valid across allocations, as long as the list is rooted.
- **Pattern**:
  - first, the arguments and every allocation are rooted with `GC_ROOT`;
  - all allocations happen first: the result list and, for `solve` and `least_squares`, the scratch
    copies, as ordinary lists from `list_new`;
  - then the loop runs with no allocation;
  - the `result` value is built last, with `make_result` or `make_err`.
- **Why scratch lives on the collected heap**:
  - it counts against `--max-memory`, so a huge call is R0006, as FR-006 requires;
  - a timeout or R0006 that leaves the call early (`rt_raise` does not return) leaves only garbage,
    and no leak.
- **Work charge**: `POLL(n)` after each inner loop of `n` multiply-adds, which is per row or per
  column step, so each check comes within about 1 ms. `rt_poll` does not allocate and raises
  R0009 past the deadline. Charging one unit per multiply-add matches the order of what the VM
  charges per instruction; `tests/cases/library/matrix_timeout` checks that `--timeout 1` stops a
  4000 × 4000 `matmul`.
- **Big lists**: 10,000 × 1,536 is 15.4 M words, or 123 MB, which is a large object in the
  collector (`PG_LARGE`) and within the 512 MiB default. `matrix_speed.py` runs at this size.

### R7: Errs

- **Decision**: the errs are built in C with `make_err` and begin with a fixed kind, as in
  std.image:
  - `ragged: row R has N values, row 0 has M`;
  - `singular: column C has no non-zero pivot`;
  - `rank_deficient: column K is zero below the diagonal`;
  - `not_finite: a holds NaN or an infinity at row R, column C`, or `b ... at index I`.

  The texts pass `tests/message_style.py`.

### R8: Tests that pin the bits

- **`tests/cases/library/matrix_reference.vo`**: a `vo test` file.
  - It holds a plain-vo version of every kernel, following R5 line for line, and a `prop` per
    kernel.
  - Each prop generates shapes from 0 to 12 per side and values drawn from a pool, then requires
    the same results element by element (`same`, below).
  - The value pool holds ordinary values, `0.0`, `-0.0`, NaN, `±inf`, huge (1e300 by arithmetic)
    and tiny values.
  - std has no float-to-bits function, so the comparison is `same(x, y)`: equal `str(x)` (which
    round-trips every finite value), the same sign of zero (`1.0 / x`), and NaN against NaN. NaN
    payloads and signs are not compared: x86-64 and ARM64 produce different default NaNs, and vo
    prints every NaN as `nan`, so they never reach output.
  - The prop runner's 100 inputs per prop, times 12 kernels, gives more than 1,000 per kernel when
    seeded runs repeat with `--seed 1..10` in the gate (FR-013).
- **Cross-platform**: the golden outputs of `matrix_reference` and of the story cases are compared on
  all three platforms by the existing gate.
- **Speed**: `tests/matrix_speed.py`, modelled on `tests/math_speed.py`.
  - It reports the median of 5 runs of `vo run`, minus a run that only builds the inputs.
  - It covers `nearest` (SC-001), `matmul` (SC-002), and the 30× ratio against the vo versions at a
    smaller size, scaled (SC-003).
  - It is added to `make gate` after `math_speed.py`.

### R9: Paying for the reference row

- **Decision**: the new row is `| std.matrix | \`Matrix\` (row-major \`data\`), \`matmul\`,
  \`solve\`, \`least_squares\`, \`nearest(m, q, k)\` (cosine) |`, about 22 tokens.
- **Paid for** by shortening the longest std rows, as spec 114 did (R2 there). The candidates are
  std.sqlite's and std.web's rows, which list items `vo doc` already shows. The exact cut is made
  while writing, and `tests/ref_examples.py` must report at most 15,200.

### R10: Docs

- The `vo doc` comments in `std/matrix.vo` carry examples that the suite runs (FR-011).
- A new section `## std.matrix` in `site/docs/guide/standard-library.md` gives one runnable example,
  ranking three embeddings, which `site_examples.py` checks, and links to the generated
  `../std/matrix.md`. It contains no development content: no spec numbers and no roadmap.
- A row in `docs/roadmap.md`'s spec table, and a CHANGELOG line.

## Project Structure

### Documentation (this feature)

```text
specs/115-matrix/
├── spec.md
├── plan.md      (this file; research inline)
└── tasks.md     (/speckit-tasks)
```

### Source Code (repository root)

```text
src/matrix.c                       # __matrix: validation (R4), the kernels (R5), errs (R7)
src/vo.h                           # B_MATRIX (145), B_LAST, matrix_op prototype
src/check_expr.c                   # the name, and the loose typing branch beside __coll
src/rt_call.c                      # BU_MATRIX, dispatch, the static assert
src/check_effects.c                # no entry: pure (zero is the default)
std/matrix.vo                      # Matrix, Neighbor, 12 functions, preconditions, docs
tests/cases/library/matrix_*.{vo,cmd,out,err,code}
tests/matrix_speed.py
tools/quick.sh                     # area "matrix": src/matrix.c|std/matrix.vo|tests/matrix_*.py
Makefile                           # the gate runs matrix_speed.py
docs/reference.md                  # one row, paid for (R9)
site/docs/guide/standard-library.md
docs/roadmap.md, CHANGELOG.md
```

**Structure Decision**: one C file and one std module, the same shape as spec 020 (`src/math.c`,
`std/math.vo`). Nothing is vendored.

## Order of work

1. **Wait for spec 114 to land.** 114's uncommitted changes touch `src/check_expr.c`,
   `src/rt_call.c` and `src/vo.h`, where builtins 143 and 144 are added. 115 takes id 145 and edits
   the same lines. Starting in parallel would conflict, and the other session is running tests in
   this checkout.
2. **Story 2, basics, plus the plumbing**: the builtin, ops 1–6, the module, `matrix_basics`, the
   first part of `matrix_reference`, and `matrix_errors` for `valid` and the shapes.
3. **Story 1, nearest**: ops 7–10, `matrix_nearest`, the speed script's SC-001 part. If the user
   wants evidence before going further, stop here (see the Constitution Check, VI).
4. **Story 3, solve**: ops 11–12, `matrix_solve`, and the reference props for both.
5. **Stories 4 and 5**: the speed gate, the doc case, the reference row, the guide, the roadmap and
   the CHANGELOG. Then `make gc-check` and `make test`. `make gate` only when asked.

## Complexity Tracking

| Violation | Why Needed | Simpler Alternative Rejected Because |
|---|---|---|
| A loosely typed intrinsic | Three-word builtins, and records the sig table cannot name (R1) | Typed builtins: 12 entries and a new sig code, and they still could not pass six values. The existing `__coll`, `__worker` and `__sql_*` set the precedent, `ponytail:`-marked. |
| An algorithm fixed to the operation | Bit-identical results, testable against vo (FR-007, FR-008) | Leaving the order to C: then no independent check of the bits exists, and a later optimization could change results silently. |
