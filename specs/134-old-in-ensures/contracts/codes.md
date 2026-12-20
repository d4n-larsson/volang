# Codes: `old(e)` in `ensures`

| Code | Name | Exit | Fixable | Notes |
|---|---|---|---|---|
| E0606 | `old_of_ret` | 65 | no | `old(...)` reads `ret`, which has no value at entry |
| E0607 | `old_misplaced` | 65 | no | `old(...)` inside another `old(...)` or inside an anonymous function |
| E0608 | `old_outside_ensures` | 65 | no | a call `old(...)` outside `ensures`, with nothing named `old` |
