# Data model: a faster interpreter

The structures the engine changes may touch. Each change is made only if its technique is kept
(research R10). The layout lives in `src/vo.h` with `CHECK_OFFSET` lines, which are updated with it.

## Instr (today 32 bytes)

| Field | Size | Today | May change |
|---|---|---|---|
| `handler` | 8 | the handler's label address | no |
| `a` | 4 | destination slot offset | no |
| `b` | 4 | first operand slot offset | no |
| `c` | 8 | constant, second slot, jump target, callee declaration, `GenericSite *` | for `CALL_FAST`: the callee's `CompiledFn *` after linking (R3.1); for fused instructions: a packed constant and slot |
| `node` | 8 | the source node, for errors, ticks and `cur_node` | only in Phase 3 (R5): moved to a side table, 24-byte instructions |

**Rules:**
- An instruction that can raise has, in `node` or in the side table, the node of the part that raises.
- A fused instruction contains at most one part that can raise (R4).
- No jump lands on the second half of a fusion. The peephole only fuses within a straight run.

## CompiledFn

| Field | Today | May change |
|---|---|---|
| `code`, `n`, `slots`, `nparams`, `decl` | as today | Phase 3 adds a side table of nodes (`nodes`, one per instruction) |
| — | — | R3.3 may add a count of leading slots that must be zeroed, or a bitmap of them |

## Frame (today 64 bytes of header, then the slots)

| Field | Read by | May change |
|---|---|---|
| `parent` | return, error reports, effect walk | no |
| `fn` | error reports (`frame_values`), traces, the effect walk | candidate to derive from `code->decl` (R3.2), only if every reader can |
| `call` | error reports (`at` lines), R0005 | no |
| `targs` | generic code, closures | not stored on the fast path if always 0 there is proven (R3.2) |
| `effects` | effect checks (R0010) | no |
| `code` | return path, traces | candidate (R3.2) |
| `rpc`, `rdst` | return | no |

A smaller header changes the depth at which R0005 fires, which the contract allows (it can only grow).

## Profile counts (build-profile only)

Written to stderr at exit by a `VO_PROFILE` build, as one JSON object:

```json
{"ops": {"call_fast": 1664080, "...": 0},
 "pairs": {"sub_int_k>call_fast": 1664078, "...": 0},
 "calls": 1664080, "returns": 1664080, "slots_zeroed": 3328160}
```

- `ops` and `pairs` use the handler names without `op_`.
- `pairs` counts consecutive dispatches, including across a jump.
- `tests/vm_profile.py` prints the top 20 of each per program, and the share of calls and returns.

## The value stack (spec 125, T022a)

`VSTACK_SIZE` grows from 32 to 40 MiB. Its region has a 4 GiB gap to the next one, and pages are
committed only when touched.

`map`, `filter` and `fold` keep their loop's state in the caller's frame (4, 6 and 5 slots). The old
path held 2 or 3 temporaries, and its native recursion stopped first. With the larger stack, every
R0005 case in the suite stops deeper than before:

| Case | Depth before | Depth after |
|---|---|---|
| `run/reentry_map` | 190,650 | 209,715 |
| `run/reentry_filter` | 182,361 | 187,245 |
| `run/reentry_fold` | 182,361 | 201,649 |
| `run/reentry_any` | 190,650 | 238,312 |
| `run/reentry_all` | 190,650 | 238,312 |
| `run/reentry_sort_by` | 199,728 | 249,660 |
| `run/stack` | 419,428 | 524,286 |
