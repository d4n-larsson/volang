# vo query

`vo query` answers questions about a program from the checker itself: who calls a function, every reference to a name, the type at a position, and which tests prove which requirement.

## Synopsis

```text
vo query [--json] callers ENTRY NAME
vo query [--json] refs ENTRY TARGET
vo query [--json] type-at ENTRY FILE:LINE:COL
vo query [--json] specs ENTRY
```

`ENTRY` is the program's entry file, the one `vo run` or `vo test` would be given. Only the files it
imports, directly or not, are searched. Because answers come from the checker, a string, a comment or an
unrelated local with the same name never matches, which a text search cannot promise.

An example in a doc comment, `#     EXPR is VALUE`, is a comment line that is also code, and
[`vo test` runs](../guide/tests.md#examples-in-comments-are-tests) it. The queries read the examples of the
program's own files. A use inside one is listed by `refs` and `callers` like any other, and says which
example it is in where a use in code names its function (`call in example "dist2#1"`, `"in"` in JSON);
`type-at` answers at a name or an expression inside one. An example that does not check is left out
without a message, because `vo test` reports it.

| Query | Answers |
|---|---|
| `callers ENTRY NAME` | the call sites, and uses as a value, of a function or builtin |
| `refs ENTRY TARGET` | the declaration and every use of a target |
| `type-at ENTRY FILE:LINE:COL` | the type of the name or expression at that position, where the name is declared, and its documentation |
| `specs ENTRY` | every requirement ID and what names it: its line of `vo.spec` when the program has one, then functions, holes, tests and properties |

A `TARGET` is:

| Form | Means | Example |
|---|---|---|
| `name` | a top-level function, record or variant, in any file of the program | `tax` |
| `Record.field` | a record field | `Item.price` |
| `Variant.case` | a variant case | `Shape.circle` |
| `FILE:LINE:COL` | whatever is at that position, including parameters, locals and type parameters | `main.vo:6:9` |

`LINE` and `COL` are 1-based, and `COL` counts characters, as in diagnostics. A missing name is
[T0004](../errors/T0004.md), with the closest name when there is one. A name declared in two files of the
program is [T0005](../errors/T0005.md), which lists the declarations, so you can give the one you mean
as `FILE:LINE:COL`. The rules are in the reference's
[Querying and editing programs](../reference/querying-and-editing-programs.md).

A program with check errors is still answered, for the parts that check; a syntax error that stops the
checker is not.

## Options

| Option | Meaning |
|---|---|
| `--json` | One record per answer (`ref`, `type_at` or `spec`), then a `summary` record. |

## Output

Text, on stdout. `callers` and `refs` print one line per reference, `FILE:LINE:COL ROLE in FUNCTION: LINE`,
where `ROLE` is `declaration`, `call`, `value` (a function used as a value), `type` (in a type), `import`
or `use` (anything else: a read, a field, a record literal's field, a case), and `FUNCTION` is the enclosing
function, `test "name"` or `prop "name"` (absent at top level). `refs` lists the declaration first; `callers`
lists only `call` and `value`. Then a count: `6 references`.

`type-at` prints `FILE:LINE:COL NAME: TYPE (declared at FILE:LINE:COL)` on a name, or
`FILE:LINE:COL EXPRESSION: TYPE` on an expression. When the name is a function, record, variant, field,
case, library item or builtin, two indented lines follow: its declared signature and its description.

The description comes from the comment lines directly above the declaration, the same convention the
standard library uses. A `#` line alone separates paragraphs, and each line `#     EXPR is VALUE` is an
example ([`vo test` runs them](../guide/tests.md#examples-in-comments-are-tests)). This is what an editor
shows on hover:

```text
# The squared distance between a and b.
#
# Cheaper than the distance: use it to compare distances, not to show them.
#     dist2(new Point { x: 0.0, y: 0.0 }, new Point { x: 3.0, y: 4.0 }) is 25.0
#     dist2(new Point { x: 1.0, y: 1.0 }, new Point { x: 1.0, y: 1.0 }) is 0.0
export fn dist2(a: Point, b: Point) -> float {
```

In JSON the answer gains `"doc"`, the record `vo doc --json` prints for the item (`signature`,
`description` and its first paragraph as `summary`, `example` and all of them as `examples`, `effects`, …; fields get `"item":"field"` and `"owner"`, cases `"item":"case"`).
Locals and parameters have no `doc`. `vo doc ENTRY NAME` prints the same for an item of the program. `specs` prints `ID  FILE:LINE:COL test "name"` per pair,
IDs sorted, then a count of IDs.

When the program has errors, the text ends with `note: the program has N errors; answers cover the parts that check`.

With `--json`:

```json
{"v":1,"kind":"ref","target":"tax","role":"call","file":"pricing.vo","start":{"line":14,"col":38},"end":{"line":14,"col":41},"text":"tax","in":"total"}
{"v":1,"kind":"type_at","file":"main.vo","start":{"line":5,"col":9},"end":{"line":5,"col":14},"text":"items","type":"list[pricing.Item]","name":"items","declaration":{"file":"main.vo","start":{"line":5,"col":9},"end":{"line":5,"col":14}}}
{"v":1,"kind":"spec","id":"total/tax","tests":[{"name":"total adds tax","kind":"test","file":"main.vo","start":{"line":10,"col":1}}]}
{"v":1,"kind":"summary","command":"query","errors":0,"warnings":0,"truncated":0,"files":2,"results":1}
```

`type_at` has `name` and `declaration` only on a name. The `summary` counts the program's check errors and
warnings, the files loaded and the `results`.

## Exit statuses

| Status | When |
|---|---|
| 0 | Answered, even when the program has check errors. |
| 64 | Usage error ([T0001](../errors/T0001.md)), unknown target ([T0004](../errors/T0004.md)) or ambiguous target ([T0005](../errors/T0005.md)). |
| 65 | A file has an error that stops the checker (a syntax error). |
| 66 | A file cannot be read ([T0002](../errors/T0002.md)). |

## Example

A program in two files:

```vo
# file: pricing.vo
export record Item {
    name: str;
    price: int;
}

export fn tax(amount: int) -> int {
    return amount / 4;
}

export fn total(items: list[Item]) -> int {
    var sum = 0;
    for item in items {
        set sum = sum + item.price + tax(item.price);
    }
    return sum;
}
```

```vo
# file: main.vo
import pricing;

fn main() uses console {
    let items = [new pricing.Item { name: "pen", price: 4 }, new pricing.Item { name: "book", price: 20 }];
    print("total " + str(pricing.total(items)));
}

@spec("total/tax")
test "total adds tax" {
    expect_eq(pricing.total([new pricing.Item { name: "pen", price: 4 }]), 5);
}
```

```console
$ vo query callers main.vo total
main.vo:6:26 call in main: print("total " + str(pricing.total(items)));
main.vo:11:15 call in test "total adds tax": expect_eq(pricing.total([new pricing.Item { name: "pen", price: 4 }]), 5);
2 references
$ vo query refs main.vo Item.price
pricing.vo:4:5 declaration: price: int;
main.vo:5:50 use in main: let items = [new pricing.Item { name: "pen", price: 4 }, new pricing.Item { name: "book", price: 20 }];
main.vo:5:95 use in main: let items = [new pricing.Item { name: "pen", price: 4 }, new pricing.Item { name: "book", price: 20 }];
main.vo:11:62 use in test "total adds tax": expect_eq(pricing.total([new pricing.Item { name: "pen", price: 4 }]), 5);
pricing.vo:14:30 use in total: set sum = sum + item.price + tax(item.price);
pricing.vo:14:47 use in total: set sum = sum + item.price + tax(item.price);
6 references
$ vo query type-at main.vo main.vo:5:9
main.vo:5:9 items: list[pricing.Item] (declared at main.vo:5:9)
$ vo query type-at main.vo main.vo:6:20
main.vo:6:11 "total " + str(pricing.total(items)): str
$ vo query specs main.vo
total/tax  main.vo:10:1 test "total adds tax"
1 requirement ID
$ vo query --json callers main.vo tax
{"v":1,"kind":"ref","target":"tax","role":"call","file":"pricing.vo","start":{"line":14,"col":38},"end":{"line":14,"col":41},"text":"tax","in":"total"}
{"v":1,"kind":"summary","command":"query","errors":0,"warnings":0,"truncated":0,"files":2,"results":1}
$ vo query refs main.vo totl
error[T0004]: Nothing named `totl` in this program. Did you mean `total`?
```

`Item.price` matched the field in record literals and field reads, in both files; a local or a map key
named `price` would not have. On the `+` at column 20, `type-at` answers for the whole expression it
belongs to. To change what a query found, use [vo edit](edit.md); to see what a change affects, use
[vo impact](impact.md).
