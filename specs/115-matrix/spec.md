# Feature Specification: Matrices and linear-algebra kernels

**Feature Branch**: `115-matrix`

**Created**: 2026-12-13

**Status**: Implemented (2026-12-13; not released)

**Input**: User description: "a matrix type and kernels: lay most of it in C and expose core functions
to vo". Follows a discussion (2026-12-13) of a general math library. A pure-vo library would run
50–100× slower than C on the VM. A package cannot hold C. So fast linear algebra can only come from
the core, as a few coarse kernels: one call from vo does all of the work in C.

What this spec must keep:
- **Byte-identical results** on x86-64, ARM64 and RISC-V 64 (constitution III, and the floating-point
  constraint: no contraction, no extended precision, no value-changing optimizations).
- **Defined behavior** for every input: wrong shapes, NaN, infinities, singular systems, sizes that
  overflow, and long calls under `--timeout`.
- **The reference budget**: one line in the standard-library table, as for every module.
- **No effects**: everything here is pure.

Review (2026-12-13), decisions taken by default and open to change:
- **A module, `std.matrix`, with an ordinary exported record.** It works like `std.math` and
  `std.image`: vo functions call one intrinsic, `__matrix(op, ...)`. `Matrix` is a record
  `{ rows, cols, data }` with row-major data in a `list[float]`, not a new builtin type. A
  `list[float]` already stores unboxed doubles in one contiguous array (`List.data`, `src/vo.h`),
  so C works on it in place, with no copy and no conversion when the call crosses from vo. A record
  costs the checker nothing new, and `to_json`, `from_json`, `clone` and `==` already work on it.
- **A vector is a `list[float]`.** There is no vector type.
- **Who checks what.**
  - Data from outside (rows from a JSON body, a file or an API) is checked once, when the matrix is
    built: `from_rows` returns a `result`.
  - After that, a shape mismatch between arguments is a mistake in the program, not in its data, so
    it fails a `requires` at the call (R0012), as misuse does in std.decimal, std.time and spec 114.
  - A `Matrix` whose fields disagree (`len(data) != rows * cols`, a negative size) fails the same
    way at every kernel, since its fields can be set by hand.
  - Amended with the plan (2026-12-13): misuse was R0007 in the first draft; `zeros`, `identity`
    and `from_rows` now run in C too; the reference row costs net zero tokens. See plan.md, "Spec
    amendments".
  - Amended during implementation (2026-12-13): the result record of `nearest` is `Neighbor`, not
    `Match`, because std.regex exports `Match` and no two modules may export one name (spec 056).
    Each shape rule is its own `requires` clause, so R0012 names the one that failed. See
    results.md.
  - A singular or rank-deficient system depends on the data, so `solve` and `least_squares` return
    a `result`.
- **The order of every sum is part of the contract.** Each kernel states its algorithm and its order
  of operations, so its result is defined to the bit and the tests can compare it with a plain vo
  implementation of the same algorithm. Faster C (loop order, cache blocking) is allowed only where
  every element still gets the same operations in the same order.
- **Similarity search is the P1 story.** Constitution VI asks how a feature helps a network service.
  The clearest answer: services call an embedding API and rank a few thousand stored vectors against
  each query. In plain vo that takes seconds per request, and in C milliseconds.
- **Out of this spec:**
  - FFT and convolution: vo has no complex type, and the service case is weak (finding seasonality
    in metrics). That would be its own spec.
  - Descriptive statistics and percentiles over `list[float]`: they need no matrix, so they belong
    in a stats spec of their own.
  - `inverse` and `determinant`: `solve` covers what agents use an inverse for, and computing an
    inverse is the usual numerical mistake.
  - Element-wise `add`, `sub` and `scale`: these are one pass over the data and short in vo.
  - Eigenvalues, SVD, sparse matrices, `float32`, SIMD and threads.

## User Scenarios & Testing *(mandatory)*

The users are the same as in earlier specs: AI coding agents that write vo programs from the
reference and `vo doc`, and the people who review and run those programs.

### User Story 1 - Rank stored embeddings against a query (Priority: P1)

A service keeps the embeddings of its documents, which an embedding API returned, one row per
document. For each request it embeds the query and returns the most similar documents with their
scores.

**Why this priority**: this is the service use the constitution asks for, and it is where speed
matters most. Ranking 10,000 rows of 1,536 floats is 15 million multiply-adds per request.

**Independent Test**: `tests/cases/library/matrix_nearest`.

**Acceptance Scenarios**:

1. `matrix.nearest(m, q, k)` returns at most `k` `Neighbor { row: int, score: float }`, ordered by score,
   highest first. The score is cosine similarity, `dot(r, q) / (norm(r) * norm(q))`. On equal
   scores, the lower row comes first.
2. A zero row, or a zero query, has score `0.0` with everything. A NaN score ranks after every
   number, so NaN in the data never moves a real match down.
3. `k` greater than `m.rows` returns all the rows. `k` below 0 is R0012. `len(q) != m.cols` is R0012.
4. `matrix.dot(a, b)` and `matrix.norm(a)` work on `list[float]`, for the score threshold and for
   checking vectors.

---

### User Story 2 - Build, read and reshape matrices (Priority: P1)

An agent builds a matrix from rows that arrived as JSON, reads it back as rows to answer with,
transposes it, and multiplies it by a matrix or a vector.

**Why this priority**: every other story needs these.

**Independent Test**: `tests/cases/library/matrix_basics`.

**Acceptance Scenarios**:

1. `matrix.from_rows(rows: list[list[float]]) -> result[Matrix]` returns an err for rows of
   different lengths. The message names the first row whose length differs. No rows is a 0×0
   matrix, and rows that are all empty give an n×0 matrix.
2. `matrix.to_rows(m)` is the inverse: `to_rows(try from_rows(r)) == r` for every rectangular `r`.
3. `matrix.zeros(rows, cols)` and `matrix.identity(n)` build matrices. A negative size, or a
   `rows * cols` that overflows, is R0012.
4. `matrix.transpose(m)`, `matrix.matmul(a, b)` and `matrix.mat_vec(m, x)` return new values and
   leave their arguments unchanged. An inner-dimension mismatch is R0012: the report names the failed
   condition (`inner_sizes_match(a, b)`) and the trace shows both arguments.
5. An element is `m.data[i * m.cols + j]`. The reference line and `vo doc` show this.

---

### User Story 3 - Solve systems and fit lines (Priority: P2)

An agent fits a trend line or a small linear model over metrics or prices (least squares), or solves
a square system (solving for weights, splitting an allocation among parties).

**Why this priority**: solving and fitting are what agents otherwise write by hand, usually without
pivoting, and get wrong silently. The service case is real (trends, forecasts), but less frequent
than search.

**Independent Test**: `tests/cases/library/matrix_solve`.

**Acceptance Scenarios**:

1. `matrix.solve(a, b) -> result[list[float]]` solves `a x = b` for a square `a`, by LU
   decomposition with partial pivoting.
2. It returns an err beginning `singular:` when the largest remaining candidate for a pivot is
   `0.0`. It returns an err beginning `not_finite:` when `a` or `b` holds NaN or an infinity.
3. `matrix.least_squares(a, b) -> result[list[float]]` minimizes `|a x - b|` for `a.rows >= a.cols`,
   by Householder QR.
4. It returns an err beginning `rank_deficient:` when a diagonal element of R is `0.0`, and the same
   `not_finite:` err as `solve`. `a.rows < a.cols` is R0012.
5. Fitting `y = c0 + c1 t` to points on an exact line returns the line's coefficients. The golden
   case states them to the last bit.

---

### User Story 4 - Same bits everywhere, and fast (Priority: P1)

A reviewer runs a program that uses each kernel on all three platforms and gets the same bytes. The
same program written in plain vo gives the same bytes too, only far more slowly.

**Why this priority**: constitution III. The speed is the reason this spec exists at all.

**Independent Test**: `tests/cases/library/matrix_reference`. This is a vo file that implements
every kernel in plain vo by the algorithm FR-007 states, runs both versions on fixed inputs (random
with a fixed `--seed`, plus edge values), and requires equal bits. A benchmark in the performance
suite covers the speed.

**Acceptance Scenarios**:

1. Every kernel equals its vo reference bit for bit, on every platform.
2. The cross-platform outputs are byte-identical.

---

### User Story 5 - Find the functions and their rules (Priority: P2)

An agent asks `vo doc std.matrix` and gets each signature, the shapes it accepts, what is an err and
what is R0012, and an example.

**Independent Test**: a `vo doc` golden case. Every example it prints is run by the test suite.

### Edge Cases

- **Empty shapes**: 0×n and n×0 matrices are valid.
  - `matmul` of 2×0 and 0×3 is a 2×3 of zeros.
  - `dot` of two empty lists is `0.0`.
  - `nearest` on 0 rows returns no matches.
  - `solve` of a 0×0 system returns an empty list.
- **Signed zero**: every sum starts from `0.0`, so a sum of products that are all `-0.0` is `0.0`.
  The vo reference does the same.
- **NaN and infinities** follow IEEE arithmetic in `dot`, `norm`, `matmul`, `mat_vec` and
  `transpose`. `nearest` handles NaN as User Story 1 says, and `solve` and `least_squares` refuse it
  with `not_finite:`.
- **`norm` overflow**: `norm` is `sqrt` of the plain sum of squares, so it overflows to `inf` for
  elements above about 1e154. It is not scaled. The reference states this limit.
- **Near-singular systems**: only an exact zero pivot is `singular:`. A badly conditioned system
  returns a large, inaccurate answer, as LAPACK would without a condition estimate. `vo doc` says
  so.
- **Invalid `Matrix`**: `len(data) != rows * cols`, or a negative `rows` or `cols`, is R0012 at any
  kernel (`valid(m)`), and the trace shows the three fields. A `Matrix` decoded from JSON can be invalid
  this way. A service should accept `list[list[float]]` and call `from_rows`; the module comment
  says so.
- **Huge sizes**: when the result, or C's scratch space, would exceed `--max-memory`, the call stops
  with R0006, as for any allocation. A `rows * cols` that overflows `int` is R0012.
- **Long calls**: a `matmul` of 4000×4000 takes seconds. Every kernel draws on the `--timeout` work
  budget (`POLL`) in proportion to its work, so R0009 stops it in the middle as it stops any long
  builtin.
- **Aliasing**: `matmul(a, a)` and `mat_vec(m, m.data)` are valid. Results are always new lists, so
  an argument is never overwritten while it is being read.
- **Workers and tasks**: a `Matrix` is a record of values, so it crosses `concurrent_map` and worker
  boundaries by copy, like any record.

## Requirements *(mandatory)*

### Functional Requirements

**The module**

- **FR-001**: The standard library MUST have a module `std.matrix` that exports the record
  `Matrix { rows: int; cols: int; data: list[float]; }`, with row-major data, and the record
  `Neighbor { row: int; score: float; }`.
- **FR-002**: `std.matrix` MUST export:
  - `zeros(rows: int, cols: int) -> Matrix`
  - `identity(n: int) -> Matrix`
  - `from_rows(rows: list[list[float]]) -> result[Matrix]`
  - `to_rows(m: Matrix) -> list[list[float]]`
  - `transpose(m: Matrix) -> Matrix`
  - `matmul(a: Matrix, b: Matrix) -> Matrix`
  - `mat_vec(m: Matrix, x: list[float]) -> list[float]`
  - `dot(a: list[float], b: list[float]) -> float`
  - `norm(a: list[float]) -> float`
  - `nearest(m: Matrix, q: list[float], k: int) -> list[Neighbor]`
  - `solve(a: Matrix, b: list[float]) -> result[list[float]]`
  - `least_squares(a: Matrix, b: list[float]) -> result[list[float]]`
- **FR-003**: No function MAY require an effect. No new builtin, keyword or type MAY be added;
  the only addition is the internal intrinsic `__matrix`, which user code cannot name, like
  `__math`.

**Performance**

- **FR-004**: The work of every function except `to_rows` (which uses `slice`) MUST run
  in C, reading `list[float]` data in place. A call MUST make a constant number of crossings
  between vo and C, whatever the size of its arguments.
- **FR-005**: Every kernel MUST charge the `--timeout` work budget in proportion to its arithmetic
  operations, and MUST keep its arguments and partial results rooted for the collector across each
  `rt_poll`.
- **FR-006**: Scratch memory (the LU and QR working copies) MUST come from the collected heap, or
  MUST be counted against `--max-memory`, and MUST be freed when the call ends, including when the
  call ends with an error.

**Results defined to the bit**

- **FR-007**: Each kernel MUST compute exactly the following operations, each rounded to double, with
  no fused multiply-add:
  - **`dot`, and each element of `mat_vec` and `matmul`**: start from `0.0`, then add `a[k] * b[k]`
    for k = 0, 1, ... in increasing order.
  - **`norm`**: `sqrt` of `dot(a, a)`, using `std.math.sqrt` (correctly rounded).
  - **`nearest`**: the score is `dot(r, q) / (norm(r) * norm(q))`, computed in that order, and `0.0`
    when either norm is `0.0`. Rows are ordered by descending score, then by ascending row; NaN
    scores go last.
  - **`solve`**: Doolittle LU with partial pivoting. The pivot is the first row with the largest
    absolute value in the column. Elimination works one column at a time and updates the rows top
    to bottom. Forward substitution, then back substitution, each in index order.
  - **`least_squares`**: Householder QR, one column at a time, with the reflector and the sign
    convention stated in `plan.md`. Then `Qᵀb` and back substitution. The vo reference implements
    the same steps.
- **FR-008**: Results MUST be bit-identical on all three platforms and MUST equal the plain-vo
  reference implementation of FR-007 bit for bit.

**Errors**

- **FR-009**: The following MUST fail a `requires` of the exported function (R0012 at the call), with
  a condition named for the rule:
  - a shape mismatch;
  - an invalid `Matrix`;
  - a negative size or `k`;
  - a size product that overflows;
  - `least_squares` with fewer rows than columns;
  - `solve` with a non-square `a`.
- **FR-010**: The following MUST be errs that begin with a fixed kind (`ragged:`, `singular:`,
  `rank_deficient:` or `not_finite:`), followed by a detail:
  - `from_rows` on ragged rows;
  - `solve` on a singular system;
  - `least_squares` on a rank-deficient system;
  - `solve` or `least_squares` on non-finite input.

**Documentation and tests**

- **FR-011**: Every function MUST have a `vo doc` entry with its exact signature, its shape rules, its
  errs, its R0012 cases and an example that the test suite runs. The module comment MUST state the
  row-major layout and the `from_rows` advice for outside data.
- **FR-012**: The language reference MUST get one line in the standard-library table, and the change
  MUST state the reference's size increase, within the 15,200-token budget.
- **FR-013**: Golden cases MUST cover every function, every edge case above, every err kind and every
  R0012 path. `matrix_reference` MUST compare every kernel with its plain-vo implementation over at
  least 1,000 seeded random inputs per kernel, including empty shapes, NaN, infinities and signed
  zeros.

### Key Entities

- **Matrix**: `rows`, `cols`, and row-major `data` of length `rows * cols`. It is a plain exported
  record, so a program may build one directly, and every kernel checks it.
- **Neighbor**: a row index and its cosine score, as `nearest` returns them.
- **Kernel**: a `std.matrix` function whose loop runs in C. It has a stated algorithm and order of
  operations (FR-007), a vo reference implementation in the tests, and a work charge for
  `--timeout`.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: On the native x86-64 build, `nearest` over 10,000 × 1,536 rows with `k` = 10 takes at
  most 100 ms per call.
- **SC-002**: On the native x86-64 build, `matmul` of two 500 × 500 matrices takes at most 500 ms.
- **SC-003**: Every kernel is at least 30× faster than its plain-vo reference at the sizes in SC-001
  and SC-002 (and at a 200 × 200 `solve`). *Amended 2026-12-29: both are measured on the interpreter*
  (`make NATIVE=0`). Spec 144's native code makes the plain-vo reference 2 to 4 times faster and leaves
  the kernels as they were: `nearest` 39×, `matmul` 56× and `solve` 34× on the interpreter, 22×, 20× and
  9× on x86-64 with native code, where no ratio is promised.
- **SC-004**: 100% of the reference comparisons in FR-013 are equal bit for bit, and the same output
  is byte-identical on all three platforms.
- **SC-005**: Every err kind and every R0012 path has a golden case that triggers it.
- **SC-006**: The reference grows by one table line, paid for by cuts elsewhere: the total stays at
  or below 15,200 tokens.
- **SC-007**: `make gc-check` (stress interval 1) passes with the matrix cases. Each kernel allocates
  while it holds its arguments.

## Assumptions

- `Matrix` is an ordinary record, so its fields can be set to disagree, which is why every kernel
  checks them. An opaque type would avoid this, but it would need checker work and would cost JSON
  support. Not worth it while the check costs O(1).
- The naive C loops are 5–20× slower than tuned BLAS on large matrices. That is acceptable for the
  sizes a service handles. BLAS, LAPACK and FFTW cannot be vendored: they need libc, and their
  per-CPU code paths and threaded reductions break FR-008. The C file marks the loops with a
  `ponytail:` comment naming the ceiling: cache blocking that keeps FR-007's order is the next step.
- `nearest` uses a full scan with a top-k selection, O(rows × cols). There is no index (HNSW, IVF).
  A service that outgrows a scan of about 100,000 rows needs a vector database, and that is beyond
  std.
- Only an exact zero pivot is `singular:`. A tolerance would need a rule of its own, and agents
  would tune it. A condition estimate is out of scope until a program needs one.
- `Neighbor.score` is a `float` in [-1, 1] for finite input, give or take rounding. It is not clamped.
- Plain vo can already express every kernel, so the vo reference implementations in the tests are
  also the fallback a program could write by hand. They prove that the C versions change speed only,
  never results.
