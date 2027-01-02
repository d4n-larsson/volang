# Feature Specification: what mutation testing says, one error for an `else` too many, and three list functions

**Created**: 2027-01-02

**Status**: Implemented (2027-01-02), see [results.md](results.md)

**Input**: points 6, 7, 8, 11 and 14 of the notes from voblast (`docs/vo-notes.md` there).

- **Survivors come in order of line only** (6). 190 survivors of 333 had to be counted with `sed` and `uniq` to see where nothing is checked.
- **The tests' own helpers are changed too** (7). Of 10 survivors, 5 were in functions that only tests call.
- **An `else` in a `match` on a variant is three errors** (8), and four as `case _`. The fix, "remove `else`", leaves the others.
- **Lists lack counting, filling and flattening** (11, 14).

## Decisions

- **D1. The summary of `--mutate` ends with a count for each function that has survivors**, most first: survivors, changes tried and where it is. Not for a single
  function, where the summary says it. In JSON `mutation_summary` has them as `functions`.
- **D2. A private function that only tests reach is not changed**, and the summary names it. Reaching goes through other functions and their contracts.
  Only in a file where the tests also reach code that the program uses: where they do not, as in a first example or before `main` calls a new function,
  what they reach is what they test.
- **D3. The `else` is replaced by the cases that are missing**, and its body stays: `else { return 0; }` becomes `case green, blue(_) { return 0; }`. It is one error,
  E0415, which names them; no E0401 beside it, no E0403 when every arm returns, and for `case _` no E0110 that advises `else`. With no case missing the
  fix removes the arm, as before.
- **D4. `count(xs, f)`, `filled(n, value)` and `flatten(xss)` in `std.lists`.** `filled` puts the same value in each place, so a record is shared; its comment says so.
- **D5. Not done:** `fs.write_atomic` for text (12), since `bytes.from_text` is one call; and the builtins' names (13), which is a question of its own.
