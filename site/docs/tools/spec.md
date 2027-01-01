# vo spec

`vo spec status` says whether each requirement of a program is open, failing, unproven or proven. It works this out from the program's holes and from the tests that name each requirement.

## Synopsis

```text
vo spec status [--json] [--timeout SEC] [--seed N] [--clock-ms N] [--max-memory MiB] [--ca-file FILE]
               [--record DIR [--redact NAME] | --replay DIR | --results FILE] ENTRY [ID]
```

`ENTRY` is the program's entry file. Its requirements are the lines of `vo.spec`, beside the entry file
or in a directory above (see the guide's [Requirements](../guide/requirements.md) chapter). The command
checks the program, budgets included, then runs the tests and properties that name a shown requirement,
each once and under the rules of [vo test](test.md), with the same fixed clock and seed, grants and
recordings. With `ID`, only that requirement and the ones under it (`ID/...`) are shown and only their
tests run.

With `--results FILE`, it runs no tests and takes each test's result from `FILE`, which
`vo test --results FILE ENTRY` wrote (a first line with the program's fingerprint, then a line per test
that ran with its identifier and its status). A build that runs `vo test` and then wants the requirements'
states then needs to run the tests only once. The file must be for the program as it is, though `vo.spec`
may change. The error is [T0017](../errors/T0017.md) when a file of the program changed since, when a shown
requirement's test has no line, or when the file cannot be read. Run both from the same directory with the same
entry path, which the fingerprint and the identifiers include.

A requirement's state is the first of these that holds:

| State | When |
|---|---|
| `open` | a hole `todo("ID", ...)` names it |
| `failing` | a test or property that names it failed, stopped with an error or timed out |
| `unproven` | no test or property names it |
| `proven` | every test and property that names it passed |

A requirement with children (`notes` with `notes/save`) that no hole or test names directly takes the least
advanced state of its children, in the order above; one that is named directly takes the least advanced
of its own state and theirs. So `notes` can be `unproven` although its own test passes: a line under it, `held back by notes/save`,
names the requirement that the state comes from.

## Options

| Option | Meaning |
|---|---|
| `--json` | One `requirement` record per requirement, then a `summary` record (see [JSON output](json-output.md)). |
| `--timeout`, `--seed`, `--clock-ms`, `--max-memory`, `--ca-file`, `--record`, `--redact`, `--replay` | As for [vo test](test.md). |
| `--results FILE` | Take the tests' results from `FILE`, written by `vo test --results FILE`, instead of running them. |

The options of `vo test` that select or report tests (`--filter`, `--test`, `--spec`, `--diff`, `--list`,
`--coverage`, `--mutate`) do not work with `spec` ([T0001](../errors/T0001.md)).

## Output

On stdout, in the order of `vo.spec`, each requirement's state, ID and sentence. Under an open requirement,
each of its holes with its place, the function around it, its description and the type it needs. Under one whose state comes
from a requirement below it, `held back by` and the first of those, with `and N more` when there are several. Under
any requirement, each test that did not pass, as `FAIL`, `ERROR` or `TIMEOUT` and its identifier.
The last line counts the requirements in each state and the holes that name no requirement. What the
tests print is not shown, and warnings are not printed.

With `--json`, a `requirement` record carries `id`, `sentence`, `state`, `file` and `start` (its line
of `vo.spec`), `parent` when it has one, `holes`, `tests` (each with its `status`) and `functions`,
`budget` when it has one and `effects`, what its functions use, when it has functions.

A program that does not check prints its diagnostics, as `vo check` does, and runs nothing. That
includes a function outside its requirement's budget ([E0514](../errors/E0514.md)).

## Exit statuses

| Status | When |
|---|---|
| 0 | Every requirement shown is proven (also when none is shown). |
| 1 | At least one is not. |
| 64 | Usage error ([T0001](../errors/T0001.md)). |
| 65 | The program has check errors; nothing ran. Or the results of `--results` do not fit it ([T0017](../errors/T0017.md)). |
| 66 | The file cannot be read ([T0002](../errors/T0002.md)), the program has no `vo.spec` ([T0015](../errors/T0015.md)), or `ID` is not defined in it ([T0011](../errors/T0011.md), with the closest IDs). |

## Example

```vo
# file: main.vo
@spec("notes/save")
fn save(ids: list[int], text: str) -> result[int] {
    return todo("notes/save", "append the note, return its id");
}

@spec("notes/list")
fn newest_first(ids: list[int]) -> list[int] {
    let sorted = slice(ids, 0, len(ids));
    sort_by(sorted, fn(id) => 0 - id);
    return sorted;
}

@spec("notes/list")
test "newest first" {
    expect_eq(newest_first([1, 3, 2]), [3, 2, 1]);
}
```

```vo
# file: vo.spec
notes A visitor keeps notes.
notes/save A note is saved and gets a new id.
notes/list Notes are listed newest first.
    pure
```

```console
$ vo spec status main.vo
open     notes A visitor keeps notes.
    held back by notes/save
open     notes/save A note is saved and gets a new id.
    hole main.vo:4:12 in save: append the note, return its id (result[int])
proven   notes/list Notes are listed newest first.
3 requirements: 2 open, 0 failing, 0 unproven, 1 proven; 0 holes name no requirement
```

```json
{"v":1,"kind":"requirement","id":"notes","sentence":"A visitor keeps notes.","state":"open","file":"vo.spec","start":{"line":2,"col":1},"held_back_by":["notes/save"],"holes":[],"tests":[],"functions":[]}
{"v":1,"kind":"requirement","id":"notes/save","sentence":"A note is saved and gets a new id.","state":"open","file":"vo.spec","start":{"line":3,"col":1},"parent":"notes","holes":[{"file":"main.vo","start":{"line":4,"col":12},"function":"save","description":"append the note, return its id","expected":"result[int]"}],"tests":[],"functions":[{"name":"save","file":"main.vo","start":{"line":3,"col":1}}],"effects":"pure"}
{"v":1,"kind":"requirement","id":"notes/list","sentence":"Notes are listed newest first.","state":"proven","file":"vo.spec","start":{"line":4,"col":1},"parent":"notes","holes":[],"tests":[{"id":"main.vo::newest first","kind":"test","status":"pass"}],"functions":[{"name":"newest_first","file":"main.vo","start":{"line":8,"col":1}}],"budget":"pure","effects":"pure"}
{"v":1,"kind":"summary","command":"spec","errors":0,"warnings":1,"truncated":0,"files":1,"requirements":3,"open":2,"failing":0,"unproven":0,"proven":1,"unnamed_holes":0}
```
