# Results

2027-01-02, x86-64 build.

- **Mutation testing** of `src/game.vo` in a copy of voblast: 109 changes, 6 survivors, in 5 s. The summary puts `deal` first (3 of 9), then `draw_below` and
  `new_game`, and leaves out `with_tray` and `fill_row`, the two helpers the note names.
- **The `else`**: the note's example is one error, as `else` and as `case _`, and the fix gives a program that checks
  (`tests/cases/value_match/else_for_missing`).
- **Lists**: `count`, `filled` and `flatten`, each with an example that `vo test` runs.

## Found on the way

- **A node has 16 bits of flags.** The new flag was first 65536, which C stored as 0 without a warning, and so every function counted as a helper. The golden cases
  showed it. It now has a value that only expressions used.
- **The first rule for helpers was too eager**: any file with `main` or an export had them. A case of spec 108 has a tested function that `main` does not call
  yet, and got "0 changes".

## Limits kept

- **A private function that nothing uses yet but its tests is taken for a helper**, when the tests of its file also reach code that the program uses. Its name is in the summary.
- **An exported helper in a file under `tests/`** is changed as before: nothing says that it is one. `--in FILE` keeps it out.
