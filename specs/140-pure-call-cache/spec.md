# Feature Specification: a cache for pure calls

**Feature Branch**: `140-pure-call-cache`

**Created**: 2026-12-27

**Status**: Implemented (2026-12-27; not released). Strings were built, measured and dropped (SC-006, [results](results.md))

**Input**: "Let's be innovative and not look at how languages usually solve things like this, look at
math theory, different caching strategies or fields not typically associated with optimising programming
languages." Then: "I want you to spec all these optimizations, including the test you just built."

The checker knows which functions have no effects. The VM can remember what such a function returned
and skip the call the next time it gets the same arguments. Spec 125 made calls cheaper and ended at the
floor of a VM whose locals live in memory. This spec doesn't make calls cheaper: it makes fewer of them.

Two ideas come from outside compilers:
- **Ski rental** (competitive analysis of online decisions): whether a cache pays can't be known in
  advance, so each function gets a fixed budget to lose. What a hit saved is paid back into it. When the
  budget is gone, the function is never cached again, so the most it can cost is known.
- **A lossy table**: fixed size, one place per key. A collision costs a recomputation, never a wrong
  answer, because the whole key is compared.

How it serves Principle VI: agents write the direct version of a function (the recursive definition, the
date computed again for each row). In a service, that is a latency problem someone has to find and
fix by hand. This removes the repeated part without a change to the program.

## What the prototype showed (2026-12-27, x86-64)

`prototype/pure-call-cache.patch` applies to `fe729a2d` (vo 0.42.1). It caches functions with one to three
`int`, `float` or `bool` parameters and such a result. Medians of 11 alternated pairs, `vo run`, startup included. Rust is
`rustc -O` with the same algorithm, one or two runs, startup not included.

| Program | vo 0.42.1 | Prototype | Rust |
|---|---|---|---|
| `fib(38)` | 979 ms | 1.1 ms | about 100 ms |
| `grid.vo`, paths in a 13 × 13 grid | 194 ms | 1.6 ms | 31 ms |
| `dates.vo`, a day number for 300,000 rows | 224 ms | 7.2 ms | 19 ms |
| `collatz.vo` | 562 ms | 337 ms | 56–66 ms |
| `never.vo`, arguments that never repeat | 325 ms | 326 ms | not run |

- **Behaviour:** the 1,745 golden cases passed, and `diff_engines.py` found 0 disagreements in 2,000
  programs. GC stress, the instrumented build, ARM64 and RISC-V were not run.
- **Other programs:** on `tests/speed/vm`, the seven besides `fib` measured 0.957 to 1.049, near the
  noise spec 125 recorded.
- **A budget that counts hits is wrong.** The first version paid back 1 per hit and switched `collatz`
  off, where one hit skips a whole chain. Paying back the steps the result took to compute fixed it.
- **Ordinary programs gain almost nothing from numbers alone.** Over the 1,527 runs of the 104 bench2
  references: 62.5 million calls, 6,206 hits.
- **The ceiling with strings:** perfect caching of pure functions over numbers, bools and strings would
  skip 6% of the VM's instructions in the median program, and over 10% in 37 of the 104. Over all runs
  together it is 0.9%, because a few heavy programs dominate. These figures leave out the cost of lookups.

**The prototype is wrong in one case, which no test caught.** "No effects" does not always mean "the
same result". `workers.with_deadline`, `receive` and `next_message` declare no effect, but their results
depend on time or on another process. `prototype/deadline.vo` calls a function without `uses` 30 times
with the same argument, and one run on vo 0.42.1 printed `29 of 30 in time`. With the cache, the first answer would be
repeated. D2 is the rule that closes this.

## Decisions for review

- **D1. Automatic, with no syntax and no option.** An annotation would cost reference tokens (the
  reference is at 15,198 of its 15,200) and would ask the author to guess what the VM can measure.
- **D2. Only repeatable functions are cached, which is stricter than having no effects.** A function is
  repeatable when it requires and declares no effect, has no type or effect parameters, and everything it
  can reach is repeatable:
  - every builtin is listed as repeatable or not, in one table beside `builtin_effects`. A builtin that
    isn't listed fails the build, so a new one can't be forgotten;
  - not repeatable: the worker, process, connection, socket, database and file-handle operations, the
    test controls, and anything that reads state outside its arguments;
  - a call through a function value makes the caller not repeatable, since its target isn't known.
- **D3. Arguments and results are `int`, `float` and `bool`**, one to four parameters. Lists, maps
  and records can be changed after the call, so they are left out (spec 141 looks at them). Floats compare
  by their bits, so `0.0` and `-0.0` are different keys. The draft had `str` too; SC-006 decided against it.
- **D4. The budget.** Each function starts with 4,096. A miss costs 1. A hit pays back the calls and loop
  steps its result took to compute, up to a balance of 16,384. At 0 the function's call sites become plain
  calls for the rest of the run.
- **D5. A function with neither a loop nor a call is never cached**: running it is as cheap as a lookup.
- **D6. The table is bounded and starts small.** It has 1,024 entries of 64 bytes, and grows by four when
  results push each other out, to at most 4 MiB. It is reserved only in a program that has something to
  cache, outside the memory the collector scans. A full-size table from the start made short programs up to 10% slower, by
  the pages it touched.
- **D7. Off when someone is watching the calls**: with `--trace`, under coverage and in mutation runs.
  There, each call is the output.
- **D8. What may differ.** Output, exit status, error reports and recordings stay byte-identical, as in
  spec 125's D1. Its exceptions grow by one: a recursion that stopped with R0005 may now finish, when
  cached results keep it from going that deep. It never stops at a shallower depth. `--timeout` counts fewer steps, since
  fewer are taken.
- **D9. Functions that handle secrets are not cached.** A hit is faster than a miss, so timing would tell
  whether a value was seen before. `std.crypto` and `std.security`, and functions that reach them, are
  not repeatable in D2's table.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - The direct version is fast enough (Priority: P1)

An agent writes a recursive function from its definition, or computes the same date for each of 300,000
rows. It runs in milliseconds, and nobody has to add a map of earlier results.

**Independent Test**: the prototype's programs against the build before this spec.

1. **Given** `grid.vo`, **when** it runs, **then** it prints the same number in a tenth of the time or less.
2. **Given** `dates.vo`, whose 300,000 rows share 84 distinct dates, **when** it runs, **then** repeated
   calls take less time than the function does.

### User Story 2 - Nobody pays for it (Priority: P1)

A program whose arguments never repeat runs as fast as before.

1. **Given** `never.vo`, **when** it runs, **then** it is within the noise of the baseline.
2. **Given** a program that repeats for a while and then stops repeating, **when** the budget runs out,
   **then** the function goes back to plain calls.

### User Story 3 - The answer is never stale (Priority: P1)

1. **Given** `deadline.vo`, **when** it runs, **then** `in_time` is called 30 times, not once.
2. **Given** a function that reaches a non-repeatable builtin through three other functions, **when** it is
   called twice with the same arguments, **then** both calls run.

### Edge Cases

- **A runtime error in a cached function**: only returned results are stored, so a call that fails, fails
  again with the same report.
- **Contracts**: a hit means `requires` and `ensures` passed for these arguments. A contract is part of
  what the function reaches (D2).
- **A recursive call that evicts its caller's entry** loses the entry, not the result.
- **Workers and tasks** each have their own table after the fork.
- **Property tests** call a function with many inputs, which is `never.vo`'s case.

## Requirements *(mandatory)*

- **FR-001**: Calls of repeatable functions (D2, D3, D5) are answered from the table when the same
  function returned for the same arguments and the entry is still there.
- **FR-002**: Every builtin is classified, and an unclassified one fails the build (D2).
- **FR-003**: The budget bounds the loss (D4), and a function that used it up runs as if this spec did not
  exist.
- **FR-004**: The table is bounded and keeps nothing alive (D6).
- **FR-005**: No difference that D8 doesn't list. `contracts/equivalence.md` of spec 004 gets the new exception.
- **FR-006**: `fib` in `tests/speed` and `tests/speed/vm` stops measuring calls once its results are
  cached, so the gate would no longer notice a slower call. A program whose calls never repeat takes
  over that job before the cache lands.
- **FR-007**: Golden cases, each failing or wrong without its rule: D2 (direct, through other functions,
  through a function value), D3's `-0.0`, an error after a success, D8's recursion. D9 is covered by a check
  that nothing in the two modules is repeatable.
- **FR-008**: The reference says "without `uses` … the same arguments always give the same result", which
  the worker functions break today. The sentence is corrected within the token budget.

## Success Criteria *(mandatory)*

- **SC-001**: `fib(38)`, `grid.vo` and `dates.vo` run at least 20 times faster than on the baseline.
- **SC-002**: `never.vo` is at most 2% slower (median of at least 15 alternated pairs).
- **SC-003**: No program in `tests/speed/vm` is more than 5% slower.
- **SC-004**: The full suite, `diff_engines.py` with 2,000 programs, GC stress at 64 and 1, the
  instrumented build, ARM64 and RISC-V all pass.
- **SC-005**: `results.md` reports the hit rate and the time over the bench2 references. No target: the
  ceiling above says it is small.
- **SC-006**: Strings stay only if they gain at least 5% on the geometric mean of the ten bench2 programs
  with the highest ceiling. Otherwise D3 keeps numbers and bools.

## Assumptions

- The worth of this is protection against repeated work, not general speed. The CHANGELOG says so.
- A table shared between worker processes, and results kept between runs, are out of scope.
