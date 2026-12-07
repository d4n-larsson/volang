# Results: Option is JSON's nullable value

- `tests/cases/json_derive/option_null`: records, a list of options and a nested option written; null, a
  value and a wrong type read; a std.web POST body bound and answered (`"last_status":null`).
- No other golden case, example or package in the repository used the old form (searched for
  `{"some":` and `"none"` in expected outputs).
- Reference: +0 words (the `std.sqlite` row's NULL note folded into the `std.json` row's).
