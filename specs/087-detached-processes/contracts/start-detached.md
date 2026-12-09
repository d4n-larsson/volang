# Contract: detached starts (spec 087)

## std.process

```text
# Starts program with arguments (no shell) and vars ("NAME=value", as run_with's) in the start directory, and returns as soon as it runs: it is not waited for and outlives this call and the vo program, in a session of its own with standard input, output and error on /dev/null; its exit status is never seen. err as run's when it cannot start. Under vo test nothing starts: ok, and started() lists it.
export fn start_detached(program: str, arguments: list[str], vars: list[str]) -> result[void] uses process

# "NAME=value" for each of names that is set in this program's environment, in order (unset ones left out): the variables to pass on to run_with or start_detached.
export fn inherited(names: list[str]) -> list[str] uses env

# Under vo test: [program, arguments...] of each start_detached the running test asked for, in order; outside tests [].
export fn started() -> list[list[str]]
```

| Case | Result |
|---|---|
| granted, found, executable | `ok()`; the program runs on its own |
| not granted | R0010, as `run` |
| not found / not executable | `err` as `run` gives it |
| NUL in program, argument or variable; a variable without `=` | R0007, as `run` |
| under `vo test`, granted | `ok()`; nothing starts; `started()` has it |
| in a replay | the recorded result; nothing starts |

## Recording event

| kind | name | fields | result |
|---|---|---|---|
| `detach` | the program as given | arguments (as `run`'s) | `ok`, or the err |
