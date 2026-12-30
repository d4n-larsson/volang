# Results: command-line arguments (2026-12-30)

| | Result | How it was checked |
|---|---|---|
| FR-001 | met, with the changes below | `tests/cases/library/cli_flags` (every scenario and edge case), `cli_field`, `cli_options` |
| FR-002 | met | the rows `order` and `missing` of `cli_flags` |
| FR-003 | met | 15,199 of 15,200 tokens; shortened: the rows of `std.udp`, `std.matrix`, `std.path`, `std.terminal` and `std.image` |
| FR-004 | met | the section "std.cli: the command line" of the library guide; CHANGELOG |
| SC-001 | half met: 87 lines against 159, where at most 80 was the goal | see below |
| SC-002 | met for what is accepted; shorter only in vositegen | see below |
| SC-003 | met in two steps, not in one run | `make test`: everything passed but one time limit each in `workers.py` (`input/volume`) and `stream.py` (`files/in under 10 s`), on a machine with other load. Both scripts pass when run alone |

## What differs from the decisions

- **The module is `std.cli`, not `std.args`.** A module named `args` hides the builtin `args()` in a file that imports it
  (E0201), and every program that uses the module calls that builtin. The function is `parse_args`, after `parse_json` and `parse_csv`.
- **`options` is a record `cli.Options[T]`** (D1, D3, D6). `usage` has no parameter or result of type `T`, and vo has no written
  type arguments, so `options` carries it. `parse_args` then needs no annotation either.
- **Letters and descriptions are one list**, `[cli.flag("jobs", "j", "steps at a time")]`, not two maps: vo has no map literal.
- **An absent list is empty**, as an absent `bool` is false. `@size(1, 9)` asks for at least one.
- **A field no flag can hold, and options that do not fit the record, are R0012** at the call, on the first run of the
  program with any command line. `vo check` doesn't report them.
- **The word after an unknown flag is not a problem of its own** when the program takes no words, since it is likely
  the flag's value.

## SC-001: voke

`src/cli.vo` was rewritten in a copy and compared with the old one on 72,400 command lines (each command with up to three
of 19 words). The same lines were accepted, with the same values, except:

- a flag without a value given twice (`-k -k`) is now refused;
- `-` is now a word (a target), where it was an unknown option;
- `-f --` and `--profile --` at the end are refused, since the copy splits the line at the first `--` before it parses
  (`a=b` is a target after it);
- `--max-output 0` and `--profile ""` are now accepted, as the defaults they are. `@range` and `@size` can't stand on an
  `Option` field, and a default must be within the limits, so "absent, or at least 1" can't be written.

The long forms `--file`, `--jobs`, `--keep-going` and `--dry` are new. Lines are those that aren't blank, without the tests.
The new file also describes each flag, which the old one didn't. voke's own suite in the copy: 145 passed, 3 failed. The
three compare the old messages, or refuse `--max-output 0` and `--profile ""`.

## SC-002: vositegen and voledger

- **vositegen** (up to four more of eight words after each command): the only difference is that a flag given twice is
  refused. 48 lines against 73, types included.
- **voledger**: flags may now stand in any order, and a word that begins with `-` is no longer taken for a file, a pattern or a
  category (`rules add --month a` was accepted). 105 lines against 26: the old function only counts the arguments,
  and the program then reads them by position (`a[3]`). The new one gives each command's values by name.

## Found on the way

- `web.load_settings` could not read a setting called `body` from the environment unless it was a `str`: a rule for `std.web`'s request bodies
  applied to it. Fixed.
- `vo doc` left `std.udp` out of its list, and its two examples had never run. Fixed.
