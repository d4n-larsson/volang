# Quickstart: validating spec 088

```sh
python3 tools/unicode_width.py --check       # the generated table matches the pinned Unicode 16 data
tests/run.sh tests/cases/library/std_gaps     # one golden case per function, the contract's rows
python3 tests/text_width.py                   # every code point and 50 sequences (SC-003)
python3 tests/std_gaps.py                     # 10,000 random round trips (SC-002), uuid4 shape
make quick AREA=web                           # std.web and std.security on the exported functions (SC-004)
make quick AREA=http
python3 tests/ref_examples.py
```

veamo's helpers (SC-001): `tests/cases/library/veamo_helpers` reproduces the doc examples of
`util.url_encode`, `path_encode`, `base64url_decode`, `uuid_from`, `rich.trimmed`, `hn.site` and
`width.vo` with std calls.
