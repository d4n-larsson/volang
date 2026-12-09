# Data model: Waiting on standard input and workers at once

## LineOrArrival[Out] (std.workers, new)

| Case | Payload | When |
|---|---|---|
| `line` | `result[str]`: `ok(text)` without its line end; `err("eof")` once, at the end; the not-UTF-8 err | a complete line, or the end, was waiting first |
| `arrival` | `Arrival[Out]`: the worker's position in the list and its message, end or failure | as `receive_first` gives it |

## The wait's state (runtime)

| State | Where | Meaning |
|---|---|---|
| `in_buf`, `in_pos`, `in_len`, `in_eof` | `src/rt_io.c` (existing) | the input buffer shared with `read_line`, `read_all`, `bytes.read_stdin` |
| `in_said_end` | `src/workers.c` (new) | the end has been handed to the program: the input leaves the wait |

Transitions of the input as the wait sees it: **open** → (a `\n` buffered) **line ready** → (read)
**open**; **open** → (fd 0 at its end) **ended, not said** → (handed on as `line(err("eof"))`)
**said**: no longer waited on.

## Recording

| Event | Kind | Name | Value |
|---|---|---|---|
| the wait's answer | `EVK_WORKER` | `wait` | one word: 0, 1 or 2 |
| then, after 1 | `EVK_READ_LINE` | | as today |
| then, after 2 | `EVK_WORKER` | `first` | as today |
