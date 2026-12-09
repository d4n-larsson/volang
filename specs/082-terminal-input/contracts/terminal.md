# Contract: std.terminal

```vo
# std.terminal: Keys as they are pressed, and the window's size, for consoles and clients in a terminal.
import std.workers;

# One key press. Keys the module does not name come as `unknown`, with their bytes.
export variant Key {
    text(str);      # a printable key: one character
    enter;
    tab;
    backspace;
    escape;
    up;
    down;
    left;
    right;
    home;
    end;
    page_up;
    page_down;
    insert;
    delete;
    f(int);         # F1 to F12
    ctrl(str);      # Ctrl with a letter: ctrl("a")
    unknown(bytes); # anything else, as it came
}

# The terminal's size.
export record Size {
    rows: int;
    columns: int;
}

# What `receive_key_or_first` gives.
export variant KeyOrArrival[Out] {
    key(Key);
    resized;        # the window changed size (or the program continued after Ctrl-Z): draw again
    input_ended;    # once
    arrival(workers.Arrival[Out]);
}

# Keys reach the program one at a time, without echo; Ctrl-C still ends it. err("not a terminal") when
# standard input is not one. The terminal is restored when the program ends, however it ends, except
# by SIGKILL (`reset` restores it then).
export fn key_mode() -> result[void] uses input

# Echo and line editing again. Nothing when not in key mode.
export fn line_mode() uses input

# Rows and columns; err("not a terminal") without one.
export fn size() -> result[Size] uses console

# The next key, a resize, or the first arrival from the workers, whichever comes first (a resize first,
# then a key, then the workers in list order). With no workers: the next key, with a time limit.
# Input that is not a terminal is read as keys too. R0007 in a worker.
export fn receive_key_or_first[In, Out](ws: list[workers.Worker[In, Out]], wait: workers.Wait)
    -> result[KeyOrArrival[Out], workers.WorkerError] uses input
```

Each item gets a runnable doc example (with standard input at its end in doc tests: `key_mode()` is
`err("not a terminal")`; the wait on no workers is `input_ended`).

## Reference

One library row: `| std.terminal | keys and the window's size: key_mode(), line_mode(), receive_key_or_first(ws, wait) (Key, resized, ...), size() |`, paid for by cutting about ten tokens elsewhere.

## Recording format

New event kind `EVK_TERMINAL` (`mode`, `size`, `key`); the wait's answer as spec 081's `wait` event.
Recordings made before this change hold no such events and replay as before.
