# Contract: `clone` (spec 089)

| Name | Signature | Meaning |
|---|---|---|
| clone | `(v: T) -> T` | an independent copy: records, lists, maps and collections copied all the way down; immutable values (scalars, text, bytes, functions) are themselves; handles name the same resource |

```vo
record Span {
    text: str;
    bold: bool;
    tags: list[str];
}

fn with_text(s: Span, t: str) -> Span {
    let c = clone(s);
    set c.text = t;
    return c;
}
```

- `clone(v) == v` is true for every `v` that `==` accepts.
- After any `set`, `push`, `remove` or index assignment on the clone, at any depth, the original is
  unchanged.
- A cycle or a value nested beyond the stack limit: R0005, as `==`.
- No effect. Not a std function: `clone`, like `len`, needs no import.
