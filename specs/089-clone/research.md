# Research: An independent copy of a value

As of `766c24af`.

## R1. A user-visible builtin, typed like the other generic builtins

`clone(v: T) -> T`: a new name in `builtin_names` (`src/check_expr.c`, id 138, `B_CLONE`), typed in
`check_builtin`'s switch (one argument, the result its type), no effect bit, a dispatch case in
`src/rt_call.c` that passes the argument's static type (as `values_equal` and `__to_json` receive one).
Registration points found for `get_or` (spec 009): `check_expr.c` (name, typing), `rt_call.c`
(dispatch), `vo.h` (id), the reference's builtin table, `site/pygments_vo/pygments_vo.py` (the highlighter's
builtin list). The tree-sitter grammar and the LSP read builtins from the toolchain (`vo doc --json`),
so they need nothing.

## R2. The copy: walk the value by its static type, as `values_equal` does

`long rt_clone(long v, Type *t, Node *call)` in `src/interp.c` beside `values_equal`, same structure
and the same guards (`POLL`; R0005 for cycles and over-deep values with rt_render.c's guard: the native stack, the C root stack's margin and a depth of 50,000 (a plain `check_stack` let a cycle fill the root stack first: T0003), `rt_concrete` for
type parameters):

| Type | Clone |
|---|---|
| int, float, bool, void, str, bytes, function | the same value (immutable) |
| list[T] | a new list, each element cloned |
| map[K, V] | a new map, keys and values cloned (a key may be a record of scalars, whose fields can still be set) |
| ordered_map, ordered_set | a new collection with the same comparison function, keys (and values) cloned |
| priority_queue, deque | `coll_copy`, then each element replaced by its clone |
| record | a new record, each field cloned (type from `field_type_in`) |
| variant, result, Option | the same value when the case has no payload; else a new variant of the same case with the payload cloned |

Handles (`Database[E]`, `Conn[E]`, `Worker[...]`, `Socket[E]`) are records or ints naming a runtime
table entry: cloning copies the name, so the clone uses the same resource (spec US3).

Sharing inside a value is not kept: each path is copied (spec US3, scenario 4), which is what a walk by
type does without a visited table.

**Alternatives**: the workers' transfer form (encode then decode, `src/task.c`): already handles every
sendable type, but refuses functions (E0314) and allocates an intermediate byte buffer; the walk is
smaller and keeps functions. A shallow copy: rejected in the spec (the aliasing stays one level down).

## R3. GC

Each step allocates (new list, map, record, variant); the source and the partial result are rooted
across allocations (`GC_ROOT`), as `to_j` in `src/json_derive.c` does. The GC stress run at interval 1
is the check.

## R4. Reference

Builtin table: `| clone | (v: T) -> T | an independent copy: records, lists, maps and collections copied all the way down |`.
Record paragraph: "Records are references: ... points to the same record" gains "; `clone(r)` makes an
independent one, `set` then changes only it." About 30 words: a cut of the same size in the same
change.

## R5. Name check

`clone` is not used as a local, parameter, function, field or type name in the repository's tests,
examples and std, nor in the vo programs beside it (veamo, vorelay, voledger, vositegen, kvitter, ...).
The tasks re-check with `vo check` over the examples and the golden cases after adding it.
