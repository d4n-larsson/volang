# Quickstart: validating spec 091

```sh
tests/run.sh tests/cases/doc_examples/statements     # the contract's rows (vo test, vo test --list)
python3 tests/example_forms.py                       # std's examples parse with the program parser
make quick AREA=docs
python3 tests/ref_examples.py
```
