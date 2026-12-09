# Quickstart: validating spec 086

Prerequisite: `make`. Never against the real home: every run below sets `HOME` to a scratch directory.

## Golden and step cases (written first, failing first)

| Case | Shows |
|---|---|
| `tests/cases/effects/anchored_bad` | E0506 rows of [contracts/anchored-scopes.md](contracts/anchored-scopes.md), the `~/` fix |
| `tests/cases/effects/anchored_cover` | coverage: `config:veamo/` covers `config:veamo/x/`; `./` does not cover `config:x/`; `home:.config/` does not cover `config:x/` (E0503) |
| `tests/cases/effects/anchored_record` | the `vo.effects` line shows `"config:veamo/"`; changing it is E0504 |
| `tests/cases/effects/anchored_test` | `vo test`: a test writes and reads `config_path("veamo/s.json")`, a second test sees it absent; `home_path("../x")` and `home_path("/x")` errs |

## Script `tests/anchored_scopes.py`

Groups: `use` (write/read from two start directories with `HOME` and with `XDG_CONFIG_HOME`), `escape`
(the confinement attacks of `tests/scope_paths.py` against an anchored scope: `..`, absolute paths,
links, a link swapped after the check), `unset` (`HOME` unset, empty, relative: the err), `replay`
(record with one `HOME`, replay with another), `tests` (a `vo test` run leaves the fake `HOME` and
`/tmp/vo-test-*` as they were).

```sh
python3 tests/anchored_scopes.py --quick
make quick AREA=effects
python3 tests/ref_examples.py
```

## End to end (veamo's shape)

```sh
export HOME=$(mktemp -d)
cat > s.vo <<'VO'
import std.fs;
effects Storage = file.read("config:veamo/"), file.write("config:veamo/");
fn save(text: str) -> result[void] uses Storage {
    let dir = try fs.config_path("veamo");
    try fs.make_dir(dir);
    return write_file(try fs.config_path("veamo/session.json"), text);
}
fn main() -> result[void] uses console, Storage {
    try save("{}");
    print(try read_file(try fs.config_path("veamo/session.json")));
    return ok();
}
VO
vo run s.vo                    # {}
ls $HOME/.config/veamo         # session.json
```
