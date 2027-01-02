# vo version

`vo version` prints the toolchain's version and the version of its JSON output schema.

## Synopsis

```text
vo version [--json]
```

The version is a semantic version (`0.51.0-dev`). The schema version is the `"v"` of every JSON record the
toolchain prints. It is 1, and within version 1, fields and record kinds are only ever added, never removed
or renamed (see [JSON output](json-output.md#versions)).

`vo --version` prints the same. `vo --help` lists the commands, and `vo COMMAND --help` shows one.

## Options

| Option | Meaning |
|---|---|
| `--json` | Print one `version` record. |

## Output

Text: `vo VERSION schema N`, then `tzdata RELEASE`, the release of the time zone database built into
this `vo` ([time zones](../guide/standard-library.md#time-zones)). JSON:
`{"v":1,"kind":"version","version":"0.51.0-dev","schema":1,"tzdata":"2026f"}`.

## Exit statuses

| Status | When |
|---|---|
| 0 | Printed. |
| 64 | Usage error, such as an unknown option ([T0001](../errors/T0001.md)). |

## Example

```vo
fn main() uses console {
    print("hello");
}
```

```console
$ vo version
vo 0.51.0-dev schema 1
tzdata 2026f
$ vo version --json
{"v":1,"kind":"version","version":"0.51.0-dev","schema":1,"tzdata":"2026f"}
```

Include the output of `vo version` when you report a bug, with the command and the input that caused it.
