# Data model: spec 087

- **Detached start**: program, arguments, variables → `ok` or an err; then no further relation to vo.
- **Test starts**: per test, the list of `[program, args...]` asked for; empty at each test's start.

See [contracts/start-detached.md](contracts/start-detached.md).
