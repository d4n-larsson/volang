# Effects

Every function and test declares in a `uses` clause what it may touch outside the program, such as the console, files, the network or the clock; the checker enforces the declarations and the running program enforces their scopes.

## Why effects

When you review code, the question that often comes before "is this correct?" is "what can this touch?".
Can this parsing function write files? Can this report generator reach the network? Does this helper
read environment variables, where the secrets are? In most languages the only way to answer is to read
the function and everything it calls.

In vo the answer is in the function's signature. A function lists its effects after its return type:

```text
fn save(r: Report) -> result[void] uses console, file.write("out/") { ... }
```

and the checker reports any function that does not declare everything it does, directly or through the
functions it calls. A function with no `uses` clause is **pure**. It computes its result from its
arguments and nothing else, so it cannot print, read a file or look at the clock, and it returns the
same result every time it is called with the same arguments. The exception is a function that talks to
workers (`std.workers`): that needs no effect, but what a worker answers, and when, can differ.

The declarations are also checked while the program runs. A file path computed at run time, for
example, must lie inside the directories the function declared. And `vo.effects` records every
function's effects in one file, so a code review can see a capability being added as a one-line diff.

The rules are in the [Effects](../reference/effects.md) section of the reference.

## `uses` clauses

```vo
fn area(w: int, h: int) -> int {
    return w * h;
}

fn report(w: int, h: int) uses console {
    print("area " + str(area(w, h)));
}

fn main() uses console {
    report(3, 4);
}
```

```output
area 12
```

`area` is pure. `report` prints, so it declares `console`. `main` calls `report`, so it declares
`console` too, even though it does not print itself, because a declaration covers everything
reachable from the function. Reading `main`'s clause tells you everything the whole program can do.

The clause comes after the return type (or after the parameters when there is none) and before any
contract (`requires`, `ensures`). Effects are separated by commas; `vo fmt` puts them in a canonical
order, the one of the table below.

## The effects

| Effect | Allows | Scope |
|---|---|---|
| `console` | `print`, `write`, `eprint` (standard output and error) | |
| `input` | `read_line`, `read_all` (standard input) | |
| `file.read` | `read_file`; `std.fs.info`, `list_dir`, `walk`; `std.sqlite.open_readonly` and using its database | directories |
| `file.write` | `write_file`; `std.fs.append_file`, `make_dir`; `std.sqlite.open` (with `file.read`) and using its database | directories |
| `file.delete` | `std.fs.delete`, `rename` (see [Files and processes](files-and-processes.md)) | directories |
| `net` | `std.http.get`, `std.http.post`; `std.tcp.connect` | hosts, or a host and port (`"db.internal:5432"`) |
| `clock` | `now_ms`, `std.time.sleep`, `std.time.local_zone` | |
| `random` | `random_int` (and `std.random`) | |
| `env` | `env` (environment variables) | variable names |
| `serve` | `std.http.serve` (answering HTTP requests); `std.tcp.listen` | addresses |
| `process` | `std.process` (running other programs) | programs |
| `entropy` | `std.crypto.random_bytes`, `hash_password` (the system's random source, for secrets) | |
| `log` | `std.log` records and `std.metrics` updates (outputs to the operator) | |
| `shared` | `std.shared`: what a server's workers share in memory, so one request can see what another left | |
| `window` | `std.window`: the program's window, and the keys and mouse in it (see [Games](games.md)) | |

Everything else is pure: arithmetic, strings, lists and maps, the collections, `std.json`,
`std.text`, in-memory databases (`std.sqlite.open_memory`). Program arguments (`args()`) and `exit` need no effect.

## Scopes

An effect without a scope is not narrowed, so `file.read` may read any file the process can read, and
`env` any variable. A scope, in parentheses after the effect, narrows it:

| Effect | Scope | Example |
|---|---|---|
| `file.read`, `file.write`, `file.delete` | directories or files, relative to where the program starts, or under the user's home or configuration directory | `file.write("out/")`; `"./"` is that directory itself; `file.read("app.toml")`; `file.write("config:app/")` |
| `env` | variable names | `env("HOME", "LANG")` |
| `net` | host names | `net("api.example.com")` |
| `serve` | addresses | `serve("8000")` (this machine only), `serve("0.0.0.0:8000")` (the network) |
| `process` | programs, required | `process("git")` (through `PATH`), `process("tools/gen")` (that file) |

A directory scope covers the directories under it, so `file.read("data/")` covers a callee that declares
`file.read("data/2026/")`. A caller's scopes must cover its callees' scopes, so the scope in `main`'s
clause is the widest the program can use. A callee that declares the effect without scopes needs
none (see [Functions that are given their target](#functions-that-are-given-their-target)).

A scope that names a file grants that one file: `file.read("app.toml")` reads the configuration and
nothing beside it, and `file.write("report.txt")` may create it. Whether a scope is a file or a directory
is what is on the disk when the program runs (`"data"` and `"data/"` are the same scope, and `vo fmt`
keeps the form you wrote). SQLite keeps
a journal beside a database, so a database needs a scope for its directory.

```vo
fn load_notes(name: str) -> result[str] uses file.read("data/notes/") {
    return read_file("data/notes/" + name);
}

fn load_config() -> result[str] uses file.read("data/") {
    return read_file("data/config.txt");
}

fn main() -> result[void] uses console, file.read("data/") {
    let config = try load_config();
    let notes = try load_notes("today.txt");
    print(str(len(config) + len(notes)));
    return ok();
}
```

A scope must be a non-empty relative directory or name. An absolute path, a path with `..`, or an
empty scope is [E0506](../errors/E0506.md). A program cannot declare its way out of the directory it
runs in, except into the user's own directories, by name (next section).

```vo
fn main() uses console, file.read("/etc/") {
    print("reading /etc");
}
```

```error E0506
```

### State in the user's home

A command-line tool keeps its settings or session in the user's configuration directory, wherever it
is started from. Its file scopes then start with an anchor instead of being relative to the start
directory:

- `"config:app/"`: `app/` in the configuration directory, `$XDG_CONFIG_HOME` when that is an absolute
  path, else `$HOME/.config`;
- `"home:notes/"`: `notes/` in the home directory, `$HOME`. `"home:"` alone, the whole home, is refused.

`std.fs.config_path(p)` and `home_path(p)` give the absolute path of `p` there; they need no effect,
and the program never reads `HOME` itself. Everything outside the anchored directory is refused at run
time, as outside any scope, and the effects record shows `"config:app/"`, the same on every machine.

Under `vo test` both anchors are the test's own directory, empty at its start and removed at its end,
so a test never touches the real home. That directory's name holds the run's process id, so
compare contents, not absolute paths.

```vo-test
import std.fs;

effects Storage = file.read("config:app/"), file.write("config:app/");

fn save(text: str) -> result[void] uses Storage {
    let dir = try fs.config_path("app");
    try fs.make_dir(dir);
    return write_file(try fs.config_path("app/session.json"), text);
}

fn load() -> result[str] uses file.read("config:app/") {
    return read_file(try fs.config_path("app/session.json"));
}

test "keeps the session" uses Storage {
    expect(save("{}") == ok());
    expect(load() == ok("{}"));
}
```

```output
PASS keeps the session (0ms)
1 passed, 0 failed
```

### Files beside the program

A program that reads files kept with its source (pages, fixtures, templates) names them from the entry
file's directory, so it finds them wherever it is started from, `vo test` from the repository's root or
from `src/` alike:

- `"entry:../web/"`: `web/` beside the folder of the entry file. An `entry:` scope may start with `..`,
  but only inside the git repository that holds the entry file (the nearest directory above it with a
  `.git`, unless that is the home directory or above it); one that leaves it, or any `..` after a name,
  is E0506.

`std.fs.entry_path(p)` gives the absolute path of `p` from the entry file's directory (`p` may start with
`..` too). A built program has no entry file, so there `entry_path` is `err("unavailable: ...")`.

## Naming effects a program repeats

When three or more functions declare the same scoped effects, name them once with an effect set, an
item `effects Name = ...;` written like a `uses` clause. A clause (or a function type) that names the set
means the effects it stands for, and can add others, as in `uses console, Storage`. A set can include
other sets, and is exported and imported like any item (`export effects Storage = ...;`, `import
store.Storage;`).

```vo
effects Storage = file.read("data/"), file.write("data/");

fn save(name: str, text: str) -> result[void] uses Storage {
    return write_file("data/" + name, text);
}

fn load(name: str) -> result[str] uses Storage {
    return read_file("data/" + name);
}

fn main() -> result[void] uses console, Storage {
    try save("note.txt", "hello");
    print(try load("note.txt"));
    return ok();
}
```

`vo.effects`, the checker's messages and `vo doc` show the effects a set stands for, so changing its
definition is reported for every function that uses it. A function that needs only part
of a set gets no warning (`load` above only reads), but one that needs none of it does
([W0501](../errors/W0501.md)), and a private set nothing uses is [W0505](../errors/W0505.md). In a type's
effect argument (`Database[uses Storage]`) the set's scopes are dropped, as for any effects in a type.

A scope can also be a constant, so the directory a function may write and the paths it writes are
written once:

```vo
const out_dir = "out/";

fn save(name: str, text: str) -> result[void] uses file.write(out_dir) {
    return write_file(out_dir + name, text);
}

fn main() uses console {
    print("saved under " + out_dir);
}
```

```output
saved under out/
```

`vo.effects` records the value (`file.write("out/")`), never the name, so replacing a literal with a
constant changes nothing in review, and changing the constant is reported for every function whose scope
it is ([E0504](../errors/E0504.md)), with a note at the constant.

## What the checker reports

A function that does something it did not declare is [E0501](../errors/E0501.md). The message lists
every missing effect, and the fix rewrites the clause to declare them:

```vo
fn greet(name: str) {
    print("hello " + name);
}

fn main() uses console {
    greet("vo");
}
```

```error E0501
```

A caller whose scope does not cover a callee's is [E0503](../errors/E0503.md). Here `main` may read
only `HOME`, but `user` reads `USER`; the fix widens `main`'s scope to `env("HOME", "USER")`:

```vo
fn user() -> result[str] uses env("USER") {
    return env("USER");
}

fn main() uses console, env("HOME") {
    match user() {
        case ok(u) {
            print(u);
        }
        case err(e) {
            print(e);
        }
    }
}
```

```error E0503
```

A literal target is checked the same way, so `read_file("secrets/key.txt")` in a function that declares
`file.read("data/")` is [E0503](../errors/E0503.md) at check time, before anything runs.

Declaring an effect nothing needs is warning [W0501](../errors/W0501.md), with a fix that removes it.
Declarations are capabilities, so an unneeded one is removed rather than kept "just in case":

```vo
fn main() uses console, clock {
    print("no time needed");
}
```

```error W0501
```

## Effects through function values and generics

Effects are part of function types. `fn(int) -> int` is a pure function; `fn(int) -> int uses console`
may print. A function value fits a function type whose effects cover its own, so a printing function
cannot be passed where a pure one is expected ([E0502](../errors/E0502.md)).

Anonymous functions never write `uses` ([E0507](../errors/E0507.md)). Their effects come from their
body, and the function that calls them needs those effects.

```vo
fn main() uses console {
    let shout = fn(s: str) uses console {
        print(s + "!");
    };
    shout("hi");
}
```

```error E0507
```

Builtins that take a function, such as `map`, `filter` and `sort_by`, pass the function's effects on to
the caller, so `map` with a function that prints needs `uses console`. Your own higher-order functions do
the same with an effect parameter, `E: effects`:

```vo
fn each[T, E: effects](xs: list[T], f: fn(T) uses E) uses E {
    for x in xs {
        f(x);
    }
}

fn main() uses console {
    each(["a", "b"], fn(s) {
        print(s);
    });
}
```

```output
a
b
```

`each` is pure when it is given a pure function and prints when it is given one that prints. See
[Generics](generics.md#effect-parameters) for more.

## The run-time check

File paths and variable names are often computed, so the checker cannot see them. vo checks them again
when the program runs, after resolving `..`, absolute paths and symbolic links. A target outside the
declared scopes stops the program with runtime error [R0010](../errors/R0010.md) (exit status 70)
before anything is read or written. A path that is inside as written but that a symbolic link on the
disk leads out of is an `err("link outside the scope")` instead, which the program can handle:

```vo
fn save(name: str, text: str) -> result[void] uses file.write("out/") {
    return write_file("out/" + name, text);
}

fn main() -> result[void] uses console, file.write("out/") {
    try save("../notes.txt", "hello");
    print("saved");
    return ok();
}
```

```error R0010
```

```text
main.vo:2:12: runtime error[R0010]: file.write("out/../notes.txt") is not allowed: `save` declares file.write("out/").
   2 |     return write_file("out/" + name, text);
     |            ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
trace:
  at save (main.vo:2:12)
      name: str = "../notes.txt", text: str = "hello"
  at main (main.vo:6:9)
```

Every declaration on the call path that has scopes for the effect applies to an access:

- the declaration of the **running function**, the one that calls `write_file` (here `save`);
- the declarations of the **functions that called it**, each of them;
- the **root grant**: `main`'s clause in `vo run`, or the running test's clause in `vo test`.

The target must be inside all of them. The root grant is the outer limit of the whole program, so no
function deep in the call chain can reach further than `main` declared, and no function reaches
further than a caller of its own declared.

### Functions that are given their target

A function that opens the file, host or variable it is given, such as a helper or a package's
`connect(host, ...)`, cannot name its scope when it is written. It declares the effect without scopes.
It then has no limit of its own, and the scopes of its callers apply. The program keeps its scopes in
`main` and in any function that wants a narrower limit.

```vo
fn load(path: str) -> result[str] uses file.read {
    return read_file(path);
}

fn main() -> result[void] uses console, file.read("data/") {
    let secret = try load("../secret.txt");
    print(secret);
    return ok();
}
```

```error R0010
```

```text
main.vo:2:12: runtime error[R0010]: file.read("../secret.txt") is not allowed: `main` declares console, file.read("data/").
```

In `main` and in a test, an effect without scopes still means every target, because nothing calls them.

[R0010](../errors/R0010.md) is a runtime error, not a `result`, because it means the program tried
something its declarations do not allow. That is a bug or an attack, not a condition to handle. A file
that is inside the scope but does not exist is an ordinary `err` from `read_file`.

### Library functions take the caller's grant

Functions of the standard library are not listed in `vo.effects` and have no scope of their own. Their
effects work like a builtin's. The caller declares them, with any scope, and the call runs with the
caller's grant. So `uses net("localhost")` limits `std.http.get` to that host:

```vo
import std.http;

fn main() -> result[void] uses console, net("localhost") {
    let host = "example" + ".com";
    let page = try http.get("http://" + host + "/");
    print(page.body);
    return ok();
}
```

```error R0010
```

The request is refused before any connection is made.

## Effects in tests

A test has a `uses` clause like a function, and that clause is the grant of the test, so a test without
`uses file.read(...)` cannot read a file, even through the functions it calls. `vo test` runs every
test with seed 1 and a clock that starts at 0, so tests that use `random` or `clock` give the same
result every time:

```vo-test
fn load(path: str) -> result[str] uses file.read("fixtures/") {
    return read_file(path);
}

fn stamp(label: str) -> str uses clock {
    return label + "@" + str(now_ms());
}

test "a missing fixture is an error" uses file.read("fixtures/") {
    expect_eq(load("fixtures/none.txt"), err("cannot read fixtures/none.txt"));
}

test "the clock is fixed" uses clock {
    expect_eq(stamp("a"), "a@0");
    expect_eq(stamp("b"), "b@1");
}
```

```output
PASS a missing fixture is an error (0ms)
PASS the clock is fixed (0ms)
2 passed, 0 failed
```

In `vo run`, `--seed N` fixes `random_int` and `--clock-ms N` makes `now_ms` return N, N+1, ...
(see [Determinism](determinism.md)).

## Reviewing effects: `vo.effects`

`vo.effects` is a plain text file next to the entry file (or in a directory above it) that lists the
functions and tests of the program that have effects, one line each, sorted. One that is not listed is
pure. It is the record a reviewer approves:

```vo
# file: report.vo
export fn render(lines: list[str]) -> str {
    return join(lines, "\n") + "\n";
}

export fn save(name: str, text: str) -> result[void] uses file.write("out/") {
    return write_file("out/" + name, text);
}
```

```vo
# file: main.vo
import report;

fn main() -> result[void] uses console, file.write("out/") {
    try report.save("summary.txt", report.render(["3 open", "1 closed"]));
    print("saved out/summary.txt");
    return ok();
}
```

```console
$ vo check main.vo
main.vo:1:1: warning[W0504]: This program has no effects record: create vo.effects with `vo effects --update`.
   1 | # file: main.vo
     | ^
0 errors, 1 warning
$ vo effects --update main.vo
+ main.vo:main: console, file.write("out/")
+ report.vo:save: file.write("out/")
0 errors, 0 warnings
$ vo check main.vo
0 errors, 0 warnings
$ vo effects main.vo
main uses console, file.write("out/")

main.vo:main uses console, file.write("out/")
report.vo:save uses file.write("out/")
0 errors, 0 warnings
```

A program in several files without a record is warning [W0504](../errors/W0504.md).
`vo effects --update` writes the record and prints the changes it makes. `vo effects main.vo` prints
the capabilities of `main` and of each test first, then the record lines. The record itself is:

```text
# vo effects record: update with `vo effects --update`
main.vo:main uses console, file.write("out/")
report.vo:save uses file.write("out/")
```

`render` is pure, so it has no line: adding, renaming or removing pure functions and tests never changes
the record. Commit `vo.effects` with the code. From then on, `vo check` compares the program with it:

- A function or test that **gained** an effect or a wider scope is error [E0504](../errors/E0504.md),
  with notes on the calls that brought it in. There is no automatic fix, because approving a new
  capability is a review decision.
- A function with **fewer** effects, or one that was removed, is warning [W0502](../errors/W0502.md).
- A function that was **renamed** without changing its effects is warning
  [W0503](../errors/W0503.md).

Only `vo effects --update` changes the record. Suppose `save` starts stamping the file with the time
(`now_ms()`, so `uses file.write("out/"), clock`) and `main` adds `clock` to its clause. `vo check`
now fails:

```text
main.vo:5:4: error[E0504]: `main` gains clock; approve with `vo effects --update`.
   5 | fn main() -> result[void] uses console, file.write("out/"), clock {
     |    ^^^^
  note: main.vo:6:9: `main` calls `save`, which uses file.write("out/"), clock.
report.vo:6:11: error[E0504]: `save` gains clock; approve with `vo effects --update`.
   6 | export fn save(name: str, text: str) -> result[void] uses file.write("out/"), clock {
     |           ^^^^
2 errors, 0 warnings
```

and `vo effects --update` prints exactly what it approves:

```text
+ main.vo:main: clock
+ report.vo:save: clock
```

The reviewer reads "`save` gains clock" in the diff of `vo.effects` instead of reading every line of
the change. Standard library functions are not listed; package functions are, as
`@NAME/path.vo:fn` (see [Modules and packages](modules-and-packages.md)). The
[`vo effects`](../tools/effects.md) page has the command's options and JSON output.

## Error codes

| Code | Meaning |
|---|---|
| [E0501](../errors/E0501.md) | a function or test does something it does not declare |
| [E0502](../errors/E0502.md) | a function value has effects its expected type does not allow |
| [E0503](../errors/E0503.md) | a caller's scope does not cover a callee's, or a literal target |
| [E0504](../errors/E0504.md) | a function gained effects that `vo.effects` does not list |
| [E0506](../errors/E0506.md) | a scope is empty, absolute or uses `..` |
| [E0507](../errors/E0507.md) | an anonymous function has a `uses` clause |
| [W0501](../errors/W0501.md) | a declared effect is never needed |
| [W0502](../errors/W0502.md) | a function has fewer effects than `vo.effects` lists, or was removed |
| [W0503](../errors/W0503.md) | a function was renamed with unchanged effects |
| [W0504](../errors/W0504.md) | a program in several files has no `vo.effects` |
| [W0505](../errors/W0505.md) | a private effect set that no clause uses |
| [E0509](../errors/E0509.md) | a name in a clause is not an effect, effect parameter or effect set |
| [E0513](../errors/E0513.md) | effect sets include each other in a cycle |
| [R0010](../errors/R0010.md) | at run time, a path, name or host outside the declared scopes |
