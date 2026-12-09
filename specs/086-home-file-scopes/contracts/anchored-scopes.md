# Contract: anchored file scopes (spec 086)

## Scopes

| Written | Means | Valid for |
|---|---|---|
| `"config:DIR/"` | `DIR/` under the configuration directory | `file.read`, `file.write`, `file.delete` |
| `"config:"` | the configuration directory itself | same |
| `"home:DIR/"` | `DIR/` under the home directory | same |

Configuration directory: `$XDG_CONFIG_HOME` when absolute, else `$HOME/.config`. Home: `$HOME`, which
must be absolute. Under `vo test`: a per-test directory, home `T`, configuration `T/.config`, made on
first use and removed when the test ends.

Normalized as other file scopes after the prefix (`"config:./veamo"` is `"config:veamo/"`); written so
in `vo.effects`, `vo.spec`, effect sets, constants and messages.

Coverage: the same anchor and a prefix (`config:veamo/` covers `config:veamo/cache/`); a scope without
an anchor (`./`, `data/`) never covers an anchored one, nor the reverse; `home:` never covers
`config:`.

## E0506 (new cases)

| Source | Message |
|---|---|
| `file.write("home:")`, `"home:./"` | `"home:" grants the whole home directory: name a directory under it, such as "home:notes/".` |
| `file.read("~/notes/")` | the existing invalid-scope message; fix: replace `~/` with `home:` |
| `file.read("/home/u/x/")`, other invalid file scopes | `"$1" is not a valid scope: write a relative directory without `..`, a directory under the home or configuration directory ("home:notes/", "config:app/"), or a non-empty name.` |
| `"config:../x/"`, `"config:/x/"` | the same message |
| `net("config:x")` | unchanged (anchors are file scopes only; `config` is then a host name) |

## std.fs

```text
# The absolute path of p under the home directory ($HOME); err("invalid path: P") when p is empty, absolute or has a `..` component, err("unavailable: HOME is not set") (or "... is not an absolute path"). Under vo test, the test's own home. For files a "home:DIR/" scope grants.
export fn home_path(p: str) -> result[str]

# The absolute path of p under the configuration directory ($XDG_CONFIG_HOME when absolute, else $HOME/.config); errors as home_path. For files a "config:DIR/" scope grants.
export fn config_path(p: str) -> result[str]
```

No effect. Recorded: the first resolution of each anchor in a run is a recording event.

## Recording event

| kind | name | result |
|---|---|---|
| `anchor` | `home` or `config` | the base directory (`ok`) or the unavailable err |

Replay takes the base from the event; a recording without the event when the program asks for an
anchor is a replay mismatch, as for any missing event.

## Run time

A path under an anchored scope is checked and opened as under a start-directory scope (R0010 outside,
no links followed below the scope). An unresolvable anchor grants nothing.
