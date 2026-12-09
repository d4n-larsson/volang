# Contract: JSON keys, the lenient read, absent Option keys (spec 084)

Extends spec 029's `contracts/json.md` (which this change updates in place).

## std.json

```text
# from_json, except that a key T does not declare is skipped, at every depth: for reading another service's answer.
#     from_json_lenient(json.Json.object(...)) ...   (example settled in the implementation)
export fn from_json_lenient[T: json](j: Json) -> result[T]
```

## Field annotation

| Annotation | Allowed on | Notes |
|---|---|---|
| `@json("key")` | any field | one non-empty string literal or constant; the key the field is read from and written to in JSON objects |

```text
record Message {
    id: str;
    @json("createdDateTime")
    created: str;
    @json("imdisplayname")
    sender: option.Option[str];
}
```

| Read or write | Key used for a record field |
|---|---|
| `to_json`, `json_reply`, std.web's answers | JSON key |
| `from_json`, `from_json_lenient` | JSON key |
| std.web request: the `body` field's value | JSON key |
| std.web request: top-level fields (path, query, form, `@header`) | field name (unchanged) |
| `load_settings`, `from_row`, `row_as`: top-level fields | field name (unchanged) |
| any record nested below those | JSON key |

JSON key = the `@json` text if given, else the field's name.

## Absent keys

| Field | Key absent |
|---|---|
| has `@default(v)` | `v` (unchanged) |
| `option.Option[T]` | `none` (new; was `missing`) |
| otherwise | `missing` (unchanged) |

## Problems

Paths name JSON keys: `createdDateTime: expected string, got integer`, `createdDateTime: missing`.
No new problem codes.

## E0329 (new cases)

| Source | Message |
|---|---|
| `@json()`, `@json(1)`, `@json("a", "b")` | `` `@json` takes the JSON key as a string literal or constant. `` |
| `@json("")` | `` `@json` needs a key that is not empty. `` |
| `@json("b")` where another field's JSON key is `b` | `` Field `$1` already uses the JSON key "b". `` |
| `@jsn("x")` | the unknown-annotation message, now listing `@json`; fix: `json` |

**Spec 094**: in `from_json_lenient`, `null` for a field with `@default(v)` gives `v`, as an absent key
does; `from_json` and std.web inputs still refuse it.
