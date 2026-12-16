# Contract: catalog codes (bug sweep 2026-12-03)

Codes added by fixes of [docs/reports/bug-sweep-2026-12-03.md](../../../docs/reports/bug-sweep-2026-12-03.md). Each has an
entry in `docs/errors.md` with a broken and a fixed example, and at least one golden case.

| Code | Name | Exit | Fixable | Trigger |
|---|---|---|---|---|
| R0017 | `exit_in_test` | 70 | — | `exit(N)` (N from 0 to 63) reached while `vo test` runs a test or a property, outside a worker: the test is an error and the run goes on (finding 18). |
