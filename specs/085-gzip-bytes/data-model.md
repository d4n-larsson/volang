# Data model: spec 085

No new types. `from_gzip` maps `bytes` (gzip data) and an `int` (the maximum, ≥ 0) to
`result[bytes]`; see [contracts/from-gzip.md](contracts/from-gzip.md) for every outcome.
