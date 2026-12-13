# Quickstart: validating spec 117

```sh
make quick AREA=time,crypto,bytes,math,json,web_security,text
tests/run.sh tests/cases/library/dates_text tests/cases/library/small_helpers tests/cases/library/webhooks tests/cases/library/csv_fill
python3 tests/std_batch.py --group dates,helpers,csv
tests/run.sh --stress 1 tests/cases/library/small_helpers
python3 tests/ref_examples.py
make test
```

**Expected:**
- `http_date(784111777000)` is `Sun, 06 Nov 1994 08:49:37 GMT`;
- all three HTTP date forms parse to the same instant;
- `floor_mod(-1, 7)` is 6;
- `parse_csv(write_csv(rows, ";"), ";") == ok(rows)`;
- vorelay's signature values round-trip;
- the script groups: 0 failures;
- the reference: at most 15,200 tokens.
