# Contract: commands and records

Schema version stays 1. No field is added or removed. New: the value `example "ITEM#N"` of `in` and of
an impact name, and the warning W0604.

The program below is `main.vo` (spec 066's `geo.vo` with a `main`):

```text
 1  record Point {
 2      x: float;
 3      y: float;
 4  }
 5
 6  # The squared distance between a and b.
 7  #     dist2(new Point { x: 0.0, y: 0.0 }, new Point { x: 3.0, y: 4.0 }) is 25.0
 8  #     dist2(new Point { x: 1.0, y: 1.0 }, new Point { x: 1.0, y: 1.0 }) is 0.0
 9  fn dist2(a: Point, b: Point) -> float {
10      return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y);
11  }
12
13  fn main() uses console {
14      print(str(dist2(new Point { x: 0.0, y: 0.0 }, new Point { x: 3.0, y: 4.0 })));
15  }
```

## `vo query refs`, `vo query callers`

```text
$ vo query refs main.vo dist2
main.vo:9:4 declaration: fn dist2(a: Point, b: Point) -> float {
main.vo:7:7 call in example "dist2#1": #     dist2(new Point { x: 0.0, y: 0.0 }, new Point { x: 3.0, y: 4.0 }) is 25.0
main.vo:8:7 call in example "dist2#2": #     dist2(new Point { x: 1.0, y: 1.0 }, new Point { x: 1.0, y: 1.0 }) is 0.0
main.vo:14:15 call in main: print(str(dist2(new Point { x: 0.0, y: 0.0 }, new Point { x: 3.0, y: 4.0 })));
4 references
```

```json
{"v":1,"kind":"ref","target":"dist2","role":"call","file":"main.vo","start":{"line":7,"col":7},"end":{"line":7,"col":12},"text":"dist2","in":"example \"dist2#1\""}
```

The order is the existing one (the declaration, then by file and position as today's rule gives it).
`callers` lists the three calls. A name in description text, in a string or in an unread example line
is not listed.

## `vo query type-at`

At a name or expression inside a read example line: the answer for the same name or expression in
code, with `doc` for a documented item. Elsewhere in a comment, on `is`, or in an unread line: T0004 as
today.

## `vo impact`

An affected example is listed like an affected test, named `example "dist2#1"` (JSON `"name"`,
`"role":"test"`), at the example line. The examples listed are those `vo test --diff` selects.

## `vo edit rename`, `vo edit add-field`

Changes inside read example lines are made, and listed with `--dry-run`, like changes in code:

```text
$ vo edit rename --dry-run main.vo dist2 distance2
main.vo:7:7 dist2 -> distance2
main.vo:8:7 dist2 -> distance2
main.vo:9:4 dist2 -> distance2
main.vo:14:15 dist2 -> distance2
renamed dist2 to distance2: 4 changes in 1 file (dry run, nothing written)
```

`add-field main.vo Point "z: float = 0.0"` adds `, z: 0.0` to the six literals (four in examples).

Refusals are today's, with today's messages; a refused edit changes nothing.

### W0604 `example_not_read`

| Code | Name | Severity | Fixable | Trigger |
|---|---|---|---|---|
| W0604 | `example_not_read` | warning | no | `vo edit` succeeded, and an example line of the program does not have the form `EXPR is VALUE` or does not check, so its names were not seen. At the line's text, in the edited program. One per line. |

Printed before the change lines, in the form of every warning (text, and a `diagnostic` record with
`--json`); the summary's `warnings` counts them; the exit status is 0.

## Unchanged

`vo check`, `vo run`, `vo build`, `vo fmt`: nothing from example lines, as in spec 066. `vo test`: as
in spec 066. Every command on a program with no example lines: byte-identical output. Package and
standard-library files: not read. Example lines above a `test` or a `prop`: not read.

## The language server

Hover, go-to-definition, find-references and rename at a name inside a read example line answer as at
a use of that name in code; references and rename include uses in examples. Published diagnostics do
not include anything from example lines.
