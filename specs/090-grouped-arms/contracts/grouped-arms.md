# Contract: grouped match arms (spec 090)

```text
arm      := 'case' pattern (',' pattern)* block
pattern  := name | name '(' '_' ')' | name '(' ')' | name '(' binding ')' | literal | constant
```

A `name '(' binding ')'` pattern only in an arm with one pattern (E0416 otherwise).

```vo
variant Key {
    char(str);
    enter;
    home;
    end;
    insert;
}

fn on_key(k: Key) -> list[str] {
    match k {
        case char(c) {
            return [c];
        }
        case enter {
            return ["\n"];
        }
        case home, end, insert {
            return new list[str];
        }
    }
}

fn tag(t: str) -> str {
    match t {
        case "s", "strike", "del" {
            return "strike";
        }
        else {
            return t;
        }
    }
}
```

| Source | Result |
|---|---|
| a case missing from every arm | E0401 (fix: one new arm per missing case) |
| a case or value in two arms, or twice in one | E0402 / the value arms' repeat error, at the repeated pattern |
| `case a(x), b { }` | E0416 at `x`: "`x` would not exist when `b` matched: an arm with several cases binds nothing; write `case a(x) { ... }` as its own arm." |
| `case a, b, { }` | E0110 (a pattern expected after `,`), fix removing the `,` |
| `else` in a variant match / missing in a value match | E0415 / E0414, unchanged |

`vo fmt`: `case a, b, c {` on one line when it fits, else one pattern per line.
