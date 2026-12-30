# Feature Specification: command-line arguments

**Created**: 2026-12-30

**Status**: Implemented as `std.cli` (2026-12-30), see [results.md](results.md) for what differs from the decisions

**Input**: finding 6 of `docs/reports/feedback-std-sweep-2026-12-13.md`. `args()` gives a list of strings and every
program parses it by hand: 160 lines in voke (`src/cli.vo`), 60 in vositegen, 25 in voledger. Specs 114 and 117 left
it for a spec of its own.

How it serves Principle VI: a service comes with commands around it (`migrate`, `import`, `create-user`) that people and
scripts run in production. A mistyped flag there must be refused with a clear message, not ignored.

## Decisions for review

- **D1. A record describes the flags**, as one describes a JSON body or the settings.
  `args.parse[T: json](argv, options) -> result[T]` reads `--max-output 5` into the field `max_output`. The types,
  `@default` and the limits work as in `web.load_settings`, and every problem is reported in one `err`. No builder of
  flags and no new syntax.
- **D2. One spelling of each thing.** A flag is `--name VALUE` or `--name=VALUE`, with `_` in the field written as `-`.
  A `bool` field is a flag without a value, and is false when absent. A `list` field takes the flag several times. An
  `option.Option` field may be absent.
- **D3. Short flags are named in `options`**, a map from the letter to the field (`j` to `jobs`), since a new field
  annotation would cost every reader of the reference something for a few programs. Not supported: joined letters
  (`-kn`) and joined values (`-j8`).
- **D4. Words without a flag go to one `list[str]` field**, named in `options`. Without one, such a word is an error.
  Everything after `--` is a word, whatever it begins with.
- **D5. Subcommands are a `match` in the program.** `args.command(argv, names) -> result[str]` checks the first word,
  and suggests the closest name when it is wrong. Each command then parses the rest into its own record, so a flag of
  another command is refused by itself.
- **D6. `args.usage[T: json](program, options) -> str`** writes the usage text from the same record: flags, kinds of
  values, defaults, and a line of description for each field that `options` gives one. `parse` doesn't print or exit;
  the program decides. `--help` is a field like any other, so nothing happens behind the program's back.
- **D7. Pure.** The list of words is an argument, so tests need no process.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Flags become a checked record (Priority: P1)

1. **Given** a record with `jobs: int` (`@default(8)`, `@range(1, 64)`) and `dry: bool`, **when** `--jobs 4 --dry` is
   parsed, **then** the record holds 4 and true; with no words it holds 8 and false.
2. **Given** `--jobs 99 --drry`, **when** parsed, **then** one `err` names both problems and suggests `--dry`.
3. **Given** `-j 4` and `options` mapping `j` to `jobs`, **then** the record holds 4.
4. **Given** `build -- -x`, **then** the words are `build` and `-x`.

### User Story 2 - Several commands and a usage text (Priority: P2)

1. **Given** the commands `serve` and `migrate`, **when** the first word is `migrte`, **then** the `err` suggests
   `migrate`.
2. **Given** a flag that only `serve` has, **when** `migrate` gets it, **then** it is an unknown flag.
3. **Given** a field gets another default, **then** the usage text shows it with no other change.

### Edge Cases

- **A flag at the end without its value**, or an empty value for a number: an `err` that names the flag.
- **A value that begins with `-`** (`--offset -5`): it is the value; the word after a flag that takes one always is.
- **A flag given twice** for a field that is not a list: an `err`, not the last one.
- **`--dry=false`**: accepted, for scripts; any other value than `true` or `false` is an `err`.
- **A field of a type no flag can hold** (a record, a map), or `options` naming a field that doesn't exist: an error
  about the program, not the user's input. The plan decides whether `vo check` can report it.
- **Secrets**: a value from the command line is visible in the process list. The documentation says to use `env`.

## Requirements *(mandatory)*

- **FR-001**: D1 to D7 in a new module `std.args`, with a golden case for each scenario and edge case.
- **FR-002**: The order of problems in an `err` is that of the command line, then of the fields that are missing.
- **FR-003**: The module's row in the reference is paid for by shortening others (15,199 of 15,200 tokens today).
- **FR-004**: A page in the site's standard library guide, and the CHANGELOG.

## Success Criteria *(mandatory)*

- **SC-001**: In a copy of voke, `src/cli.vo` accepts and refuses the same command lines as before, apart from
  differences listed in the results, in at most half its lines. `NAME=VALUE` words stay voke's own.
- **SC-002**: vositegen's and voledger's parsing are replaced in copies the same way.
- **SC-003**: `make test` passes.

## Assumptions

- Completion for shells, flags read from the environment and nested subcommands are out of scope.
- Names in this spec are proposals.
