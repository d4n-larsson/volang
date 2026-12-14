# Feature Specification: a connection fits a type that allows more effects

**Feature Branch**: `122-effect-widening`

**Created**: 2026-12-14

**Status**: Implemented (2026-12-14; not released)

**Input**: the voswarm peer, finding 2:

- "Conn[uses net] (dialed) and Conn[uses serve] (accepted) can't share a list (E0301, also with
  list[Conn[uses net, serve]]). I needed a variant Sock plus three wrappers (read_exact, write_all,
  close). A Conn type with both effects, or letting the narrower types fit, would remove that."

Reproduced with 0.30.0:

```
fn keep(conns: list[tcp.Conn[uses net, serve]], c: tcp.Conn[uses net]) {
    push(conns, c);   # E0301: Expected `tcp.Conn[uses net, serve]`, found `tcp.Conn[uses net]`.
}
```

Function values already work this way: a `fn() uses console` fits `fn() uses console, net`
(`ty_func_fits`), and only the reverse is an error (E0502). A record's effect argument doesn't widen
like that. Types are compared for identity, so `Conn[uses net]` and `Conn[uses net, serve]` are simply
different types.

Using a `Conn[uses net, serve]` needs both effects: `read[E](c: Conn[uses E]) uses E` with E = net,
serve. The program that holds such a list has both. At run time each connection still checks the
effect it was opened under (`rt_check_effect(e->effect)` in `src/tcp.c`), so widening the type gives
nothing away.

## Decisions for review

- **D1. The rule (changed in implementation).** A value of `tcp.Conn[uses A]` fits where
  `tcp.Conn[uses B]` is expected when every effect in A is in B (`es_covers`). Only `Conn` widens.
  The draft widened every record or variant whose effect parameter no field uses. That broke spec 026:
  `sqlite.Database[uses file.read]`, from `open_readonly`, is deliberately an error where
  `Database[uses file.read, file.write]` is expected (scenario 3 there, `tests/cases/sqlite/effects_readonly`).
  For `Database` the effect says what the value can do. For `Conn` it only says how the connection was
  opened, and every use checks it again at run time.
- **D2. No rule for user types yet.** A user record with an effect parameter could say whether it widens.
  That needs syntax (an annotation on the parameter), and no program has asked for it. Until then, user
  records stay exact.
- **D3. Only at the top of a value, never inside a container.** A `list[Conn[uses net]]` does not fit
  `list[Conn[uses net, serve]]`, because a list is mutable: through the wider type the program could push a
  `Conn[uses serve]` into the narrow list. Each element widens where it goes in: `push`, a list literal
  with an expected type, a `let` with a type, an argument, a return, a field.
- **D4. Unannotated literals pick the first element's type, as today.** `[accepted, dialed]` with no
  expected type is still E0301. With `let conns: list[Conn[uses net, serve]] = [accepted, dialed];`
  it's fine. Joining the effects of a literal's elements is possible, but it isn't needed here.
- **D5. Generic inference is unchanged.** `push[T](xs: list[T], x: T)` takes T from `xs`. Then `x` is
  checked against T with the new rule, which is the voswarm case.
- **D6. Docs.** A sentence in the reference's effects section, "a type's effect argument may be wider
  than the value's: `Conn[uses net]` fits `Conn[uses net, serve]`". It has to fit the 15,200-token
  budget, probably by trimming elsewhere. Also a sentence in std.tcp's `Conn` comment, and the site's
  effects guide.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - One list of connections (Priority: P1)

A peer keeps `conns: list[tcp.Conn[uses net, serve]]`, pushes both dialed and accepted connections,
and reads, writes and closes them with std.tcp's functions directly, with no wrapper variant.

**Acceptance Scenarios**:

1. The `keep` example above checks clean.
2. `let c: tcp.Conn[uses net, serve] = dialed;` checks clean. The reverse, a `Conn[uses net, serve]`
   given where `Conn[uses net]` is expected, is E0301 naming both types, as today.
3. `list[Conn[uses net]]` given where `list[Conn[uses net, serve]]` is expected is still E0301.
4. A function that reads a `Conn[uses net, serve]` but declares only `uses net` is still E0501.
5. User records don't widen, with or without a field that uses the parameter (`Box`, `Handle`), and
   neither does `sqlite.Database` (spec 026's case is unchanged).
6. Run: a program that pushes one dialed and one accepted connection into one list and echoes through
   both behaves as with two lists.

## Requirements *(mandatory)*

- **FR-001**: D1 to D5 in the checker, at every place that calls `expect_type` (one rule in one
  function, not per caller).
- **FR-002**: `vo fmt`, `vo doc` and `vo edit` are unaffected: no new syntax.
- **FR-003**: D6's docs, and a CHANGELOG entry.

## Success Criteria *(mandatory)*

- **SC-001**: Scenarios 1 to 6 as golden check and run cases.
- **SC-002**: voswarm's `Sock` variant and its three wrappers can be deleted, with the check still
  96 of 96.
- **SC-003**: Every existing case passes unchanged, including the spec 055 effect-argument cases
  (`tests/cases/generic/effect_args_*`).

## Results (2026-12-14)

- `ty_effect_widens` (`src/types.c`) recognizes std.tcp's `Conn` by its file and name. `expect_type` calls it
  after `ty_func_fits`. `check_list` checks each element of a literal against an expected element type that
  is wider than the first element's type.
- Cases: `tests/cases/tcp/one_list` (push, an annotated literal, and an echo through both kinds) and
  `tests/cases/generic/effect_widening` (the five refusals). `tests/cases/sqlite/effects_readonly` passes
  unchanged.
- Docs: the reference's effect-parameter line (the budget stays under 15,200), std.tcp's `Conn` comment,
  the site's generics guide, and CHANGELOG.
