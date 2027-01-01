# Results: budgets, clocks and stops that say what is true (2027-01-01)

| | Result | How it was checked |
|---|---|---|
| FR-001 | met | `tests/cases/spec/budget_passed`: straight, through one and two functions in between, in an anonymous function, and a test that may |
| FR-002 | met | `tests/workers.py --group stop-input`, and by hand with `sleep` in a built program |
| FR-003 | met | the same: a signal and a plain end, by line and all at once |
| FR-004 | met | `tests/cases/test/clock_in_waits`: wait, accept, the three reads, start_tls, an HTTP request, UDP, and a worker from both sides |
| FR-005 | met | `tests/cases/collections/oset_ops` |
| FR-006 | met | `tests/ref_examples.py`, `tests/site_examples.py` |

Tried on a copy of vofka, with a budget on the two parts that are given `http.stopping`: both calls are E0514. With `time.stop_requested` they are
not, and W0501 says that the client no longer needs `serve`. One of its 59 tests fails with the new clock, `a silent member is removed within
a second`: its broker passes time in turns of 250 ms and is checked exactly at 1000, and each turn is now 251, as reading a fixed clock adds 1.
