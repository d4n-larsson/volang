# Results

- A copy of vofka, `--mutate --in src/groups.vo --max-mutants 60 src/main.vo`: 10 s, nearly all of it the 60 tests' own first run. 67 changes in
  the file, 55 caught, 5 survived, 7 not tried.
- `tests/cases/mutate/in_file`, `in_unknown`, `in_alone`; `tests/mcp.py`.
