# Quickstart: validating spec 084

Prerequisite: `make` (builds `build/vo`).

## Golden cases (written first, failing before the change)

| Case | Shows |
|---|---|
| `tests/cases/json_derive/keys` | `@json` round-trip through `to_json`/`from_json`; a std.web body bound and answered under the keys; problem paths naming the key; the field's own name refused as unknown; a nested record; a row (`from_row`) and settings still bound by field name |
| `tests/cases/json_derive/lenient` | extra keys at the top, in a nested record and in list elements: `from_json_lenient` reads them, `from_json` lists each as `unknown field`; a missing field and a wrong type still fail the lenient read |
| `tests/cases/json_derive/absent_option` | `{"a":1}`, `{"a":1,"b":null}`, `{"a":1,"b":2}` give `none`, `none`, `some(2)`; `none` written as `null` |
| `tests/cases/annotations/json_bad` | each E0329 row of [contracts/json-keys.md](contracts/json-keys.md), and `@jsn` with its fix |

```sh
tests/run.sh json_derive annotations     # the new and existing cases
make quick                               # between edits
make test                                # once, at the end (see test tiers)
python3 tests/ref_examples.py            # the reference stays within 15,200 tokens
```

## End to end: the veamo shape

In a scratch directory, a program reading a Teams-like answer:

```sh
cat > m.vo <<'VO'
import std.json;
import std.option;
record Message {
    id: str;
    @json("createdDateTime")
    created: str;
    @json("imdisplayname")
    sender: option.Option[str];
}
record Page {
    messages: list[Message];
}
fn main() uses console {
    match json.parse_json("{\"messages\":[{\"id\":\"1\",\"createdDateTime\":\"2026-12-09\",\"type\":\"Message\",\"version\":3}],\"_metadata\":{}}") {
        case ok(j) {
            let p: result[Page] = json.from_json_lenient(j);
            match p {
                case ok(page) { print(page.messages[0].created); }
                case err(e) { print(e); }
            }
        }
        case err(e) { print(e); }
    }
}
VO
vo run m.vo     # 2026-12-09  (with from_json: _metadata, messages[0].type, messages[0].version: unknown field)
```

Expected: the lenient read prints the date; `sender` is `none` although `imdisplayname` is absent.
