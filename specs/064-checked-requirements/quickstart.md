# Quickstart: Checked Requirements (spec 064)

Format and outputs: [contracts/vo-spec.md](contracts/vo-spec.md),
[contracts/reports.md](contracts/reports.md), [contracts/codes.md](contracts/codes.md).
States: [data-model.md](data-model.md).

Prerequisite: `make` (the native build at `bin/vo`). Work in an empty directory.

## 1. Requirements and a program in the middle of the work

`vo.spec`:

```text
FR-001 A note is saved and gets a new id.
    uses file.read("data/"), file.write("data/")
FR-002 Notes are listed newest first.
    pure
US1 A visitor keeps notes.
US1/AC1 Saving a note and listing notes shows it first.
```

`main.vo`: `@spec("FR-001") fn save(...)` whose body is `return todo("FR-001", "append the note,
return its id");`, `@spec("FR-002") fn newest_first(...)` written out, and
`@spec("FR-002", "US1/AC1") test "newest first" { ... }` that passes.

| Run | Expect |
|---|---|
| `vo check main.vo` | exit 0; one W0601 "Hole for `FR-001`: ..." |
| `vo spec status main.vo` | FR-001 open with the hole in `save`; FR-002 proven; US1 proven; US1/AC1 proven; exit as a failing test run |
| `vo spec status main.vo US1` | US1 and US1/AC1 only; exit 0 |
| `vo spec status --json main.vo` | four `requirement` records and a summary with `"open":1,"proven":3` |
| `vo query specs main.vo` | every ID with its `requirement` line, `save` and the hole under FR-001 |

## 2. The states move with the program

| Change | `vo spec status main.vo` |
|---|---|
| write `save`'s body | FR-001 unproven |
| add `@spec("FR-001") test "saves" uses file.read("data/"), file.write("data/")` that fails | FR-001 failing, with `FAIL main.vo::saves` |
| fix it | FR-001 proven; exit 0 |

## 3. Mistakes are check errors

| Change | `vo check main.vo` |
|---|---|
| `@spec("FR_002")` on a test | E0125 at the ID, fix `FR-002` |
| `@spec("FR-020")` on a test | E0125, no fix: other digits are another requirement (research R3) |
| `todo("FR-00", "...")` | E0125, no fix (FR-001 and FR-002 are equally close) |
| delete the FR-002 entry from `vo.spec` | E0125 at each `@spec` that names it |
| a second `FR-001` line in `vo.spec` | E0124 at that line, note at the first |
| the budget line with two spaces in front | E0123 with a fix |
| `@spec("FR-001")` above a `record` | E0117 |

All of them in one program are reported in one run (`tests/cases/spec/req_all_mistakes/` holds that case).

## 4. A budget holds

| Change | `vo check main.vo` |
|---|---|
| `newest_first` gains a `print` (`uses console`) | E0514 at `newest_first`: outside the budget of FR-002 (`pure`), it also uses console (a note at the call when another function brings the effect in) |
| `save` declares `file.write` with no scope | E0514: wider than the budget's `file.write("data/")` |
| the test "saves" uses `console` | no diagnostic: budgets do not bind tests |

## 5. A diff names its requirements

```console
$ git diff | vo impact main.vo --diff -
```

A diff that changes `save`: the lines of today plus `requirement FR-001 via save (vo.spec:1)`. A diff
that changes FR-002's sentence in `vo.spec`: `newest_first` and the test, `via FR-002`, then
`requirement FR-002 (vo.spec:3)` (requirements come last).

## 6. Nothing changes without `vo.spec`

Move `vo.spec` away: `vo check`, `vo test`, `vo impact` print what the previous release prints
(`build-base/vo-before-064`, a build of commit 841fbfd, is the oracle: `tests/spec_identity.py`); `vo spec status main.vo` is T0015.

## Suites

```console
$ make quick AREA=spec        # between edits
$ make test                   # once per change
$ python3 tests/spec_speed.py # FR-016, on an idle machine (part of the gate)
```
