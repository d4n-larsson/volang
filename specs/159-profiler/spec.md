# Feature Specification: vo run --profile

**Created**: 2027-01-01

**Status**: Draft

**Input**: the notes of the agent that built vodling, point 3: "No profiler. Finding that took edits and `time`. `vo run --profile`, with time
by function, would have shown it at once." What it was looking for was `any` in an inner loop, half of the program's time.

## What it is

```console
$ vo run --profile src/main.vo -- grow src/genomes/bullseye.genome --ticks 20000
...the program's own output...
profile: 3.02 s of CPU time, 3020 samples
   self   total  function
  48.1%   48.1%  anonymous function (src/dish.vo:212:31)
  21.3%   71.0%  spread (src/dish.vo:205)
   ...
```

(The figures are an illustration.)

- **self** is the time in the function's own code and in the builtins it calls; **total** adds the functions it calls. A recursive function
  counts once in each sample.

## Decisions

- **D1. Sampling, by CPU time.** The kernel's profiling timer (`ITIMER_PROF`) interrupts the program, and the handler notes which
  functions are running. Counting calls or timing each one would slow small functions most, and they are what one looks for.
  Time spent waiting (a request, `sleep`) is not CPU time and is not in it.
- **D2. Nothing is paid without the option.** Native code keeps the running frame in a register and not in memory; the handler
  reads the register from what the kernel saved. So the generated code is the same with and without `--profile`.
- **D3. Not the steps.** Every 65,536th step already stops in the interpreter, and a sample there would need no signal. But a
  long `sort` or `join` takes no steps, and its time would go to whichever function runs next.
- **D4. `vo run` only, and its own process only.** Tests have `--timeout`; a server's workers and `concurrent_map`'s tasks are processes of
  their own. Each can be added when somebody needs it.
- **D5. By function, not by line.** An anonymous function is named by its place, which is often the answer. By line needs the native code to
  say where it is.
- **D6. The figures differ from run to run**, as those of `ms` and `--mem-stats` may. Nothing of it reaches the program.

## Requirements

- **FR-001**: `vo run --profile` prints the report on stderr when the program ends, however it ends: by returning, `exit`, a runtime error
  or a time limit. The program's output and exit status are those without it.
- **FR-002**: the functions are sorted by self time, then total, then place. Those under 1% in total are left out, and at most 30 are shown;
  a last line says how many are not.
- **FR-003**: with `--json`, one record `profile`: `cpu_ms`, `samples` and `functions`, each with `name`, `file`, `start`, `self` and `total`
  (samples), all of them.
- **FR-004**: with fewer than 50 samples the report says that the run was too short to tell, with what it has.
- **FR-005**: a sample can come at any instruction, in native code, in the interpreter, in the collector or while a frame is being
  made, and never reads outside the value stack or changes what the program does.
- **FR-006**: on machines without native code the same report comes from the interpreter.

## Success Criteria

- **SC-001**: in a program where one function takes a known share of the time, its share is within 5 points of it, with native code and
  without.
- **SC-002**: vodling with vo 0.47.0's `any` would have shown the anonymous function at the top.
- **SC-003**: a run with `--profile` takes at most 3% longer, and one without it no longer than before.
