# Quickstart: validating examples in queries and edits

Prerequisite: `make` has built `bin/vo`. Save `main.vo` of [contracts/cli.md](contracts/cli.md) (without
the line numbers) in an empty directory.

## 1. References

```sh
vo query refs main.vo dist2
vo query callers main.vo dist2
```

Expected: 4 references, two of them `in example "dist2#1"` and `"dist2#2"`; 3 callers.

## 2. Rename

```sh
vo edit rename --dry-run main.vo dist2 distance2
vo edit rename main.vo dist2 distance2 && vo test main.vo
```

Expected: 4 changes, two in lines 7 and 8; then `PASS distance2#1`, `PASS distance2#2`.

## 3. Add a field

```sh
vo edit add-field main.vo Point "z: float = 0.0" && vo test main.vo
```

Expected: 7 changes (the declaration and six literals); both examples pass.

## 4. An example that does not check

Change line 7's call to `dist3(...)`, then:

```sh
vo query refs main.vo distance2
vo edit rename main.vo distance2 dist2
vo check main.vo
```

Expected: 3 references (line 7 is not listed, nothing is printed about it); the rename changes 3
places and prints one W0604 at line 7, exit 0; `vo check` reports nothing.

## 5. Lookups and impact

```sh
vo query type-at main.vo main.vo:8:7
git diff > change.diff   # after editing the body of dist2
vo impact main.vo --diff change.diff
vo test --list --diff change.diff main.vo
```

Expected: the signature and documentation of the function; `impact` lists the examples `vo test`
selects.

## 6. Nothing else moved

```sh
make quick AREA=query
make test
python3 tests/ref_examples.py
```

Expected: every existing `query`, `edit` and language-server case passes unchanged; the reference is
at most 15,000 tokens.
