# Results: loops as algebra

## The count (D1), 2026-12-27

**Decision: closed. No loop outside `tests/speed` qualifies; D1 asked for at least 5.**

`prototype/count.py` lists every `for` loop over a range whose body only assigns variables, and counts what
ruled out the others. Files with the same content count once.

| Programs | Files | Loops over ranges | Only assignments | Qualify (D2) |
|---|---|---|---|---|
| bench2 (without results) | 416 | 159 | 1 | 0 |
| voke | 23 | 16 | 0 | 0 |
| kvitter | 70 | 49 | 0 | 0 |
| vopodium | 36 | 6 | 1 | 0 |
| **D1's programs** | **545** | **230** | **2** | **0** |
| The standard library | 32 | 74 | 3 | 0 |
| 11 other vo programs, bench, examples, bench2's drafts | 321 | 214 | 4 | 0 |

The 9 loops that only assign are of three kinds:

- **Exact powers** (6): `p = p * 2`, `* 10`, `* 256`, `* x`. D2 leaves them out: from a base of 2 they overflow within 63 iterations, so
  they are always short.
- **Halving** (1, volf): `x = x / 2`, 0 after 63 iterations.
- **Doubling a text** (2, vopodium and its copy vopodium-f1), 17 times.

What ruled out the rest, most often: a branch or a call in the body. Loops in real programs read a list, a
text or a map at `i`; none adds up a formula in `i`.

Not counted: `while` loops with a counter, and `fold` over a range. D2 doesn't cover them.

The two loops that do qualify are the two `int_loop.vo` speed checks, which were written to measure the loop.
Turning them into formulas would have made a number better and no program faster.
