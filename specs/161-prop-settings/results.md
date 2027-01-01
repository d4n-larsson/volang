# Results: a test's own number of cases and time limit (2027-01-01)

| | Result | How it was checked |
|---|---|---|
| FR-001 | met | `tests/cases/prop/cases`: 20, 250 and 1 case, and 50 attempts for 5 cases |
| FR-002 | met | `tests/cases/test/timeout_set`, `timeout_option_first`, `timeout_default` |
| FR-003 | met | `tests/cases/check/test_settings`; `@case(20)`, a keyword, gets `cases` as its fix too |
| FR-004 | met | no expected output of a property without annotations changed |
| FR-005 | met | `tests/cases/fmt/test_settings`; `vo test --mutate` tried by hand on a property with both |
| FR-006 | met | `tests/ref_examples.py`, `tests/site_examples.py`; the reference has 11,692 words, about 15,199.6 tokens of 15,200 |
| SC-001 | met | `a long list is found` in `tests/cases/prop/cases`: with the sizes of the first ten cases of a hundred it passes, and misses it |
| SC-002 | met | `make test` |

An annotation counts among the file's items, and a property's inputs depend on its place among them. So adding one gives the properties from there on
other inputs, as adding a test does.
