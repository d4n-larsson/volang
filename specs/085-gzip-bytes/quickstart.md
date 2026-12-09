# Quickstart: validating spec 085

Prerequisite: `make`.

```sh
tests/run.sh tests/cases/bytes/gzip        # golden: corpus, damage, limits, the veamo chain
python3 tests/gzip_check.py --quick         # corpus, fuzz (1,000), bomb, speed
python3 tests/gzip_check.py                 # fuzz 10,000 (SC-002)
python3 tests/ref_examples.py               # reference within 15,200 tokens
make quick AREA=bytes                       # between edits; make test once at the end
```

End to end (the veamo shape), in the scratchpad:

```sh
printf '{"type":"Message","content":"hi"}' | gzip | base64 -w0     # paste as T below
cat > g.vo <<'VO'
import std.bytes;
import std.json;
fn main() -> result[void] uses console {
    let raw = try bytes.from_base64("T");
    let text = try bytes.to_text(try bytes.from_gzip(raw, 1048576));
    print(try json.write_json(try json.parse_json(text)));
    return ok();
}
VO
vo run g.vo      # {"type":"Message","content":"hi"}
```
