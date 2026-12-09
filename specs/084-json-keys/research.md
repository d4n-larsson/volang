# Research: JSON keys that are not field names, and fields a client does not read

All in `src/json_derive.c` and `src/check_annot.c` as of 0.18.0 (`1a6fbee5`).

## R1. Where a record's key is written and read

- Written in two places, both by `member_name(t, i)`: `to_j` (Json values: `to_json`) and `jt_value`
  (JSON text: `json_reply` and std.web's answers through `__json_text`).
- Read in `from_record` by `member_index(fields, key)`; a field not seen gets `@default` or `missing`,
  with the path pushed from the field's name.
- `web_record` (std.web's request, mode bit 4) binds the top-level input record by field name from
  path, query, form and headers, and the `body` field through `from_j` at depth 1, which goes through
  `from_record` for a record body.

**Decision**: one helper, `json_key(field)`: the `@json` text, else the field's name. `to_j`, `jt_value`
and `from_record` use it for records (not for variant cases, not for maps). The missing-field path uses
it too, so every problem path names the JSON key.

## R2. Reads that are not a JSON object from a sender

Three callers feed `from_record` a top-level object built from something that is not JSON a sender wrote:
- std.web's request form (mode bit 4): `web_record` binds by field name; a form's fields are listed by
  `__json_fields` (field names) and placed under them;
- `load_settings` (mode bit 1): keys from a settings file *and* from `PREFIX_FIELD` environment
  variables, merged into one object; the variable names come from `__json_fields`;
- `from_row` / `row_as` (mode bit 8): column names.

**Decision**: at depth 0 with mode bit 1 or 8, `from_record` matches field names, not JSON keys;
`__json_fields` keeps returning field names; `web_record` is unchanged. Below the top level (a request
body, a nested record in a JSON column or settings value) the JSON key applies.

**Rationale**: a record used both as an API answer (camelCase) and as a table row (snake_case columns)
is the common case the annotation must not break. Environment variable names from camelCase keys
(`APP_CREATEDDATETIME`) would be worse than from the field name. Settings files are the program's own,
written to its field names.

**Alternatives**: JSON keys everywhere (breaks rows and form binding, needs `__json_fields` to return
two lists); a second annotation for rows (YAGNI).

## R3. The lenient read

**Decision**: `export fn from_json_lenient[T: json](j: Json) -> result[T]` in std.json, calling
`__from_json(j, 32)`. Mode bit 32: `from_record` skips a key it does not match (the key's value is not
read). Applies at every depth, because the bit is global for the call. Strict otherwise: missing fields,
types, limits, unknown variant cases are problems as with `from_json`.

**Rationale**: per call, not per record (spec Assumptions): vo has no record-level annotations, and the
same record type can be a server's strict input elsewhere. `from_json_lenient` sorts beside `from_json`
in std.json's docs and says what differs.

**Alternatives**: a `@lenient` record annotation (needs record annotations in the parser and checker);
a `from_json(j, lenient: bool)` parameter (changes every existing call, and a bare `true` reads badly);
`read_json` (name says nothing about the difference).

## R4. An absent key for an `Option` field

**Decision**: in `from_record`'s "fields not given" loop, an `Option` field without `@default` is
`none` (`pg_new_variant(1, 0)`, as `from_j` makes for `null`). In every mode, including rows (a row
always has every column, so nothing changes there). `web_record`'s top-level fields are not JSON and
are unchanged.

`@default` on an `Option` field stays E0329 (a variant with values); the E0329 text that says "make it
a list of at most one item to make it optional" now points to `option.Option[T]` instead, since that
reads as what it means.

## R5. Check-time rules for `@json` (E0329)

- one argument, a string literal or constant (spec 031), non-empty;
- allowed on any field type (it names a key, not a value);
- its key equal to another field's JSON key (another `@json`, or a field's own name) is E0329 on the
  later annotation, naming the other field. Two plain fields cannot clash (E0119-style duplicate field
  names are already refused).
- `@json` on a `@header` field: allowed and meaningless at std.web's top level; not worth a rule.

The unknown-annotation message lists `@json` among the others; the nearest-name fix covers `@jsn` etc.

## R6. Reference budget

`tests/ref_examples.py`: ~15,199 tokens of 15,200. The additions (`@json("key")` in the record
paragraph, `from_json_lenient` and "an absent `Option` field is `none`" in the std.json row) are about
25 words, ~33 tokens. The same change has to cut at least that much elsewhere in the reference; the
E0329 catalog entry and the contract carry the detail.
