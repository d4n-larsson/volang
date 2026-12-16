---

description: "Task list for vo-lang spec 089: An independent copy of a value"
---

# Tasks: An independent copy of a value

**Input**: Design documents from `specs/089-clone/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R5), data-model.md, contracts/clone.md, quickstart.md

**Tests**: REQUIRED (constitution IV). Golden cases and `tests/clone_check.py` land first and fail.

**Organization**:
- Foundational: the builtin's registration and typing (every story calls it).
- US1 (P1) records, nested; US2 (P1) values from collections, lists and maps; US3 (P2) immutable
  values, functions, handles, cycles, sharing. One function (`rt_clone`) serves all three: it is written
  in US1 for records and lists, extended in US2 and US3.
- Polish: reference with a cut, guide, highlighter, CHANGELOG, results. `make test` and the long runs
  are deferred to the end of the feedback batch (the user's call); the GC stress run over the new cases
  is not long and is done here (T014).

## Conventions

- **Surface**: exactly contracts/clone.md. Decisions: research.md R1–R5 (the walk's table in R2).
- Golden cases in a new directory `tests/cases/clone/` (`NAME.vo`, `.out`, `.code`; `.cmd` only when not
  `run {}`), one per story.
- Between edits: `make quick AREA=match` (it covers check, run, fmt, doc) plus `tests/run.sh
  tests/cases/clone`.
- **No existing golden case may change** except builtin listings (`vo doc` of builtins, if a case
  prints them), read line by line.

---

## Phase 1: Foundational (blocking)

- [X] T001 Register `clone`: `src/vo.h` `#define B_CLONE (138) /* spec 089: clone(v: T) -> T */`,
  `B_LAST` 138; `src/check_expr.c` `B_COUNT` 138, `"clone"` in `builtin_names` at 138 (no fixed
  signature: typed in the switch); in `check_builtin`'s switch `case B_CLONE:` one argument
  (`check_argc(call, 1)`), result `check_arg(call, 0, expected)` (pass the expected type through, as
  `expect_eq` does, so `let c: T = clone(x)` and generic code type it); `src/rt_call.c` `BU_CLONE`, the
  static assert term, `case BU_CLONE: return rt_clone(a0, arg0_type(call), call);`; a stub `rt_clone`
  returning `a0` in `src/interp.c` with its prototype in `src/vo.h`. No effect bit.
- [X] T002 `make` with zero warnings; `vo check` a one-line program calling `clone(1)` (clean) and
  `clone()` (the arity error `len()` gives).

---

## Phase 2: User Story 1 - A changed copy of a record (Priority: P1) 🎯 MVP

**Independent Test**: `tests/cases/clone/records`.

- [X] T003 [P] [US1] Write `tests/cases/clone/records.vo`, `.out`, `.code` (0): veamo's `Span` (9
  fields, one `tags: list[str]`), `with_text` as `let c = clone(s); set c.text = t; return c;`; prints
  the original and the copy's text and bold; `clone(s) == s` true; `with_text(s, "x") == s` false; a
  record with a nested record and a list field: change the clone's nested field and `push` to its list,
  print the original's (unchanged).
- [X] T004 [P] [US1] Create `tests/clone_check.py` (docstring: spec 089; `--quick` 100 values;
  `VO_BIN` honoured): generates (seeded) 1,000 vo programs' worth of values in ONE vo program: a record
  type tree (records with int, str, list[int], map[str, int], a nested record, Option[int]) and builds
  values from a seed list; for each value: `let s = clone(v); let saved = clone(v);` then a change chosen
  by index (set a field, push, set a map key, set a nested field, set an Option) applied to `s`, and
  prints `str(v == saved) + " " + str(s == v)`; the script expects `true false` on every line (or
  `true true` for a change that writes the same value, which the generator avoids).
- [X] T005 [US1] Run both; confirm failure (records: the clone aliases, `false` where `true` expected,
  since the stub returns the same value).
- [X] T006 [US1] `src/interp.c` `long rt_clone(long v, Type *t, Node *call)` per research R2 for
  records, lists, maps, variants and results (structure of `values_equal`: `POLL(1)`,
  `check_stack(call)`, `rt_concrete`; `field_type_in` for record fields and variant payloads,
  `case_payload` for results); root the source and the partial result across each allocation
  (`GC_ROOT`), new list with `list_new` + `list_push`, new map with `map_new` + `map_set(out, key,
  value, key_type)`, new record with `alloc_obj(OBJ_RECORD, n * 8)`, new variant with
  `pg_new_variant(tag, payload)`.
- [X] T007 [US1] Run T003–T004; fix until they pass.

---

## Phase 3: User Story 2 - Values from collections (Priority: P1)

**Independent Test**: `tests/cases/clone/collections`.

- [X] T008 [P] [US2] Write `tests/cases/clone/collections.vo`, `.out`, `.code`: veamo's test bug (a record
  pushed to a list, `let s = clone(xs[0]); set s.id = 2; push(xs, s);`: `xs[0].id` unchanged, two
  elements); `clone` of a list and of a map then `push`/`set`/`remove` on the clone; `ordered_map`,
  `ordered_set`, `deque` and `priority_queue` (a custom comparison) cloned then changed: originals
  unchanged, order and comparison kept (pop order of the cloned queue equals the original's).
- [X] T009 [US2] `src/interp.c` `rt_clone`: the four collection kinds per R2 (`coll_copy`, then replace
  each value/element with its clone when the element type is mutable: list, map, record, collection,
  variant or result with a payload). Run T008; fix until it passes.

---

## Phase 4: User Story 3 - What cannot or need not be copied (Priority: P2)

**Independent Test**: `tests/cases/clone/edges` and `tests/cases/clone/cycle`.

- [X] T010 [P] [US3] Write `tests/cases/clone/edges.vo` (run): scalars, `str`, `bytes` (same value), a
  record with a function field (the clone's function gives the same result), a record holding a
  `sqlite.open_memory()` database (the clone queries the same table), a generic `fn dup[T](x: T) -> T {
  return clone(x); }` used with int, a record and a list; a record whose two fields hold the same list
  (after clone and a `push` through one field of the clone, the other field of the clone is unchanged:
  sharing not kept). Write `tests/cases/clone/cycle.vo`: a record type that can reach itself (a list of
  itself) made cyclic by `push(r.children, r)`, then `clone(r)`: R0005 as `r == r` gives (`.code` and
  `.err` as `tests/cases` cases with R0005 do; check one for the exit code and layout).
- [X] T011 [US3] `rt_clone` for functions and immutable kinds (return as is) is already the default
  branch; confirm the database handle is a record or int that clones to the same name; run T010; fix.

---

## Phase 5: Polish & Cross-Cutting Concerns

- [X] T012 [P] `docs/reference.md`: the builtin table row from contracts/clone.md (after `get_or` or in
  name order as the table is ordered); the record paragraph's "Records are references: ..." sentence
  gains "; `clone(r)` makes an independent copy, which `set` then changes alone." Cut the same number of
  words elsewhere; `python3 tests/ref_examples.py` ≤ 15,200, 0 problems; note before/after.
- [X] T013 [P] `site/docs/guide/records-and-variants.md`: a section "Changing a copy" with the
  `with_text` example (a `vo` block with `output`), saying records are references and `clone` copies all
  the way down; `site/pygments_vo/pygments_vo.py` builtin list gains `"clone"`; `python3
  tests/site_examples.py`.
- [X] T014 GC stress: `make STRESS=1`; `tests/run.sh --stress 1 tests/cases/clone`; and `python3
  tests/clone_check.py --quick` with `VO_BIN=build-stress/vo` if the script honours it.
- [X] T015 [P] `CHANGELOG.md` `## Unreleased`: `clone(v)` (spec 089), and that `clone` is now a builtin
  name (a local of that name is E0203).
- [X] T016 Wire `"clone_check.py --quick"` into `Makefile`'s test list and the `match` quick area's
  scripts in `tools/quick.sh`; `make quick AREA=match`; `tests/run.sh tests/cases` (all golden cases).
- [X] T017 Write `specs/089-clone/results.md`; spec.md Implemented (date; not released; long tests
  pending); `docs/reports/feedback-veamo-2026-12-09.md` row 6 "done (spec 089: clone, no spread syntax)". Commit.

---

## Dependencies & Execution Order

- T001 → T002 first. T003, T004, T008, T010 (tests) can be written in parallel with them.
- US1 (T005–T007) → US2 (T009) → US3 (T011): all extend `rt_clone`, one after another.
- Polish: T012, T013, T015 in parallel; T014 after US3; T016 → T017 last.

## Parallel Example

```text
Together: T001 (registration), T003 (records case), T004 (clone_check.py), T008, T010 (the other cases)
Together after the stories: T012 (reference), T013 (guide, highlighter), T015 (CHANGELOG)
```

## Implementation Strategy

- **MVP**: Phase 1 + US1: `clone` of records (and the lists and maps inside them).
- US2 adds collections; US3 confirms the edges.
- One commit after T017: "spec 089: clone, an independent copy of a value".
