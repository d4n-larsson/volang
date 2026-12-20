# Feature Specification: `old(e)` in `ensures`, a value as it was when the function started

**Feature Branch**: `134-old-in-ensures`

**Created**: 2026-12-20

**Status**: Implemented (2026-12-20; not released)

**Input**: comparing vo's contracts with Rattle's (Anthropic, research preview, 2026-12-17). Rattle's
`ensures` names a mutated argument before and after the call:

```
pub fn push(&mut self, value: T)
    ensures { self.new ≡ self.old ++ [ value ] }
```

vo can't say that. Parameters are read-only (E0208), but lists, maps and records are references, so a
function can change what an argument holds. Its `ensures` sees only the state at exit:

```vo
fn deposit(a: Account, amount: int)
    requires amount > 0
    ensures a.balance == ??? + amount {   # no way to name the balance before the call
    set a.balance = a.balance + amount;
}
```

So today a contract can't describe what a function does to its arguments, and that is what most functions
that return nothing do. vo has no global variables, so every change a function makes that a contract could
see is reachable from a parameter.

## Decisions for review

- **D1. The syntax is `old(e)`, allowed only in `ensures`.** Eiffel, Dafny, JML (`\old`) and Ada (`X'Old`)
  all spell it this way, so agents already know it. `old` does **not** become a keyword: it is a common
  name in existing code (std.text's `replace(s, old, replacement)`, locals in examples and tests). Inside
  an `ensures`, a call written `old(...)` is always this form. Everywhere else `old` stays an ordinary
  name. One cost: an `ensures` can't call a user function named `old`. Conditions are pure, so a wrapper
  with another name does the same job.
- **D2. When it's evaluated.** Each `old(e)` is evaluated once per call, at entry: after every `requires`
  passes and before the body runs. At each exit the `ensures` reads the saved value. Two identical
  `old(...)` in one function are two snapshots. Merging them saves little, so we skip it.
- **D3. A reference is copied.** If `e`'s type is or contains a list, map, record or ordered collection,
  the snapshot is `clone(e)` (spec 089: deep, handles and function values kept as they are, a cycle is
  R0005). Without the copy, `old(xs)` would be `xs`. Scalars, `str` and `bytes` can't change, so they
  aren't copied. The copy costs time proportional to the value on every call, so the docs point to the
  cheap form: `old(len(xs))` saves one `int`, while `len(old(xs))` copies the whole list.
- **D4. What `e` may contain.** Anything an `ensures` condition may contain, except two things.
  `ret` is a new E0606 (`old_of_ret`): there is no return value at entry. An `old(...)` inside another,
  or inside an anonymous function (which runs later, in a frame of its own), is a new E0607
  (`old_misplaced`; the draft said `nested_old` and missed the anonymous function). In a `requires` or a function body, a call `old(...)` where `old` names nothing
  is E0608 (`old_outside_ensures`) instead of the usual unknown-name error, and its message says where
  `old` works. Purity is already enforced (E0603) and covers `e`.
- **D5. No warning for `old(n)` on a scalar parameter.** Parameters are read-only, so `old(n)` is
  always `n`. The result is right, it is just redundant. Decide on a warning later, once real programs
  show whether agents write this.
- **D6. The R0013 report shows the snapshots.** Runtime errors already list the frame's parameters and
  locals. A failing `ensures` also lists each `old(...)` by its source text and saved value
  (`old(a.balance) = 100`). Seeing the before and after values side by side is how you debug these
  failures.
- **D7. Functions without `old` don't change.** No new slots, no new instructions. Functions with
  `ensures` but no `old` compile exactly as they do today.
- **D8. Docs.** The reference's Contracts section gets one bullet and the `deposit` example. It has to
  fit the 15,200-token budget, probably by trimming elsewhere. Also catalog entries for E0606–E0608 with
  a broken and a fixed example, the site's contracts guide, and the CHANGELOG.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - A contract says what a function does to a record (Priority: P1)

An agent writes `deposit` with `ensures a.balance == old(a.balance) + amount`. A body that sets the
balance to `amount` fails at the closing `}` with R0013, and the report shows the old balance.

**Acceptance Scenarios**:

1. The `deposit` above, with `old(a.balance)`, checks clean and runs, and the `ensures` is checked on
   every call.
2. With the body `set a.balance = amount;`, a call with a starting balance of 100 is R0013 at the
   closing `}`, and the report shows `old(a.balance) = 100`.
3. A `vo test` failure from it has cause `ensures_broken`, as today.

### User Story 2 - A contract on a function that changes a list or map (Priority: P1)

**Acceptance Scenarios**:

1. `fn add(xs: list[int], x: int) ensures len(xs) == old(len(xs)) + 1 and xs[len(xs) - 1] == x` checks
   clean and passes. A body that pushes twice is R0013.
2. `fn drop(m: map[str, int], k: str) ensures not has(m, k) and len(m) <= old(len(m))` checks clean.
3. `ensures xs == old(xs)` on a function that changes `xs` is R0013. Without D3's copy it would pass,
   and that is the bug this scenario guards against.
4. `old(e)` where `e` holds a cycle is R0005 at entry, pointing at the `old(...)`.

### User Story 3 - Mistakes get a precise diagnostic (Priority: P2)

**Acceptance Scenarios**:

1. `ensures old(ret) > 0` is E0606.
2. `ensures old(old(len(xs))) == 0` is E0607.
3. `requires old(n) > 0` is E0608, and so is `let x = old(n);` in a body.
4. A function with a parameter named `old` (std.text's `replace`) checks and runs unchanged, with or
   without an `ensures` that reads the parameter `old` as a plain name.
5. An `ensures` with `old(...)` that needs an effect is E0603, as today.

## Requirements *(mandatory)*

- **FR-001**: D1 to D4 in the checker. Recognize `old(...)` only while checking an `ensures` clause
  (`check_clauses`, `src/check.c`), give it the type of `e`, and record each occurrence on the
  function's `Fx`.
- **FR-002**: Compiling (`src/compile.c`): `c_prologue` evaluates each recorded `old(e)` after the
  `requires` jumps, into its own frame slot, and clones it when D3 applies. Inside the epilogue's
  conditions an `old(...)` node reads its slot. The slots are frame slots, so the GC roots them the
  same way as other locals (prove it at `--stress 1`).
- **FR-003**: D6, the report of R0013.
- **FR-004**: `vo fmt` needs no changes, since `old(e)` is call syntax. `vo edit rename`, `vo query refs`
  and `vo impact` see the names inside `old(...)` like any other names. `--mutate` makes no mutants
  inside `old(...)`, as with the rest of a contract (`c_in_contract`).
- **FR-005**: D8's docs and the three catalog entries, with `vo explain` for each.

## Success Criteria *(mandatory)*

- **SC-001**: Scenarios 1 to 3 of each story as golden check and run cases under `tests/cases/contract/`.
- **SC-002**: Every existing case passes unchanged, including std.text's `replace` and the spec 005
  contract cases.
- **SC-003**: Functions without `old` compile to the same bytecode as before (D7). The benchmark numbers
  don't move.
- **SC-004**: The cases pass under `tests/run.sh --stress 1`, because the snapshots are new GC roots.
- **SC-005**: The reference stays under its 15,200-token budget.

## Out of scope

- Proving contracts statically. vo checks contracts at run time. `old` adds before-state to what a
  contract can say. It doesn't make vo a verifier.
- `old` in `prop` bodies or `check` statements. A test can take its own `clone` before calling.
- Loop invariants and type invariants (Rattle has both). They would be separate specs if a program
  asks for them.

## Results (2026-12-20)

- Checker (`src/check.c`): `check_old`, called from `check_call_inner` for a call named `old`. While
  `check_clauses` checks the `ensures`, it records the call and a new slot (`ck_locals++`, so the body never
  reuses it) in `Fx.olds` (FX_OLDS). `check_ident_as` reports E0606 for the `ret` symbol inside `old(...)`.
  A checked `old(...)` stays an N_CALL with neither builtin id nor callee, so every AST walker treats it as
  a call of its argument (no 16-bit node flag was free).
- Compiler (`src/compile.c`): `c_snapshots`, in `c_prologue` after the `requires` jumps, compiles each
  argument into its slot, through a copy of the call as `clone` unless the type is `int`, `float`, `bool`,
  `str` or `bytes`. `cexpr` reads the slot. With no `old`, the loop emits nothing, so other functions
  compile as before (SC-003).
- Trace (`src/vm.c`, `frame_locals`): on R0013, each `old(...)` by its source text. The name is a new
  string while `fl_add` allocates, so it is rooted: `--stress 1` caught that (the first version freed it).
- Cases: `tests/cases/contract/old_*` (record, list/map/generic/error exit, the copy, a cycle, the
  diagnostics, `old` as a parameter and as a function, `vo test`'s cause). `old_cycle` runs stress at 64,
  as `clone/cycle` does: a 50,000-deep copy with a collection on every allocation times out.
- Docs: the reference's Contracts bullet. To stay under 15,200 tokens, `(vo fmt puts them there)` and the
  R0012 trace note went, Records points to References instead of repeating it, and References copies with
  `clone(xs)` instead of `slice(xs, 0, len(xs))`. Catalog entries E0606 to E0608 (`contracts/codes.md`),
  the site's contracts guide (a section that replaces "there is no way to refer to the value a parameter
  had on entry"), and CHANGELOG.
- `make test` passes, and `tests/run.sh --stress 1 tests/cases/contract` passes.
