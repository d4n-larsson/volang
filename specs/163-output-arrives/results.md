# Results: what is printed arrives, or somebody is told (2027-01-01)

| | Result | How it was checked |
|---|---|---|
| FR-001, FR-002 | met | `tests/output.py`: a read, a send, an HTTP request and `process.run` |
| FR-003, FR-004 | met | the same, with `/dev/full`: told, told once, a status of its own, not told, replayed |
| FR-005 | met | the same: 100,000 lines through a non-blocking pipe; 0.49.0 lost 96,080 of them and ended with 0 |
| FR-006 | met | `tests/ref_examples.py`, `tests/site_examples.py` |

Each of the eleven checks fails with 0.49.0. Printing 200,000 lines takes as long as before.
