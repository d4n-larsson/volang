# Research: File scopes in the user's home and configuration directories

As of `2c4c1c72`. Scopes today: `es_add_scope` (`src/effects.c`) normalizes a file scope to
`a/b/` ("" for `./`) and refuses empty, absolute and `..` (E0506); coverage is a text prefix test
(`es_pair_covered`); at run time `rt_resolve(scope)` makes it absolute from the start directory and
`open_parent`/`rt_open_file` walk from the outermost granted scope, opened relative to the start
directory's descriptor, component by component without following links (`src/rt_effects.c`).

## R1. How an anchored scope is written: `"home:DIR/"` and `"config:DIR/"`

**Decision**: a prefix inside the scope's text: `file.write("config:veamo/")`,
`file.read("home:notes/")`. Only for `file.read`, `file.write`, `file.delete`.

**Rationale**:
- No grammar change: a scope stays a string literal or constant, so effect sets, constants, `vo.spec`
  budgets, packages and `vo.effects` lines take it unchanged (spec Assumption: one form, written the
  same everywhere).
- Readable in a review: the anchor is a word, not a variable name with a fallback rule.
- Extensible: `data:`, `cache:` later in the same form.
- Unambiguous in practice: a relative directory whose first component is `home:x` is legal on Linux but
  not something a program declares; the prefix is recognized only at the start of the text.

**E0506 help**: a scope starting `~/` gets the fix `home:` for `~/` (exactly equivalent); an absolute
scope's message names the two anchors. `"home:"` with nothing after it (the whole home directory) is
E0506 (FR-009); `"config:"` alone is allowed (the configuration directory is already one application
area).

**Alternatives**: `"~/notes/"` (familiar, but cannot express the XDG override, and `~name` means
another user's home in a shell); `"$HOME/notes/"` (looks like expansion the language does not do
elsewhere; the configuration directory's fallback rule would be hidden); a new grammar form
`file.write(config "veamo/")` (the finding's proposal: a parser change, and `vo.effects`/`vo.spec`
would need the form too).

## R2. How a program names a path under an anchor: `fs.home_path(p)`, `fs.config_path(p)`

**Decision**: two std.fs functions returning `result[str]`: the absolute path of `p` under the anchor.
No effect. `p` must be relative and without `..` (`err("invalid path: P")`); an unresolvable anchor is
`err("unavailable: HOME is not set")` or `err("unavailable: HOME is not an absolute path")` (FR-008).
They call one builtin `__anchor(kind, p)` (kind 1 home, 2 config).

**Rationale**: every file operation (46 call sites across fs, sqlite, process, io, replay) takes a
path the kernel understands; giving the program an absolute path keeps them all unchanged. Expanding
`config:` inside every path argument instead would touch each site and make a file literally named
`home:x` unreachable.

**Determinism**: the anchors depend on the machine, so their bases are recorded: one function,
`anchor_base(kind)`, is the only place a base is found; the first time in a run it is asked for a kind,
it records an event (new kind `anchor`, name `home` or `config`, result the base or the err), and in a
replay it takes that event instead. `__anchor(kind, p)` is then the base joined with `p`, and the
run-time scope check (R3) uses the same base, so a replay with another `HOME` sees the recorded
directory both in the paths the program built and in the grant it checks them against (SC-004). The
same treatment `env` gets; it is not an `env` effect because the program declares the directory, not
the variables (spec Assumption).

**Alternatives**: `fs.config_dir()` returning the directory alone (the program then joins paths itself
and can produce `..`); an `Anchor` variant argument (two words more at every call for two cases).

## R3. Resolving anchored scopes at run time

**Decision**: `scope_dir(Str *scope)` in `src/rt_effects.c` replaces `rt_resolve(sc->str)` at the two
run-time sites (`grant_has_path`, `open_parent`'s loop): an unanchored scope as now; an anchored one is
`rt_resolve(base + "/" + rest)` with `base` from R4, or 0 when the anchor cannot be resolved (then
nothing is under it: access refused, R0010). In `open_parent`, when the outermost granted scope is
anchored, its directory is opened by its resolved absolute path (`dir`, "" meaning `/`) instead of its
text relative to the start descriptor; the walk below it is unchanged (no links followed).

At check time (`fx_report_literals`, `src/check_effects.c`), an anchored scope resolves to nothing: a
literal relative path is never under it, and a literal absolute path is not compared with a machine's
home (check results must not depend on who runs the checker).

## R4. The anchors' values

- Outside tests: `HOME` read once (the process's own environment, not through `rt_env`, so no grant is
  needed); it must be absolute. Configuration: `XDG_CONFIG_HOME` if absolute, else `$HOME/.config`.
  Cached for the process (the environment does not change).
- Under `vo test`: at each test's start the runner sets the test's home to
  `$TMPDIR` (if absolute) or `/tmp`, then `/vo-test-PID-N` (N the test's index); configuration is
  `HOME/.config`. The directory is made on first use (mode 0700; `.config` too for the configuration
  anchor) and removed with everything in it when the test ends, as `proc_sweep` and `tcp_sweep` clean up
  after a test. Workers started by the test inherit the values (they are set before any worker forks).
- Removal: `rm_tree(dirfd, name)` with `openat(O_DIRECTORY | O_NOFOLLOW)`, `getdents64`, `unlinkat`
  (`AT_REMOVEDIR` for directories), never following a link; depth limited to 256, beyond which the rest
  is left and reported on stderr. Only ever called on the directory the runner made.

**Output determinism**: a test that prints `config_path(...)` prints a path with the PID in it. Tests
print paths relative to the anchor instead; noted in the guide (the same holds for any absolute path).

## R5. Coverage between scopes

`es_pair_covered`'s prefix test is right within one anchor (`config:veamo/` covers `config:veamo/x/`,
not `config:veamo2/`), but `""` (`./`) is a prefix of everything. **Decision**: a scope without an
anchor never covers an anchored one; anchored texts cover only by the same prefix. One added condition.

## R6. Normalization

`es_add_scope` for file bits: if the text starts with `home:` or `config:`, keep the prefix and
normalize the rest as today (components, no `..`, no absolute rest); `"home:"`/`"home:./"` (empty
rest) is refused. Rendering (`es_render_scope`) prints the text as stored: `"config:veamo/"`.

## R7. Reference budget

The scopes sentence gains about 20 words (`"home:notes/"`, `"config:app/"`, and `fs.home_path`,
`config_path`). At 15,199 of 15,200 tokens, cuts of the same size are part of the change.
