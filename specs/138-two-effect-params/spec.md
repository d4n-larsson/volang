# Feature Specification: types with two effect parameters between generic functions

**Feature Branch**: `138-two-effect-params`

**Created**: 2026-12-23

**Status**: Implemented (2026-12-23; released in 0.42.0; D1 narrowed by spec 139)

**Input**: The vopodium agent switched jackeman to std.security's browser sessions (vo 0.41.0). Passing
a `security.Browser[store.Ctx[uses D], uses clock, serve, entropy, D, X]` from one generic function to
another whose parameter has that same type failed with E0301, "Expected `T`, found `T`", two types that
print the same. It worked around it with plain closures. A minimal case:

```vo
fn take[D: effects, X: effects](b: Box[int, uses D, X]) -> int { return 1; }

fn make[D: effects, X: effects]() -> int {
    let b: Box[int, uses D, X] = new Box { f: fn(c) => 1 };
    return take(b);
}
```

With one effect parameter (`uses D`) it checked. Inference (`ty_unify`, the effect-argument case) bound
an effect set only when it held one of the callee's parameters, alone (spec 026) or after fixed effects
(spec 055: `uses W, E`). With two it gave up, and the caller reported the mismatch with the callee's own
parameters in the expected type.

## Decisions

- **D1. The general rule.** A written set `uses W, Q..., P...` (fixed effects W, parameters of other
  functions Q, the callee's parameters P) matches a value's set S when S has W, every Q and the sets of
  the P already bound. What is left of S goes to the unbound P: one takes all of it; several take one
  leftover parameter each, in the order they are declared, and the last also takes the rest. `uses D, X`
  against the caller's `uses D, X` binds them one to one. When every P is bound, S must have nothing more.
  The spec 055 rule is the case of one P.
- **D2. In order, not by use.** A split can't know what a later argument needs. When a later argument
  needs another split, it gets E0502 when the arguments are checked again after inference (spec 013 C2).
  Declared order fits the case that occurs: the same parameters forwarded.
- **D3. Scopes stay out.** A set with scopes (`file.read("data/")`) is matched only by the existing rules
  (equal sets, a lone parameter), as before.
- **D4. E0301 for types that print the same.** When the expected and the found type have the same name,
  the message names the parameter that differs and whose it is: "found a type that prints the same, but
  `D` in it is `make`'s, not `take`'s (the parameter of another function or type with the same name)".
  With no such parameter, it says the two print the same but are not the same type.

## User Scenarios & Testing

1. The minimal case above, and the vopodium shape with fixed effects (`uses clock, entropy, D, X`),
   check and run.
2. X bound by an earlier argument (`fn() -> int uses X`): D takes the rest.
3. A helper returning `Box[Ctx[uses D], uses clock, entropy, D, X]` into a `let` of that type, then
   passed on.
4. A value's set without a fixed effect the parameter's type has is still E0301.
5. With the old inference, the minimal case's E0301 names `D` and both functions.

## Results (2026-12-23)

- `src/types.c`: `unify_effset` (D1) replaces the spec 055 special case. `ty_unify`'s first rule (a lone
  parameter takes the whole set, scopes included) is unchanged.
- `src/check.c`: `ck_mismatch` with `alike_params` (D4).
- Cases: `tests/cases/generic/effects_two_params` (scenarios 1 to 3) and `effects_two_params_missing`
  (scenario 4). Scenario 5 was checked by hand against the old `types.c`: "Expected `Box[int, uses D,
  X]`, found a type that prints the same, but `D` in it is `make4`'s, not `take4`'s ...".
- `docs/errors.md` (E0301) and CHANGELOG.
