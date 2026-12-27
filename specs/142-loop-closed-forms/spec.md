# Feature Specification: loops as algebra

**Feature Branch**: `142-loop-closed-forms`

**Created**: 2026-12-27

**Status**: Closed by the count of D1 (2026-12-27): no real loop qualifies, see [results.md](results.md)

**Input**: from the same discussion as spec 140. Some loops are formulas written out. The loop in
`int_loop.vo`, `set total = total + i % 7` for 10 million values of `i`, adds the same seven numbers over
and over: whole periods times 21, plus what is left. Spec 125 found that this loop is at the floor of
the VM, bound by its memory traffic. A formula has no such floor.

The mathematics:
- **Sums of polynomials**: `total + i * i` over a range is a polynomial in the bounds (Faulhaber).
- **Periodic sums**: a term that depends on `i % k` repeats every `k` values.
- **Linear recurrences**: `x = a * x + b`, and several variables updated together, are a matrix. `n`
  iterations are its `n`th power, in about log₂ n multiplications.

How it serves Principle VI: weakly, and that is the first question. Services loop over rows, not over
number ranges. Checksums, interest and schedules are the likely exceptions.

## Decisions for review

- **D1. Count first.** Before any engine code, a script finds the `for` loops over ranges in the bench2
  references and in voke, kvitter and vopodium that D2 would accept. A first look at the apps found 14, 38
  and 6 loops over ranges in all, before asking what their bodies do. **The spec goes on only if at
  least 5 loops outside `tests/speed` qualify, and at least one of them runs often enough to measure.**
  Otherwise the count is recorded and the spec is closed.
- **D2. Which loops qualify.** A `for i in a..b` whose body only assigns `int` variables, without `break`,
  `return`, calls or conditions, where each assignment has one of these forms (`e` is a polynomial in `i`
  of degree at most 3 with constant coefficients):
  - `set t = t + e` and `set t = t + e % k`, with `k` a positive constant up to 4,096;
  - `set x = (a * x + b) % m`, with constants and `m` positive.

  Floats never qualify: their sums depend on the order of rounding, and results must be bit-identical.
  Exact powers without `%` overflow within a few iterations, so they are left out.
- **D3. An overflow is reported exactly as the loop reports it.** The formula is used only when it is proved
  that no intermediate value leaves 64 bits. The proof is made when the loop is reached, with the
  actual bounds and starting values, in wider arithmetic. If it fails, the ordinary loop runs, and stops at the
  same iteration, with the same locals, as today.
- **D4. The ordinary loop is always there.** Short ranges use it, since a formula costs more to set up. The
  plan measures where the two cross.
- **D5. Observers see the loop.** With coverage and in mutation runs, the ordinary loop runs.
  The loop variable and every assigned variable have the same values afterwards.
- **D6. `--timeout`**: a loop that takes no time can't time out. A program that stopped with R0009 may
  finish.
- **D7. The formulas are derived by the compiler, not listed for known programs**, and each accepted loop
  is checked against the ordinary loop in tests (FR-003).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - We know whether such loops exist (Priority: P1)

1. **Given** the corpora in D1, **when** the script runs, **then** it lists each loop over a range as
   qualifying or not, with the reason.

### User Story 2 - A counting loop costs nothing (Priority: P2, only after D1)

1. **Given** `int_loop.vo`, **when** it runs with 10 million and with 10 billion iterations, **then** both
   print the correct sum and take the same time within the noise.
2. **Given** `x = (a * x + b) % m` for a billion iterations, **when** it runs, **then** `x` is what the loop
   would give.
3. **Given** a `total` that starts near the 64-bit limit and overflows partway, **when** it runs, **then** the report is the
   ordinary loop's, byte for byte.

### Edge Cases

- **Empty and reversed ranges** leave the variables alone.
- **Negative values**: vo's `%` takes the sign of the left side, so a period that crosses zero is two periods.
- **An intermediate overflow with a result that fits**: `a * x + b` can leave 64 bits before `% m`. D3
  covers it: the ordinary loop runs and reports.
- **Bounds that are expressions** are evaluated once, as today.

## Requirements *(mandatory)*

- **FR-001**: The count of D1 is in `results.md`, with the decision, before engine code.
- **FR-002** (after D1): qualifying loops give the ordinary loop's values, errors and locals (D2, D3, D5).
- **FR-003** (after D1): a test generates at least 10,000 qualifying loops with bounds and values near the
  64-bit limits, and compares them with the ordinary loop.
- **FR-004** (after D1): `int_loop` stops measuring the loop. A loop that doesn't qualify replaces it in the speed
  checks, as spec 140's FR-006 does for `fib`.

## Success Criteria *(mandatory)*

- **SC-001**: The count exists, with a decision.
- **SC-002** (after D1): User Story 2's scenarios 1 and 2 take under 10 ms each.
- **SC-003** (after D1): 0 differences in FR-003, on all three platforms.
- **SC-004** (after D1): `vo check` and startup on voke within 2% of before.

## Assumptions

- The expected outcome of D1 is that the spec closes there. It is written down because the count is cheap,
  and because the measured answer is worth more than the guess.
