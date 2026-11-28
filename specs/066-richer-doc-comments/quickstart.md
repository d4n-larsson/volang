# Quickstart: validating richer doc comments

Prerequisite: `make` has built `bin/vo`. The program is `geo.vo` from
[contracts/cli.md](contracts/cli.md); save it in an empty directory.

## 1. Examples run

```sh
vo test geo.vo
```

Expected: two tests pass (`geo.vo::dist2#1`, `geo.vo::dist2#2`), exit 0.

Change the second example's value to `1.0` and run again. Expected: one passes, one fails; the report
names `geo.vo:12`, expected `1.0`, actual `0.0`; the exit status is the failing one.

```sh
vo test geo.vo --list
vo test geo.vo --test 'geo.vo::dist2#2'
```

Expected: two entries of kind `example`; then only the second runs.

## 2. An example that does not check

Change the first example to `dist3(...) is 25.0`. Expected: `vo test geo.vo` reports the unknown name
at its span in the comment line and runs nothing; `vo check geo.vo` reports nothing.

Change it to `dist2 gives 25.0`. Expected: E0605 from `vo test`, nothing from `vo check`.

## 3. Several examples and paragraphs

```sh
vo doc geo.vo dist2
vo doc --json geo.vo dist2
vo query type-at --json geo.vo geo.vo:13:4
```

Expected: the outputs of the contract: two paragraphs, two example lines; `summary` and `examples` in
both JSON answers, `example` and `description` still there.

## 4. Nothing else moved

```sh
make quick AREA=doc
make test
```

Expected: the existing `doc`, `query` and `test` golden cases pass; the only expected outputs that
changed are those of programs with example lines under `vo test` (research R11).

## 5. Speed (SC-005)

Generate a file with 200 documented functions, one example each, and time `vo test` on it with and
without the example lines on the native build. Expected: the difference is under one second.

## 6. Reference budget

```sh
python3 tests/ref_examples.py
```

Expected: at most 15,000 tokens, 0 problems.
