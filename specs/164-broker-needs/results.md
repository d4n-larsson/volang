# Results

- `tests/broker.py`: 20 checks, plain and over TLS, each also replayed from its recording. Two golden cases for limits on an `Option`.
- A 4 MiB send with `write_some` to a reader that starts late arrives whole. `wait_any` sleeps its whole limit while the connection is full.
- A line of 100 MB is skipped within a live-data limit of 20 MiB.
- Found on the way: a TLS 1.3 server's session tickets make a connection ready to read for `wait` and `wait_any`, though no data
  came. It was so before. A read with a short limit takes them.
