# Contract: commands and records

Schema version stays 1. Fields and one value of `test_kind` are added; nothing is removed or renamed.

The program used below, `geo.vo`:

```text
record Point {
    x: float;
    y: float;
}

# The squared distance between a and b.
#
# Cheaper than the distance: use it to compare distances, not to
# show them.
#     dist2(new Point { x: 0.0, y: 0.0 }, new Point { x: 3.0, y: 4.0 }) is 25.0
#     dist2(new Point { x: 1.0, y: 1.0 }, new Point { x: 1.0, y: 1.0 }) is 0.0
fn dist2(a: Point, b: Point) -> float {
    return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y);
}
```

## `vo doc ENTRY NAME` and `vo doc NAME` (one item)

```text
fn dist2(a: Point, b: Point) -> float
    The squared distance between a and b.

    Cheaper than the distance: use it to compare distances, not to show them.
    example: dist2(new Point { x: 0.0, y: 0.0 }, new Point { x: 3.0, y: 4.0 }) is 25.0
    example: dist2(new Point { x: 1.0, y: 1.0 }, new Point { x: 1.0, y: 1.0 }) is 0.0
```

An item with one paragraph and one example prints exactly as before.

## `vo doc` lists (no name, a module, a package)

Each item's description line is its `summary`:

```text
fn dist2(a: Point, b: Point) -> float
    The squared distance between a and b.
```

## The doc record (`vo doc --json`; `doc` in `vo query type-at --json`)

```json
{"v":1,"kind":"doc","module":"geo.vo","name":"dist2","item":"fn",
 "signature":"fn dist2(a: Point, b: Point) -> float",
 "description":"The squared distance between a and b.\n\nCheaper than the distance: use it to compare distances, not to show them.",
 "summary":"The squared distance between a and b.",
 "example":"dist2(new Point { x: 0.0, y: 0.0 }, new Point { x: 3.0, y: 4.0 }) is 25.0",
 "examples":["dist2(new Point { x: 0.0, y: 0.0 }, new Point { x: 3.0, y: 4.0 }) is 25.0",
             "dist2(new Point { x: 1.0, y: 1.0 }, new Point { x: 1.0, y: 1.0 }) is 0.0"]}
```

- `summary` is present exactly when `description` is; `examples` exactly when `example` is.
- The order of the existing fields does not change; `summary` follows `description`, `examples`
  follows `example`.

## `vo query type-at` without `--json`

Today's line, the signature, then every paragraph of the description, each indented as the description
is today, with an empty line between paragraphs. Examples are not printed here (unchanged).

## `vo test`

An example is a test. It is run, counted and reported as one; only its identifier and its listing kind
tell it apart.

Identifier: `FILE::ITEM#N` (`geo.vo::dist2#2`); for a field or a case `FILE::OWNER.MEMBER#N`. `N`
counts the item's examples from 1 in the order written.

A failing example is reported as a failing `expect_eq` at the example's line, with the same lines and
the same JSON fields a test's report has (`expected`, `actual`, the location). A runtime error in an
example is reported as in a test.

`--test geo.vo::dist2#2` runs that example. `--filter`, `--diff`, `--coverage` and `--mutate` treat
examples as tests. `--spec` never selects one.

### `vo test --list`

```text
geo.vo::dist2#1 (example, geo.vo:11:7)
  dist2(new Point { x: 0.0, y: 0.0 }, new Point { x: 3.0, y: 4.0 }) is 25.0
```

```json
{"v":1,"kind":"test_entry","id":"geo.vo::dist2#1","name":"dist2#1","test_kind":"example",
 "file":"geo.vo","start":{...},"end":{...},"doc":"dist2(...) is 25.0","uses":"","spec":[]}
```

`test_kind` gains the value `example`. `uses` is the documented function's clause.

### Diagnostics (from `vo test` only)

| Code | Name | When | Fix |
|---|---|---|---|
| E0605 | `example_form` | a doc comment line starting `#` and five spaces is not `EXPR is VALUE` | none |
| existing | | a lex, parse, name, type or effect error inside an example, at its span in the comment line | as the code has today |

They come in the same pass as the program's other diagnostics; with any of them `vo test` runs nothing
and exits as for a program that does not check. `vo check`, `vo run`, `vo build`, `vo query`, `vo fmt`
and the language server do not read example lines as code.

Not affected: the examples of standard-library and package items; comment lines above a `test` or a
`prop`.

## The documentation site

A standard-library item's page shows every entry of `examples` and the paragraphs of `description`.
