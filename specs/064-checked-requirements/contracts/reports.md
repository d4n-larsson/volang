# Contract: commands and reports (spec 064)

Schema version stays `"v":1`: one record kind and some fields are added, none removed or renamed.

## `vo spec status`

```text
vo spec status [--json] [--timeout SEC] [--seed N] [--clock-ms N] [--max-memory MiB] [--ca-file FILE]
               [--record DIR [--redact NAME] | --replay DIR] ENTRY [ID]
```

Checks the program (with budgets), runs the tests and properties that name a shown requirement under
the rules of `vo test`, and prints one block per requirement in the order of `vo.spec`. With `ID`:
that requirement and its descendants.

| Exit | When |
|---|---|
| 0 | every shown requirement is proven (also when none is shown) |
| as `vo test` with a failing test | at least one is not |
| 65 | the program does not check: its diagnostics, nothing runs |
| as a missing input file | no `vo.spec` (T0015), or `ID` is not defined (T0011 with the closest IDs) |

Text (state padded to 8, then the ID and the sentence; detail lines indented by 4):

```text
open     FR-001 A note is saved and gets a new id.
    hole main.vo:3:12 in save: append the note, return its id (result[int])
proven   FR-002 Notes are listed newest first.
unproven FR-003 A note can be deleted.
failing  FR-004 An empty list prints nothing.
    FAIL main.vo::empty list
4 requirements: 1 open, 1 failing, 1 unproven, 1 proven; 0 holes name no requirement
```

Detail lines: every hole of an open requirement; every test that did not pass (`FAIL`, `ERROR`,
`TIMEOUT` and its identifier, ready for `vo test --test`). Passing tests and functions appear in JSON
only.

JSON, one record per requirement, then the summary:

```json
{"v":1,"kind":"requirement","id":"FR-001","sentence":"A note is saved and gets a new id.","state":"open","file":"vo.spec","start":{"line":2,"col":1},"holes":[{"file":"main.vo","start":{"line":3,"col":12},"function":"save","description":"append the note, return its id","expected":"result[int]"}],"tests":[{"id":"main.vo::saves","kind":"test","status":"error"}],"functions":[{"name":"save","file":"main.vo","start":{"line":2,"col":1}}],"budget":"uses file.read(\"data/\"), file.write(\"data/\")","effects":"uses file.read(\"data/\"), file.write(\"data/\")"}
{"v":1,"kind":"summary","command":"spec","files":2,"requirements":4,"open":1,"failing":1,"unproven":1,"proven":1,"unnamed_holes":0}
```

- `state`: `open`, `failing`, `unproven`, `proven`.
- `holes`, `tests`, `functions`: always present, possibly `[]`. A test's `status` is `vo test`'s
  (`pass`, `fail`, `error`, `timeout`).
- `budget`: absent when the requirement has none; else `pure` or `uses ...`.
- `effects`: `pure` or `uses ...`, the union over `functions`; absent when there are none.
- `parent`: the parent's ID, when it has one.

Positions are written as every other record writes them.

## `vo query specs ENTRY`

Static, runs nothing. Text, one line per link:

```text
FR-001  vo.spec:2:1 requirement "A note is saved and gets a new id."
FR-001  main.vo:2:1 fn save
FR-001  main.vo:3:12 hole "append the note, return its id"
FR-001  main.vo:9:1 test "saves"
```

JSON: the `spec` record keeps `id` and `tests` and gains `sentence` (with a `vo.spec`), `functions`
(`name`, `file`, `start`) and `holes` (`file`, `start`, `description`), each present when not empty.

## `vo impact ENTRY --diff FILE` (programs with a `vo.spec`)

A new role, after the others:

```text
requirement FR-001 via save (vo.spec:2)
```

```json
{"v":1,"kind":"impact","name":"FR-001","role":"requirement","file":"vo.spec","start":{"line":2,"col":1},"via":"save"}
```

- Listed: each defined ID named by a changed, added or affected function or by a listed test (`via`
  the first of them), and each requirement whose entry or budget line the diff changes (no `via`;
  the functions and tests that name it are listed as `affected` and as tests, `via` the ID).
- `vo.spec` is then not reported as an ignored file.
- The summary gains `, N requirements` (text) and `"requirements":N` (JSON) when N is not 0.

## `vo check`, diagnostics

W0601 and R0011 records gain `"spec":"ID"` for a hole with an ID. New codes: [codes.md](codes.md).

## MCP

A tool `spec` (read-only kind as `test`): `entry` (required), `id` (optional); the run options of the
`test` tool.
