# vo test

`vo test` checks programs and runs every `test` and `prop` in them, reporting each as passed, failed, errored or timed out.

## Synopsis

```text
vo test [--json] [--filter TEXT] [--test ID] [--spec ID] [--diff FILE] [--timeout SEC] [--seed N]
        [--clock-ms N] [--max-memory MiB] [--mem-stats] [--trace FILE] [--trace-limit N]
        [--ca-file FILE] [--list | --coverage | --mutate [--max-mutants N] [--in FILE]] PATH...
```

`PATH` is a `.vo` file or a directory (every `*.vo` file under it, recursively, in sorted order). For a
file, the tests and properties of every file its program loads run (the file's own first, then its
imports'; never the standard library's or packages'), each once. A file with tests needs no `main`.
Each test runs with the grant of its own `uses` clause (see [Tests](../reference/tests.md) and
[Effects](../guide/effects.md)); `vo run` ignores tests.

### A tests/ folder

A program's tests stand next to the code they test, but tests that reach across the program (a service's
real server over HTTP, a database of the test's own) belong to no one module. They go in `tests/` beside
the entry file, for example `src/tests/accounts.vo` for `src/main.vo`. Every `.vo` file there is part
of the program for `vo test`, `vo check`, `vo effects` and the other commands that check it, in name
order after the entry's imports. Such a file imports as the entry file does (`import store;`, `import e2e.server;`), so it
reaches every module and package of the program. Its tests run after the program's own and are named
`tests/accounts.vo::NAME`; its functions and tests are checked and recorded in `vo.effects`
(`tests/accounts.vo:...`). W0705, which asks for a test to move next to its code, does not report them.
`vo run` and `vo build` leave the folder out. Folders under `tests/` are not read.

Helpers the test files share go in a module of the folder without tests, which the test files import as
`import tests.server;` (one in a folder under it, `import tests.support.mail;`). It is test code too, so its
own imports resolve as the entry file's do, and it is held to the test limits of W0702 and W0703. A
function in `tests/` may check its own steps with `expect`, `expect_eq` and `expect_ok`. A failure there names the check
and then the test's call (`called from the test at tests/a.vo:11:13`; `called_at` in JSON), and a test that
calls one counts as checking something (no W0602). The
program's own files cannot import it ([E0217](../errors/E0217.md)), so what both need belongs in a module
of the program.

The files are checked first, in test mode. If any has an error, the diagnostics and a summary are
printed, no test runs, and the status is 65. Otherwise the warnings are printed, then the tests run in
file order.

## Options

| Option | Meaning |
|---|---|
| `--json` | Report one JSON object per line (see [JSON output](json-output.md)). |
| `--filter TEXT` | Run only the tests and properties whose name contains `TEXT`. |
| `--test ID` | Run only the test with identifier `ID` (`FILE::NAME`, as `--list` shows it); repeatable. An unknown one is [T0011](../errors/T0011.md). |
| `--spec ID` | Run only the tests whose `@spec` names `ID` or an ID starting with `ID/`; repeatable. |
| `--diff FILE` | Run only the tests and properties that `vo impact` reports for the unified diff `FILE` (`-` is stdin). |
| `--list` | Check, then list the selected tests (identifier, kind, location, `@spec` IDs, effects, documentation comment) without running anything. |
| `--coverage` | After the tests, list the functions, branches, `match` cases and loop bodies of the program's own files that no selected test ran. |
| `--mutate` | After the tests (which must pass, [T0012](../errors/T0012.md)), change the code one small step at a time and list the changes no test notices. |
| `--max-mutants N` | With `--mutate`: try at most `N` changes (1 to 100000, default 500). |
| `--in FILE` | With `--mutate`: change only the code in `FILE`, one of the program's own files, written as `--list` writes it. The tests are still the whole program's; `--filter`, `--test` and `--spec` choose fewer. |
| `--timeout SEC` | The time limit of **each** test, in whole seconds (default 10, `0`: none), also of those with a [`@timeout`](../guide/properties.md#the-number-of-cases-and-the-time-limit). A property's limit covers all its cases. |
| `--seed N` | The seed of `random_int` in every test, and of the inputs a `prop` generates. Default 1. |
| `--clock-ms N` | `now_ms` returns `N`, `N+1`, ... in every test, one more on each reading. Default 0. |
| `--max-memory MiB` | The live-data limit of each test, 1 to 65536 MiB (default 512); more is [R0006](../errors/R0006.md). |
| `--mem-stats` | After each test, report its peak live size, total allocated and collections (a line on stdout, or a `memory` record after the `test` record with `--json`). |
| `--ca-file FILE` | Trust the certificate authorities in `FILE` (PEM) for HTTPS, in addition to the machine's trust store, for this run; repeatable. Read before the program starts: unreadable is [T0002](../errors/T0002.md), no certificate is [T0013](../errors/T0013.md). Nothing turns certificate verification off. |
| `--trace FILE` | Write a trace of every test's calls to `FILE` (a `test` record before each test, and before each case of a property). |
| `--trace-limit N` | With `--trace`: at most `N` records (1 to 100000000, default 100000); the rest are counted. |
| `--results FILE` | After the tests, `FILE` holds each one's result (a line with the program's fingerprint, then one per test: identifier and status), for [vo spec status](spec.md) `--results FILE` to read instead of running the tests again. An unwritable `FILE` is [T0009](../errors/T0009.md). |

Without `--seed` and `--clock-ms`, every test starts from seed 1 and clock 0, so a test run is
reproducible. `--record` is not available, because only `vo run` records.

## Output

Results go to stdout. What a test prints is kept with its report. It is shown under a test that did
not pass, dropped for a passing one, and put in the `output` field with `--json`. In text, one line per
test:

- `PASS name (Nms)`; for a property, `PASS name (100 cases, Nms)`.
- `FAIL name (Nms)`, then the failed check's place and message: for a comparison in `expect`, each
  operand and its value; for `expect_eq`, `expected:`, `actual:` and, for larger values, the first
  difference (`first difference at [412].name: ...`). A property adds `counterexample: x = ...` lines
  (the input shrunk to a small one that fails the same way) and `shrunk in N steps`.
- `ERROR name (Nms)` for a runtime error, with the error and the call stack with values.
- `TIMEOUT name (Nms)` when the test ran past its time limit ([R0009](../errors/R0009.md)).
- A test with `@spec` IDs shows them after a failing line: `[clamp]`. Before the summary, each ID gets
  a line: `spec clamp: 2 tests, 1 not passing` (or `all passing`).
- The last line counts the results: `2 passed, 1 failed`, plus `N errored` and `N timed out` when there are any.

With `--json`, each test is a `test` record (`id`, `name`, `status`, `file`, `start`, `uses`, `ms`, `spec`,
the property's `prop`, `cases`, `discarded`, `shrinks`, `counterexample`, `output` when it printed, and
`cause` and `failure` unless it passed), each
`@spec` ID a `spec_result` record, and the last record a `summary` with `passed`, `failed`, `errored` and
`timed_out`:

```json
{"v":1,"kind":"test","id":"main.vo::clamps high values","name":"clamps high values","status":"fail","file":"main.vo","start":{"line":17,"col":1},"uses":"","ms":0,"spec":["clamp"],"cause":"check_failed","failure":{"file":"main.vo","start":{"line":18,"col":5},"end":{"line":18,"col":36},"message":"`expect_eq` failed: the values differ.","expected":"10","actual":"0"}}
{"v":1,"kind":"spec_result","id":"clamp","tests":1,"passed":0}
{"v":1,"kind":"summary","command":"test","errors":0,"warnings":0,"truncated":0,"files":1,"passed":0,"failed":1,"errored":0,"timed_out":0,"selected":1}
```

`ms` is the only field that varies from run to run. Values in `expected` and `actual` are written in vo
syntax (`"abc"`, `[1, 2]`, `ok(1)`).

## Exit statuses

| Status | When |
|---|---|
| 0 | Every test that ran passed (also when `--filter` matched none). |
| 1 | A test failed, errored or timed out. |
| 64 | Usage error ([T0001](../errors/T0001.md)). |
| 65 | A file has check errors; no test ran. |
| 66 | A path cannot be read ([T0002](../errors/T0002.md)). |
| 74 | The trace cannot be written ([T0009](../errors/T0009.md)). |

A runtime error or a timeout in a test is that test's result, not the command's status, and the other
tests still run.

## Example

`clamp` has a bug in its second branch. The two tests prove requirement `clamp`; the property checks
100 generated inputs:

```vo-test
fn clamp(x: int, lo: int, hi: int) -> int {
    if x < lo {
        return lo;
    }
    if x > hi {
        return lo;
    }
    return x;
}

@spec("clamp")
test "clamps low values" {
    expect_eq(clamp(-5, 0, 10), 0);
}

@spec("clamp")
test "clamps high values" {
    expect_eq(clamp(50, 0, 10), 10);
}

prop "stays in range" (x: int) {
    let c = clamp(x, 0, 10);
    expect(c >= 0 and c <= 10);
}
```

```output
PASS clamps low values (0ms)
FAIL clamps high values (0ms) [clamp]
  main.vo:18:5: `expect_eq` failed: the values differ.
    expected: 10
    actual:   0
PASS stays in range (100 cases, 0ms)
spec clamp: 2 tests, 1 not passing
2 passed, 1 failed
```

With the bug fixed, the whole run passes; `--filter` picks tests by name, `--seed` changes the inputs a
property tries, and `vo query specs` lists which tests prove which requirement without running them:

```vo
fn clamp(x: int, lo: int, hi: int) -> int {
    if x < lo {
        return lo;
    }
    if x > hi {
        return hi;
    }
    return x;
}

@spec("clamp")
test "clamps low values" {
    expect_eq(clamp(-5, 0, 10), 0);
}

@spec("clamp")
test "clamps high values" {
    expect_eq(clamp(50, 0, 10), 10);
}

prop "stays in range" (x: int) {
    let c = clamp(x, 0, 10);
    expect(c >= 0 and c <= 10);
}
```

```console
$ vo test main.vo
PASS clamps low values (0ms)
PASS clamps high values (0ms)
PASS stays in range (100 cases, 0ms)
spec clamp: 2 tests, all passing
3 passed, 0 failed
$ vo test --filter high main.vo
PASS clamps high values (0ms)
spec clamp: 1 test, all passing
1 passed, 0 failed
$ vo test --seed 42 --filter range main.vo
PASS stays in range (100 cases, 0ms)
1 passed, 0 failed
$ vo query specs main.vo
clamp  main.vo:12:1 test "clamps low values"
clamp  main.vo:17:1 test "clamps high values"
1 requirement ID
```

A test that hits a runtime error is reported as `ERROR` with the call stack and its values, and the
remaining tests still run:

```vo-test
fn first(xs: list[int]) -> int {
    return xs[0];
}

test "first of empty" {
    expect_eq(first(new list[int]), 0);
}
```

```output
ERROR first of empty (0ms)
  main.vo:2:12: runtime error[R0003]: Index 0 is out of bounds for length 0.
    at first (main.vo:2:12)
        xs: list[int] = []
    at test "first of empty" (main.vo:6:15)
0 passed, 0 failed, 1 errored
```

The error is [R0003](../errors/R0003.md). Writing tests, properties and `@spec` is covered in the
language guide's [Tests](../guide/tests.md) and [Properties](../guide/properties.md).
