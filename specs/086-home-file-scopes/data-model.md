# Data model: spec 086

- **Anchor**: `home` or `config`. Base directory resolved once per process (recorded, replayed);
  under `vo test`, once per test.
- **Anchored scope**: stored as text `ANCHOR:REST/` (REST normalized, non-empty for `home`). Covers
  only scopes and paths under the same anchor's base.
- **Test home**: `$TMPDIR|/tmp` + `/vo-test-PID-N`; states: unset → set at test start → made on first
  use → removed at test end.

See [contracts/anchored-scopes.md](contracts/anchored-scopes.md).
