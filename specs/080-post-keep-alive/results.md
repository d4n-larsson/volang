# Results: kept connections for clients that only send POSTs

- `tests/http_keep.py` (HTTP, HTTPS): 3 of 3 runs pass; the build before fails its expectations.
- POSTs back to back against `tests/http_server.py` (closes after every response without saying so),
  four programs at once, 2,000 each, three rounds: before 0 failures (7.2 s), reusing unproven
  connections 44% failing (rejected), with probation 0 failures (6.6 s).
- The relay's load step (2,000 events, 2 subscribers, 24 attempts at a time) against HTTP/1.1
  subscribers with a backlog of 5, on a loaded desktop, three interleaved rounds: delivery latency p50
  585 / 1,600 / 1,235 ms before, 60 / 63 / 60 ms after; transit p50 23 ms before, 4 ms after; listen
  overflows 105 before, 2 to 8 after. Against HTTP/1.0 subscribers (nothing can be kept) no change.
