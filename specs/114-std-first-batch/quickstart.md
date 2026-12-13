# Quickstart: validating the first batch

**Prerequisites:** a built toolchain (`make`). The commands run from the repository root.

## Per story, while working

```sh
make quick AREA=text          # stories 1 and 2
make quick AREA=http,web      # story 3
make quick AREA=path          # story 4
make quick AREA=fs            # story 5
make quick AREA=workers       # story 6
make quick AREA=time,collections   # story 7 (lists cases run under collections)
```

Each story's golden case must fail before its change, with E0201 for the new names:

```sh
tests/run.sh tests/cases/library/html_text     # then text_columns, http_helpers, paths, retry,
                                               # intervals_lists_durations; fs: tests/cases/fs_steps/operations
```

## Scenarios that prove the stories

| Story | Command | Expected |
|---|---|---|
| 1 | `vo doc std.text.html_escape` | with runnable examples |
| 1, 2, 3, 7 | `python3 tests/std_batch.py` | entities equal Python's `html.unescape` over the HTML 4 names; `is_letter` agrees with `unicodedata` on code points assigned in both; 10,000 round trips each for escape/unescape, form encoding, durations and paths: 0 failures |
| 2 | case `text_columns` | `truncate("日本語テキスト", 7, "…")` is `"日本語…"`; a flag or ZWJ emoji is never split |
| 3 | case `http_helpers` | `resolve_url("https://a.example/x/y", "../z?q")` is `"https://a.example/z?q"`; `http.get("https://u@a.example/")` is the credentials error |
| 5 | step case `fs_steps/operations` (and `operations_replay`) | `write_atomic` replaces a file and keeps its mode; `delete_tree` of a missing path is ok; `real_path(".")` is the case's directory; a link out of the scope is an err |
| 6 | case `retry` (vo test) | with the seed fixed: the waits are the same every run, the attempts stop at the first `ok`, at `attempts`, or at the budget |
| 7 | case `intervals_lists_durations` (vo test) | the `prop` rules hold: merging is idempotent, subtracting what was merged leaves nothing, durations round-trip |

## Before the change is done

```sh
python3 tests/ref_examples.py   # within 15,200 tokens
make test                       # once per story change
```

The CHANGELOG has a line per story. Changed behaviour is listed with what to write instead:
- `align_*` now count columns;
- `Url.user`;
- `set_mode` accepts directories.
