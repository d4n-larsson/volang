# Quickstart: validating spec 089

```sh
tests/run.sh tests/cases/clone                 # records, nesting, lists, maps, collections, variants,
                                               # functions, handles, cycles (R0005), generic code
python3 tests/clone_check.py                   # 1,000 generated nested values: clone == original, and
                                               # random changes to the clone leave the original as saved
tests/run.sh --stress 1 tests/cases/clone      # GC rooting
python3 tests/ref_examples.py                  # reference within budget
```

The finding's case: `tests/cases/clone/with_text.vo` is veamo's `with_text` in two lines, and veamo's test
bug (a record from a list changed through a copy) shown fixed.
