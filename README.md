<img src="docs/vo.svg" alt="vo logo" width="96" height="96">

# vo

vo is a small, statically typed language for backend services: APIs, integrations, the service behind a
frontend. It is meant to be written by AI coding agents and reviewed by people.

The central idea is that every function says what it may touch: files, hosts, environment variables,
other programs. The checker holds each function to its declaration, the runtime checks again, and a file
next to the code (`vo.effects`) records it all. When an agent's change lets a service do more, the reviewer
sees it in the diff. A service can also record the requests it handles and replay them later.

```vo
record Person {
    name: str;
    age: int;
}

fn oldest_first(people: list[Person]) {
    sort_by(people, fn(p) => 0 - p.age);
}

fn save(people: list[Person]) -> result[void] uses file.write("out/") {
    return write_file("out/people.txt", join(map(people, fn(p) => p.name), "\n"));
}

fn main() -> result[void] uses console, file.write("out/") {
    let people = [new Person { name: "al", age: 25 }, new Person { name: "cy", age: 30 }];
    oldest_first(people);
    print(people[0].name);
    try save(people);
    return ok();
}
```

`save` may write under `out/` and nowhere else. `oldest_first` declares nothing, so it is pure. Take
`file.write("out/")` off `main` and the program no longer checks (E0501, with the fix).

Documentation: <https://d4n-larsson.github.io/volang/> has a getting-started page, a guide, a page per
command, the reference, every error code and the standard library. Agents can read it as Markdown,
starting at [`llms.txt`](https://d4n-larsson.github.io/volang/llms.txt).

## The language

Imperative, statically and strongly typed, with C-style braces and one canonical format (`vo fmt`). It
has records, variants with exhaustive `match`, generics (with effect parameters), closures, `result` types
with `try` and typed errors, constants, and lists, maps, ordered maps, sets, priority queues and deques.
It has no classes, exceptions, implicit conversions, overloading or `null`.

Programs are checked, compiled to bytecode and run on a VM with a deterministic garbage collector. The
clock and randomness are effects too, so the same program and input give the same output, byte for byte.
The whole reference is about 15,000 tokens, with a runnable example in every section; `vo reference`
prints it.

## Why another language

Agents write code in one go, read what the compiler says and fix it, often with nobody watching. Most of
vo's tooling is built around that loop.

- `vo check --json` prints one record per problem: a stable code, the exact span, and the edit to apply
  where only one fix makes sense. `vo explain E0501` shows a broken and a fixed example.
- Effects have scopes (`uses file.read("data/"), env("HOME")`). At run time every path, host and name is
  checked again, after resolving `..` and symbolic links. When an edit makes a function do more,
  `vo check` fails with E0504 and the call path, until `vo effects --update` rewrites `vo.effects`.
- `todo("...")` is a typed hole. The checker reports the type that belongs there, and the rest of the
  program still checks, runs and tests.
- `vo test --list` gives each test an id to rerun. `prop` tests run 100 generated inputs and shrink a
  failure to a small counterexample. `requires` and `ensures` are checked on every call. `--coverage`
  and `--mutate` show what the tests miss.
- `vo doc std.json.parse_json` prints the installed signature and effects, from the declarations the
  checker uses.
- `vo query`, `vo impact --diff` and `vo edit rename` answer from the checker, not from text search. An
  edit across files is checked before any file is written.
- `vo run --trace` logs every call as JSON. `vo run --record` saves what a run read, and `vo replay` runs
  the fixed program on exactly that input.
- `vo.spec` lists requirements by id. Code and tests name them, and `vo spec status` works out which are
  open, failing, unproven or done.

For services, `--max-memory` and `--timeout` bound a run. On SIGTERM a server answers the requests it has
already read within `--drain` seconds, then runs each worker's teardown. A program can't act outside its
grant, and the commands that don't run a program (`check`, `fmt`, `doc`, `edit` and so on) are safe on a
hostile source tree. The threat model is in [`docs/security.md`](docs/security.md). The first security
review's 32 findings are fixed, each with a case that reproduces it
([`docs/reports/security-review-1.md`](docs/reports/security-review-1.md)).

## Getting started

You need GCC and GNU make on Linux (x86-64, ARM64 or RISC-V 64).

```sh
make -j"$(nproc)"    # build/vo, one static binary (a plain `make` from clean takes about a minute and a half)
bin/vo version
```

`make ARCH=riscv64` or `make ARCH=aarch64` cross-builds `build-<arch>/vo` (with `gcc-riscv64-linux-gnu` or
`gcc-aarch64-linux-gnu`). `bin/vo` runs a binary for another architecture through `qemu-user`
(`VO_BIN=build-riscv64/vo bin/vo ...`). `make check-tools` lists what the cross checks still need.

```sh
bin/vo init web                    # start a project from a template (hello, web, skill; --list)
bin/vo check --json main.vo        # diagnostics with fixes (JSON lines)
bin/vo run main.vo                 # check, then run
bin/vo build main.vo -o app        # one executable: ./app runs it anywhere, ./app --vo-effects says what it may touch
bin/vo test file.vo                # run the file's tests
bin/vo mcp                         # the toolchain as an MCP server for agent hosts (tools and the reference)
bin/vo lsp                         # the toolchain as a language server for editors
bin/vo fmt main.vo                 # rewrite in canonical form (--check to only report)
bin/vo effects --update main.vo    # write vo.effects; prints the capability changes
bin/vo explain E0501               # catalog entry for an error code
bin/vo reference --list            # how to begin, and the sections of the language reference
bin/vo doc std.json                # exact signatures of a library module (or of one item)
bin/vo package main.vo money ../shared/money   # pin a package directory by its content hash
```

Every command takes `--json`. Exit statuses are stable: 0 success, 1 failed tests, 64 usage error, 65
check errors, 70 runtime error.

## How it's built

The toolchain is freestanding C with no libc: lexer, parser, checker, formatter, test runner, bytecode
compiler, VM and garbage collector, about 67,000 lines, plus under 200 lines of assembly per platform. It
vendors six libraries: Mbed TLS for HTTPS, CORE-MATH for math, SQLite, Monocypher for signatures, and
Wuffs and stb_image_write for images. A program behaves byte for byte the same on x86-64, ARM64 and
RISC-V 64.

| Path | Contents |
|---|---|
| `src/` | The toolchain: `lex.c`, `parse.c`, `check*.c` (types, effects, functions as values, generics), `compile.c` and `vm.c` (the bytecode compiler and VM), `gc.c` (the collector), `interp.c` and `rt_*.c` (the runtime), `fmt.c`, `main.c` (CLI); `vo.h` holds every layout and declaration |
| `src/platform/` | Per architecture: process entry, system calls and `setjmp`/`longjmp` in assembly (`x86_64.S`, `aarch64.S`, `riscv64.S`) and the system call numbers; `hosted.c` for the sanitizer build |
| `docs/reference.md` | The language reference (embedded in the binary; `vo reference`) |
| `docs/errors.md` | The error catalog: every code with an example and its fix (`vo explain`) |
| `docs/` | Also the roadmap, the security model, the stability promise, design notes (`docs/design/`) and dated reviews, sweeps and app feedback (`docs/reports/`); [`docs/README.md`](docs/README.md) lists them |
| `templates/` | The projects `vo init` writes (embedded in the binary), listed in `templates/list` |
| `editors/` | Editor grammars: VS Code (TextMate), Neovim, Helix and Zed (tree-sitter), Vim; `tests/grammars.py` checks them against the toolchain |
| `site/` | The documentation site: hand-written guides (`site/docs/`), the MkDocs configuration and the vo syntax highlighter; `tools/site.py` adds the pages generated from the reference, the catalog and `vo doc` |
| `tests/cases/` | Golden test cases: source plus expected stdout, stderr and exit status |
| `tests/*.py` | Fuzzer, fix applier, catalog and reference checks, formatter corpus, v1→v2 migration, effects-record change sets, scope fuzzer, speed checks |
| `tests/cases/security/`, `tests/security/` | The security review's reproductions: golden and step cases, and the race, rename, package-swap and server-attack scripts |
| `bench/`, `bench2/` | Agent benchmarks (v1: 50 single-file tasks; v2: multi-file, refactoring, hidden-property and capability tasks, plus a feature set) |
| `specs/` | Specifications, plans, contracts, task lists and results, one directory per spec (`001-vo-lang-core` to `134-old-in-ensures`) |

## Development

```sh
make test           # the suite: golden cases, determinism, fuzzing, fixes, catalog, reference,
                    # formatter corpus, migration, effects-record change sets, scope fuzzing
make lint           # strict-warning C for all three architectures, platform and encoder file sizes
make gate           # the quality gate, over an hour: lint, test, the UB-trap, sanitizer and collector
                    # stress suites, generated programs against the last assembly release and against the
                    # interpreter, and the speed checks
make instrumented   # the suite under ASan and UBSan (x86-64)
make security-check # the security review's races (1,000 runs each), the std.fs link-swap race, and server attacks
make speed-check    # native speed against the assembly release under qemu (SC-003, SC-004)
sh tests/perf.sh    # check + run of a 1,000-line program in under 1 s; large inputs
make site           # the documentation site into build/site (a Python venv with pinned MkDocs; network the first time)
make site-check     # the site's links and anchors, agent files, search lookups, contrast, install steps
make site-serve     # the site at http://127.0.0.1:8000 while you edit
```

CI runs `make lint test` on every push and pull request, and `make gate` nightly. The conventions are in
`.specify/memory/constitution.md`. The main ones: a behaviour change lands first as a golden case that
fails; every error code has a catalog entry and a golden case; every example in the reference and on the
documentation site runs as part of the tests; and the reference stays within 15,200 tokens.

## Benchmarks

`bench2/run_agent.sh --lang vo|python` runs a headless agent (`claude -p`) on the same tasks in both
languages, with three attempts, the same feedback rules and hidden grading. Capability tasks judge vo
solutions by their declared effects and Python solutions by watching what they do.
`python3 bench2/summarize.py` reports the results. The agent gets no tools, no user settings and an empty
working directory, so it sees only the prompt.

On the v1 benchmark both languages solved about 98% of tasks on the first attempt, too close to the
ceiling to tell them apart, which is why v2 exists. The v2 run isn't finished yet. Results and the status
of every success criterion are in `specs/*/results.md`.

## Status

vo 0.50.0, output schema 1, built through spec 164. [`docs/roadmap.md`](docs/roadmap.md) has the status of
each spec, and two bug sweeps of the toolchain and library are behind it.

The standard library covers JSON, time (with the time zone database built in), text, regular expressions,
math, bits, decimals, bytes and collections; files and processes, streamed too; crypto with Ed25519
signatures; SQLite; TCP and UDP; HTTP and HTTPS clients; HTTP servers with worker processes; `std.web` for
APIs, with `std.security` for access control; logs and metrics; event streams and WebSockets, with
thousands of connections held per instance; image uploads; and workers that run beside the program.

Packages come from git repositories over HTTPS, pinned by content hash, with their effects recorded in
`vo.effects` like the program's own. Two of them are a PostgreSQL client,
[vo-postgres](https://github.com/d4n-larsson/vo-postgres), and background jobs on SQLite or PostgreSQL,
[vo-jobs](https://github.com/d4n-larsson/vo-jobs).

What a version promises is in [`docs/stability.md`](docs/stability.md), the changes in each release in
[`CHANGELOG.md`](CHANGELOG.md), and how to contribute in [`CONTRIBUTING.md`](CONTRIBUTING.md).

## License

vo is released under the [MIT License](LICENSE). The libraries vendored under `third_party/` keep their
own licenses: Mbed TLS (Apache-2.0 or GPL-2.0-or-later), CORE-MATH (MIT), SQLite (public domain),
Monocypher (CC0 or BSD-2-Clause), Wuffs (MIT or Apache-2.0) and stb_image_write (public domain or MIT).
See each directory there.
