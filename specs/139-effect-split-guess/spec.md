# Feature Specification: no guessed split of leftover effects

**Feature Branch**: `139-effect-split-guess`

**Created**: 2026-12-23

**Status**: Implemented (2026-12-23; not released)

**Input**: vo 0.42.0 (spec 138) broke vopodium, which checked clean on 0.41.0. `auth.routes[D, X, S]`
takes `start: fn(store.Ctx[uses D], http.Request, int) -> result[http.Response] uses S` and returns
`list[web.Route[store.Ctx[uses D], uses clock, entropy, D, S, X]]`. Its caller passes lambdas that use
`clock, serve, entropy, D, X` and annotates the result `uses clock, serve, entropy, D, X`. Inference from
the expected result type bound D and X one to one and gave S the leftover `serve`. Then the lambdas
failed with E0502 against `uses serve`. Before spec 138, a set with several parameters never matched, so
the lambdas bound S.

## Decisions

- **D1. Only a set's lone parameter takes the leftover.** Spec 138's D1 gave the last unbound parameter
  whatever was left. That is a guess: a fixed effect left over may belong to any of the set's parameters,
  and S also needs the effects its function arguments use. Now, when the set's only parameter is unbound,
  it takes what is left, as in spec 055. Otherwise the unbound parameters match only when what is left is
  as many parameters and nothing else, one each, in declared order. In any other case the set doesn't
  match: the parameters stay open for the other arguments to bind, as in 0.41.0.
- **D2. What spec 138 fixed stays fixed.** Its three scenarios (`uses D, X` forwarded, X bound by an
  earlier argument, a helper's result) are the one-to-one case.

## User Scenarios & Testing

1. vopodium's shape, reduced: `routes[D, X, S]` with a lambda argument for S and an expected result
   type that has a fixed effect more. It checks and runs. On 0.42.0 it was E0502 and E0301.
2. The spec 138 cases still check and run.
3. vopodium at 3215c32 checks clean (`vo check src/main.vo`).

## Results (2026-12-23)

- `src/types.c`: `unify_effset`.
- Case: `tests/cases/generic/effects_three_params` (scenario 1). It fails on 0.42.0 and passes on 0.41.0.
- Scenario 3 was checked by hand.
