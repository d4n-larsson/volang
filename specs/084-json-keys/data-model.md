# Data model: spec 084

No new runtime values. Two derived notions:

- **JSON key of a field**: the `@json` annotation's text if the field has one, else the field's name.
  Unique within a record (E0329). Used for records in JSON objects; see the table in
  [contracts/json-keys.md](contracts/json-keys.md) for where field names are used instead.
- **`__from_json` mode bit 32 (lenient)**: a key that matches no field is skipped instead of being an
  `unknown_field` problem. Combines with no other bit in std (only `from_json_lenient` sets it).
