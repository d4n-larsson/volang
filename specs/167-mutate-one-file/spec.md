# Feature Specification: mutation testing of one file

**Created**: 2027-01-01

**Status**: Implemented (2027-01-01), see [results.md](results.md)

**Input**: point 15 of the notes of the agent that built vofka with vo 0.49.0. `vo test --mutate src/groups.vo` changed the whole program, since
a path names an entry and its program with it. One file could only be chosen with a diff. The agent copied four files elsewhere to test two.

## Decisions

- **D1. `--in FILE`, with `--mutate`.** A path keeps its meaning: an entry, with everything that it imports.
- **D2. The tests stay the program's.** A file is often tested from another one. `--filter`, `--test` and `--spec` choose fewer.
- **D3. FILE is written as vo writes it** (`src/groups.vo`), as in `--test`. Any other path is T0001, before a test runs.

## Requirements

- **FR-001**: `vo test --mutate --in FILE PATH` tries the changes in FILE only, and counts only those.
- **FR-002**: FILE not being one of the program's own files, or `--in` without `--mutate`, is T0001.
- **FR-003**: the `test` tool of `vo mcp` takes it as `in`.

## Not done

- Running the fastest tests first for each change. Measured on vofka: 10 s with and without, so it was taken out again.
