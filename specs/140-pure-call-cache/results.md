# Results: a cache for pure calls

Measured on x86-64, 2026-12-27, against the build of `fe729a2d` (vo 0.42.1). Medians of alternated pairs, `vo run`,
startup included. Rust: `rustc -O`, the same algorithm, startup not included.

## Speed

| Program | Before | After | | Rust |
|---|---|---|---|---|
| `fib(38)` | 1,023 ms | 1.0 ms | about 1,000× | about 100 ms |
| `grid.vo` | 200 ms | 1.0 ms | about 200× | 31–37 ms |
| `dates.vo` | 221 ms | 7.6 ms | 29× | 19–20 ms |
| `collatz.vo` | 568 ms | 246 ms | 2.3× | 56–66 ms |
| `never.vo` | 325 ms | 324 ms | 1.00× | not run |

`tests/speed/vm`, new over old: `calls` 0.999, `closures_generics` 1.017, `int_loop` 1.004, `list_work` 1.046,
`map_count` 1.035, `records` 0.986, `str_build` 0.971, `text_scan` 1.014, `fib` 0.026. The VM-bound six:
1.011. `list_work` and `map_count` run none of the new code; `list_work` moves by a few percent with any
growth of the binary (spec 125).

## bench2: the ordinary program

- **Hits:** 6,011 in 62.5 million calls, over 1,527 runs. 10 of 104 programs have any.
- **Time:** 1.008 over the 104 programs (geometric mean, 60 paired runs each). The same binary against itself measured
  between 0.994 and 0.998 with this method, so there may be a cost of up to 1%, about 0.05 ms a run, and there is no gain.
- **Startup:** `vo check` on voke 0.98, a hello-world 0.98: unchanged within the noise.

So this is what the spec said it would be: protection against repeated work, not general speed.

## Strings: built, measured, dropped (SC-006)

SC-006 asked for 5% on the ten bench2 programs with the highest ceiling.

| | Ten highest | All 104 |
|---|---|---|
| The same binary again | 0.999 | 0.994 |
| Numbers, bools and strings, 4 MiB table from the start | 1.029 | 1.012 |
| Numbers, bools and strings, growing table | 1.013 | 1.006 |
| Numbers and bools (early version) | 1.003 | 0.997 |

- With strings there were 14 times as many hits (86,487), and still no time saved. These programs take 1 to
  5 ms, and most calls that repeat are cheap ones.
- A program that repeats longer gains: 3 million calls over 50 distinct strings ran 2.2 times faster.
  That is what a service looks like, so spec 141 should measure it there.
- Hashing by 8 bytes, comparing bytes and dropping entries at each collection all worked, with GC cases
  that failed when the rule was removed.

## What went wrong on the way

- **The prototype's rule was unsound** (spec, "What the prototype showed"). The rule is now decided on compiled
  code, from a list every builtin must be in.
- **Plain calls got 5% slower three times, each time with the cache switched off as well.** Each was code
  generation in `vm_run`, not the cache:
  - `&r` passed to a helper kept `r` in memory for every instruction;
  - jumps from the new handlers into `op_call_fast` and `return_r` changed the code of both;
  - `(int)frame->rdst` compiled to a load and a separate sign extension, on the path a returned value is read
    back from.

  A build with the feature compiled in but never used is what told these from the cost of the cache.
- **Tried without effect:** a function header that keeps instructions within cache lines.

## Success criteria

| Criterion | Result |
|---|---|
| SC-001, at least 20× on three programs | Met: about 1,000×, 200×, 29× |
| SC-002, `never.vo` at most 2% slower | Met: 1.00× |
| SC-003, nothing in `tests/speed/vm` over 5% slower | Met: worst 1.046 |
| SC-004, the suites | Met on x86-64: `make test`, GC stress at 64 and 1, the instrumented and trapping builds, 1,000 programs compared with GC stress, lint. ARM64 and RISC-V (emulated): 3 and 2 cases time out in a full run (`image/fit_clean`, `image/fit_sizes`; `crypto/password` on ARM64). vo 0.42.1 fails the same cases, and each passes alone. `make gate` as a whole was not run |
| SC-005, bench2 | Above |
| SC-006, strings | Not met: strings dropped |

## Tests

- `tests/cases/run/pure_values`, `pure_error`, `pure_contract`, `pure_deep`, `tests/cases/process/pure_unrepeated`.
  Expected output was written by the build before this spec, except `pure_deep`, which stopped with R0005 there (D8).
- Broken on purpose, each was caught: `started()` listed as repeatable (`pure_unrepeated`), floats compared
  as numbers (`pure_values`), a builtin in neither list (does not compile).
- `tests/pure_calls.py` (in `make gate`) reads from the profile build which functions are remembered, since most
  mistakes don't show in what a program prints. It covers D2, D3, D5 and D9.
- `tests/speed/calls.vo` and `tests/speed/vm/calls.vo` measure calls now that `fib` doesn't (FR-006).
