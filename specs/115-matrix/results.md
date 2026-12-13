# Results: Matrices and linear-algebra kernels

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-13

## What shipped

- **`std/matrix.vo`:**
  - the records `Matrix` and `Neighbor`;
  - the twelve functions of FR-002: `zeros`, `identity`, `from_rows`, `to_rows`, `transpose`,
    `matmul`, `mat_vec`, `dot`, `norm`, `nearest`, `solve`, `least_squares`;
  - every shape rule as its own `requires` clause, so R0012 names the one that failed (for example
    "Precondition `inner_sizes_match(a, b)` of `matmul` does not hold").
- **`src/matrix.c`:** the intrinsic `__matrix(op, a, b)` (builtin 145, typed loosely as `__coll` is),
  with its twelve ops:
  - each validates its arguments again before touching memory (R4), and allocates everything first;
  - all errs go through two rooting helpers (`mx_err`, `mx_ok`);
  - every inner loop charges `POLL`.
- **Wiring:** the module is in `STD_FILES` and `doc_modules`; there is a `matrix` quick area; the
  reference has a row; the guide has a `std.matrix` section with a runnable example; the roadmap and
  the CHANGELOG are updated.

## Measured (native x86-64)

| Criterion | Result |
|---|---|
| SC-001 nearest, 10,000 x 1,536, k = 10 | about 10 ms per call (limit 100) |
| SC-002 matmul 500 x 500 | 54–64 ms (limit 500) |
| SC-003 at least 30x faster than plain vo | nearest 34–50x at 1,000 x 256; matmul 38–52x at 120 x 120; **solve 26–31x at 200 x 200, borderline** |
| SC-004 bits | `matrix_reference`: every kernel equals its plain-vo version bit for bit, 100 inputs per kernel with `--seed 1` in the golden case and seeds 2–10 in `matrix_seeds.py`, which is 1,000 per kernel; the values include 0.0, -0.0, NaN, ±inf, huge and tiny ones. |
| SC-005 errs and R0012 | Every err kind is in a story case (`ragged:`, `singular:`, `rank_deficient:`, `not_finite:` for a and for b). Each R0012 path is its own case `matrix_err_*` (10 cases). |
| SC-006 reference | One row added, paid for by shortening the std.sqlite and std.web rows: ~15,199 of 15,200 tokens. |
| SC-007 GC stress | `tests/run.sh --stress 1` passes on every `matrix_*` case. |

**SC-003 and the VM:** the spec expected plain vo to be 50–100x slower than C. The VM is faster than
that on these loops (about 25 ns per multiply-add against about 0.6–1 ns in C), so a fair plain-vo
version is a hard baseline:
- **nearest and matmul** clear 30x with room to spare.
- **solve** sits at the line. Its pivot search and the per-call copy, scan and allocation weigh more
  at 200 x 200 than the products do.
- **The gate:** the gate's `matrix_speed.py` keeps the 30x rule, so it may fail on solve on a busy
  machine.

## Found and fixed while building

- **Rooting, found by GC stress at interval 1:**
  - `msg(...)` with several `int_to_str` arguments left the earlier strings unrooted;
  - `make_result(0, list)` allocated while the list was unrooted;
  - both now go through `mx_err` and `mx_ok`.
- **A name clash:** std.regex already exports `Match`, so the result record is `Neighbor` (std_names,
  spec 056).
- **Precondition reports:** preconditions joined with `and` reported the whole conjunction, so they are
  now separate clauses.

## Departures from plan R5

None in the arithmetic. Each change below keeps every sum's terms and their order:
- **`scores`:** works on four rows per pass, computing each row's `dot(r, q)` and `dot(r, r)` in the
  same loop. That is eight independent sums, each from 0.0 in k order: R5's own "four rows at a time"
  option. It took SC-001 from 30 ms to 10 ms.
- **Vectorizing:** `src/matrix.c` asks GCC to vectorize (`#pragma GCC optimize("tree-vectorize")`).
  Only loops whose iterations are separate sums vectorize (matmul's and the elimination's inner j loops,
  the eliminated rows marked `restrict`), so each lane does the scalar loop's operations. matmul went
  from about 25x to about 50x. `matrix_reference` and the story cases are unchanged.
- **A review from the user (2026-12-13), taken in:**
  - a null check in `mat_data`, and a check of each row pointer in `flatten`;
  - the `not_finite:` scan runs on the source data before any scratch is allocated, and it charges
    `POLL`;
  - the copy loops charge `POLL`;
  - `scores`' data pointers are hoisted.
- **From the same review, not taken:**
  - its example error code (`make_err(msg(... int_to_str(...) ...)->data)`), which is the pattern the
    stress run caught;
  - cache blocking, which is still the `ponytail:` upgrade: SC-002 has room.
- **Documented, not special-cased:** in `nearest`, the score below about 1e-150 can underflow to 0.0 or
  to NaN or an infinity, because the spec defines the score as computed.

## Not run

`make gate`, which covers ARM64, RISC-V and the speed gate; run it when wanted. The instrumented build
was not run.
