# Results: any and all as fast as filter (2027-01-01)

The loop's state is four slots: the list, the function, the index and the function's last answer, which ends the loop when it decides.

| | Result | How it was checked |
|---|---|---|
| FR-001 | met | x86-64 and ARM64 (qemu) native code, and the build without native code |
| FR-002 | met | `tests/cases/run/native_any_all`, `native_any_all_error`: outputs taken from the build before; `--trace` files identical; `diff_engines.py --oracle` with the build before: 6,000 programs, 0 disagreements; `native_steps_calls` counts the steps of `any` |
| FR-003 | 209,715 levels, was 238,312 | `reentry_any`, `reentry_all`; the same as `map`, and `filter` stops at 187,245 |
| SC-001 | met | 10 million calls: `any` 48 to 52 ms, `all` 54 to 55, `filter` 50 (was 206 to 225, 194 to 222) |
| SC-002 | met | slowest of 9 programs 1.010, geometric mean 0.961 |

What the agent ran (four lists of 1156 numbers, each tick): 5,000 ticks took 470 ms and now 125 to 160. A written loop is still about three
times as fast, as it is for `map`, `filter` and `fold`.

`tests/native/breaks.py` has five new breakages, each caught by `native_any_all`. The interval-1 stress build passes the new cases.

`diff_engines.py --seed 157 --count 3000` against the reference engine of 2026 gives one disagreement, seed 2355, which the builds before
this give too: that program pushes to a list while it loops over it, and such additions have not been visited since the language changed.
