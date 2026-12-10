# Contract: catalog codes (spec 096)

Each new code gets an entry in `docs/errors.md` with a broken and a fixed example, and at least one
golden case. No existing code changes meaning (T0009 now also covers a file `vo init` cannot write).

| Code | Name | Exit | Fixable | Trigger |
|---|---|---|---|---|
| T0016 | `init_would_overwrite` | 65 | no | `vo init` where a file it would write already exists (a link counts, even a broken one): every such path named, nothing written. |
