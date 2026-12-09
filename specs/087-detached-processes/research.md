# Research: Starting a program that outlives the call

As of `c23667ff`. `src/process.c`: `io_run` checks arguments and the `process` grant (`run_check`),
records or replays (`io_record`/`io_replay`, event `run`), and `rt_run` forks a `child()` that gets its
own process group, dies with vo (`sys_die_with_parent`), pipes on 0/1/2 and an error pipe (closed on
exec) that tells "could not start" from "started"; when the child is reaped its group is killed. That
group kill is what ended veamo's `xdg-open &`.

## R1. How a detached program is started: double fork, new session, null stdio

**Decision**: `rt_run_detached(argv, env)`: resolve the program as `rt_run` does (`resolve_program`,
`exec_path`, the start directory); make the error pipe; fork a first child that calls `setsid`, forks
the program's process and exits at once; the program's process opens `/dev/null` on 0, 1 and 2, closes
everything else (`close_range`, keeping the error pipe as 3, close-on-exec), clears the signal mask,
does **not** ask to die with its parent, and execs. vo waits for the first child (it exits at once, so
no zombie), then reads the error pipe: end of file means started (`ok`), four bytes are the exec's
errno (`err("cannot run PROGRAM: ...")`, as `run` words it).

**Rationale**: `setsid` puts the program in a new session and process group, outside the group `run`
kills and outside the terminal's job control; the double fork makes init (or the nearest subreaper) its
parent, so vo never has to reap it and its end is never seen (spec Assumption). This is what
`setsid -f` did for veamo.

**Alternatives**: `vfork`/`clone` with `CLONE_VFORK` (faster, not needed for one start per user
action); keeping it as vo's child and reaping it later (vo would have to keep a table and could not
exit early without killing or leaking it).

## R2. Surface

```text
export fn start_detached(program: str, arguments: list[str], vars: list[str]) -> result[void] uses process
export fn inherited(names: list[str]) -> list[str] uses env
export fn started() -> list[list[str]]
```

- `start_detached`: the program and arguments as `run`; `vars` `NAME=value` as `run_with`; the start
  directory; no input. The grant is the existing `process("NAME")` check (spec Assumption: no new
  effect).
- `inherited(names)`: vo code over `env(name)`: `NAME=value` for each set name, in order. The `env`
  scope is the caller's, checked at run time per name (R0010), as any `env` read through a library
  function. (A literal-name check at check time applies to `env("NAME")` calls written in the program,
  not to names passed in a list.)
- `started()`: under `vo test`, the `[program, args...]` of every `start_detached` the running test
  asked for, in order; outside tests `[]`. Like `std.log.logged()`.

## R3. Builtins

- `__run_detached(all: list[str], env: list[str]) -> result[void]`, id 135, signature `"SS>u"`,
  effect bit `process` (as `__run`); `all` is `[dir, program, args...]` as `__run`'s, with dir `"./"`.
- `__started() -> list[list[str]]`, id 136, signature `">L"` with a new code `L` = `list[list[str]]` in
  `code_type`.

## R4. Tests and recordings

- Under `vo test` (`rt_testing()`): after `run_check` (so an ungranted program is still R0010),
  nothing is resolved or started; the argv is appended to the test's list (a global list, reset at each
  test's start beside `rt_log_reset()`); the result is `ok`.
- Recording: new event kind `detach` (`EVK_DETACH`), recorded with `io_record` like `run` (program,
  args, result); replay takes it with `io_replay`, which compares the arguments as for `run`
  (`kind == EVK_RUN || kind == EVK_DETACH`), and starts nothing.

## R5. Reference budget

The std.process row gains `start_detached` (outlives vo) and `inherited(names)`: about 8 words, at
15,200 of 15,200 tokens: a cut of the same size.

## R6. A started program's resources

Descriptors: only 0, 1, 2 (null) and the error pipe until exec. Signals: mask cleared; dispositions
reset by exec. Limits (`--timeout`, `--max-memory`) are vo's own and do not apply. Working directory:
the start directory (vo never changes it).
