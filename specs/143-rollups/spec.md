# Feature Specification: totals that follow their rows

**Feature Branch**: `143-rollups`

**Created**: 2026-12-27

**Status**: Waiting for a program that needs it (SC-004, 2026-12-27), see [results.md](results.md)

**Input**: from the same discussion as spec 140: when one row changes, update the result instead of
computing it again. A balance over 100,000 entries, a leaderboard's sums or the highest bid is computed
with `fold` over every row, each time one of them changes.

The mathematics: if two partial results can be combined, and the grouping doesn't matter
(`combine(combine(a, b), c)` equals `combine(a, combine(b, c))`), the rows can sit in a balanced tree with a
partial result in each node. A changed row then changes only the nodes above it: about 17 for 100,000 rows.
That is a **monoid**. It covers sums, counts, minimum and maximum, averages (as a sum and a count), and
text in order. Nothing has to be subtracted, which a maximum couldn't do.

How it serves Principle VI: services with state (rooms, workers, dashboards) keep aggregates over rows that
change one at a time. Agents recompute them, or keep a running total by hand and forget one of the places
that changes a row.

## Decisions for review

- **D1. A type in the standard library, not something the VM does by itself.** Doing it automatically for
  any `fold` would need the VM to notice every change to every list, and to know that the
  function can be regrouped, which it can't prove. A type says so where a reviewer sees it.
- **D2. The shape** (names for review), in `std.collections`:

  ```
  let balances = rollup(0, fn(e) => e.cents, fn(a, b) => a + b);
  put(balances, e.id, e);
  drop(balances, id);
  total(balances)
  total_between(balances, first, last)
  ```

  - `rollup(empty, measure, combine)`: the result with no rows, a row's own contribution, and two results
    combined. Types: `K` is `ordered`, `V` is the row, `S` the result.
  - `put` adds a row or replaces the one with that key. `drop` of a key that isn't there does nothing.
  - `total` is every row, in key order. `total_between` is the keys from `first` to `last`, both included,
    as in `keys_between`.
- **D3. One form.** There is no second version with a `subtract` function. It would be faster by a constant and
  wrong for `min` and `max`.
- **D4. The functions have no effects**, which their types say (`fn(V) -> S`, no `uses`).
- **D5. The row is measured when it is put.** Rows are shared, so a later change to the record doesn't
  change the total. The row is put again. The documentation says this first, since it is the likely
  mistake. The rollup stores the measure and not the row, so it can't return a stale one.
- **D6. The regrouping law is the caller's promise, with a tool to test it.** A `combine` that breaks it
  gives a total that depends on the tree's shape. The shape depends only on the operations made, so the result is
  still deterministic. The documentation shows a three-line property test of the law. The library doesn't
  check it at run time.
- **D7. Floats:** adding floats doesn't follow the law exactly, so a total can differ from `fold`'s in the last
  digits. The documentation says so and points to integer cents or `std.decimal` for money.
- **D8. Errors:** an overflow in `combine` is the ordinary runtime error, at the caller's `combine`.
- **D9. In memory only.** For rows in SQLite, `SUM` with an index or a trigger is the right tool, and the
  documentation says so.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A changed row costs a changed row (Priority: P1)

A room keeps 100,000 entries and shows their sum after each change.

1. **Given** a rollup of 100,000 rows, **when** one is replaced, **then** `total` equals a `fold` over all the
   rows, in a small part of its time.
2. **Given** the row with the maximum is dropped, **when** `total` is read, **then** it is the next highest.
3. **Given** a `combine` that joins text, **when** rows are put in any order, **then** `total` is in key order.

### User Story 2 - A part of the rows (Priority: P2)

1. **Given** rows keyed by date, **when** `total_between` is asked for March, **then** it equals a `fold` over
   March's rows, without visiting them all.

### Edge Cases

- **No rows**, or none in the range: `empty`.
- **`first` after `last`**: `empty`.
- **`empty` that isn't neutral** (`rollup(100, …)`): it is returned only for no rows, and never combined in.
- **A `combine` that changes its argument** (pushes onto a list) would corrupt stored results. The
  documentation says to return a new value.
- **A change inside `measure` or `combine`** to the same rollup: not possible through the types unless the function
  captures it. The plan decides between refusing and defining it.

## Requirements *(mandatory)*

- **FR-001**: The type and operations of D2, with documentation examples that `vo test` runs.
- **FR-002**: `put`, `drop`, `total_between` take logarithmic time, and `total` constant time.
- **FR-003**: Property tests compare every operation with `fold` over an ordinary map, for a sum, a
  maximum and joined text, over random sequences of operations.
- **FR-004**: The reference is at 15,198 of 15,200 tokens. The names go in `vo doc`, and the one line
  the reference needs is paid for by shortening another.
- **FR-005**: Written in vo unless the plan shows that SC-001 needs C.

## Success Criteria *(mandatory)*

- **SC-001**: With 100,000 rows, replacing one and reading the total is at least 500 times faster than `fold`
  over them all.
- **SC-002**: Building it from 100,000 rows takes at most 5 times as long as putting them in an `ordered_map`.
- **SC-003**: FR-003 finds 0 differences in 10,000 sequences, and the full gate passes.
- **SC-004**: At least one of voke, kvitter, vopodium or the voledger kit has a place that would use it. The
  plan looks before building. If there is none, the spec waits until one appears.

## Assumptions

- Whole programs that update themselves when an input changes (incremental computation in general) are out of
  scope. This is the part of it that fits in one type.
