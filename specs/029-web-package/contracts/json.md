# Contract: derived JSON conversion and field annotations (spec 029)

## std.json additions

```text
# The JSON form of any value whose type is `json` (see the table): records as objects, lists as arrays, ...
export fn to_json[T: json](v: T) -> Json

# The value of type T that j describes, checking every field's limits; err lists every problem with its path.
export fn from_json[T: json](j: Json) -> result[T]

# Spec 084: from_json, except that a key T does not declare is skipped, at every depth.
export fn from_json_lenient[T: json](j: Json) -> result[T]
```

`T: json` is a new constraint (beside `ordered` and `effects`): `int`, `float`, `bool`, `str`, `bytes`,
`list[T]`, `map[str, V]`, and records and variants made of them. Anything else is E0328 at the place the
type is bound, naming the part: "`Note` cannot be converted to JSON: field `on_save` is a function."

| vo | JSON |
|---|---|
| `int` / `float` / `bool` / `str` | integer / number / `true`,`false` / string |
| `bytes` | base64 string |
| `list[T]` / `map[str, V]` | array / object (map order) |
| record | object, keys = JSON keys (`@json`, else the field name; spec 084), declaration order |
| case without a value | `"case"` |
| case with a value | `{"case": value}` |
| std.option `Option[T]` (spec 076) | `null` for `none`, the value's form for `some` (both ways) |

`from_json` errors: `"<path>: <reason>"` joined by `"; "` in document order. Reasons: `missing`, `unknown
field`, `expected <JSON type>, got <JSON type>`, `not an integer`, `out of range for int`, `unknown case
"x" (expected one of: a, b)`, `not base64`, `at least N characters`, `at most N items, got M`, `at least N`,
`at most N`, `does not match <pattern>`. Paths: `text`, `tags[2]`, `owner.name`, `(root)`.

NaN and infinite floats encode as `null` (and `null` decodes to nothing but an `Option`'s `none`: elsewhere a problem).

## Field annotations

On the lines above a record field, at most one of each:

```text
record NewNote {
    @size(1, 200)
    text: str;
    @size(0, 5)
    @default([])
    tags: list[str];
    @range(1, 5)
    @default(3)
    priority: int;
    @pattern("[a-z0-9-]+")
    slug: str;
}
```

| Annotation | Allowed on | Notes |
|---|---|---|
| `@size(min, max)` | `str` (characters), `list`, `map` | int literals, `0 <= min <= max` |
| `@range(min, max)` | `int`, `float` | literals of the field's type, `min <= max` |
| `@pattern("re")` | `str` | whole-text match, std.regex syntax, checked as `regex("...")` |
| `@default(v)` | scalars, enum-like variants (`Priority.normal`), lists (`[]` only) | must satisfy the field's other limits |
| `@header("Name")` | `str`, `int`, `float`, `bool` fields of a std.web input record | see web.md |
| `@json("key")` | any field | the field's JSON key, both ways (spec 084): non-empty, unique in the record; a row, settings and std.web's top-level input fields keep the field's name |

Annotations affect `from_json` (and std.web binding) only, except `@json`, which also names the key `to_json` writes. Misuse is E0329.

A key that is absent (spec 084): the field's `@default`; for an `option.Option[T]` field `none`; otherwise `missing`.

## `new Name {}`

A record without fields is built with `new Name {}`.
