# Contract: doc example lines (spec 091)

```text
example := (statement)* expression 'is' expression      -- on one `#     ` line
statement := any statement a test body accepts, ending with ';' (let, var, set, a call, try, if, ...)
```

The statements are everything before the last `;` at bracket depth 0.

| Line | Result |
|---|---|
| `#     twice(new Box { n: 2 }) is 4` | as today |
| `#     let b = new Box { n: 2 }; twice(b) is 4` | passes |
| `#     let s = new list[int]; push(s, 1); len(s) is 1` | passes |
| `#     let b = new Box { n: 2 }; twice(b) is 5` | fails: `expect_eq` names the example (`twice#1`) |
| `#     let a = 1;` | E0605: "An example is `EXPR is VALUE`: an expression, the word `is`, and the value it gives, after any statements (`let b = ...; f(b) is 4`)." |
| `#     let f = fn() { print("a;b"); }; 1 is 1` | the `;` inside the block and the string do not split |
