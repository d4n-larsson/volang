# Quickstart: validating spec 090

```sh
tests/run.sh tests/cases/match_groups        # variant, result, str, int groups; E0401/E0402/E0416; fmt
python3 tests/grammars.py                     # tree-sitter parses grouped arms (after `make grammars`)
make quick AREA=match                         # check, run, fmt, query, edit, doc, lsp
python3 tests/fmt_corpus.py                   # fmt idempotent over everything
python3 tests/ref_examples.py                 # reference within budget
```

`tests/cases/match_groups/key_handler.vo`: veamo's `on_key` shape with its 8 ignored keys in one arm,
checked without W0703 (SC-001); `tests/cases/match_groups/shapes.vo`: the 12 groups found, one per
shape (SC-002).
