# Results: `vo fmt` breaks groups that hold a block function literal

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-10

`fm_wrapped` (`src/fmt.c`), which every call, list and record literal asks whether to write its items
one per line, also answers yes when an item before the last spans lines (`fm_spans`: a block function
literal, or a call, list, record or `try` holding one). `fm_pick` is unchanged (plan: with FR-001, a
group's lines after a body are closing lines or start another group, which it already breaks).

| Criterion | Result |
|---|---|
| SC-001 | `fmt/block_lambda_items`: the reproduction, a list of two block literals, a call with one before its last argument and one nested in a call, formatted one item per line; a block literal as the last item, and arrow literals, unchanged; the runner's `fmt --check` of the output passes (idempotent). Failed before the change. `examples/secure-notes/src/store.vo`, as written, is now canonical (`vo fmt` leaves it). |
| SC-002 | 45 of 46 `fmt` cases unchanged; `fmt/sig_params.expected.vo` had the shape (`}, 3);` after a block literal argument) and now has the call one argument per line. Old and new `vo fmt` compared on all 3,065 repository `.vo` files: 12 differ, each only by this rule (`secure-notes/src/store.vo`, a bench2 reference, 10 golden case inputs). The case inputs are left as written (not format-checked; their outputs quote line numbers). `fmt_corpus.py` (1,659 files), all 1,654 golden and 418 step cases, `site_examples.py`, `build_examples.py` pass. |

The 15 std files that `vo fmt --check` reports were reported before this change as well (unchanged).
Long tests (run 2026-12-10, over specs 094 and 095 together): `make test` passes; the instrumented build (ASan, UBSan) 1,654 of 1,654 with no report; GC stress at interval 1, ARM64 and RISC-V under qemu all pass (`run/oom_small` under stress, `crypto/password`, `image/fit_clean` and `image/fit_sizes` under qemu timed out under the parallel load and pass alone).
