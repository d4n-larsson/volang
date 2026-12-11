# Keys and the terminal

A console beside a service (a queue's depth and its workers' state, redrawn as they change, with keys
to pause a worker or retry a job) needs keys as they are pressed, not lines after Enter. `std.terminal`
gives it those keys and the window's size.

## Key mode

`key_mode()` stops the terminal echoing what is typed and waiting for Enter. From then on
`receive_key_or_first(workers, wait)` gives each key as it is pressed, together with what the workers
bring, as `receive_first` does. The result is a `KeyOrArrival` that is `key(k)`, `resized`, `input_ended`
or `arrival(a)`. A key is a `Key`: `text("a")` for a printable key, `enter`, `escape`, the arrows `up`,
`down`, `left`, `right`, `home`, `end`, `page_up`, `page_down`, `insert`, `delete`, `f(n)`, `ctrl("a")`,
and `unknown(bytes)` for anything else.

The program draws the screen itself by printing the terminal's control sequences, such as `"\u{1b}[2J"`
to clear the screen and `"\u{1b}[H"` to move to its top left corner, and it redraws after `resized`.
`size()` gives the rows and columns.

```vo
import std.terminal;
import std.time;
import std.workers;

fn ticker(link: workers.Link[int, str]) uses clock {
    for i in 1..4 {
        time.sleep(100);
        if workers.emit(link, "tick " + str(i)) != ok() {
            return;
        }
    }
}

# The row after key k, or -1 to leave: the decisions, without effects.
fn moved(row: int, k: terminal.Key) -> int {
    if k == terminal.Key.text("q") or k == terminal.Key.escape {
        return -1;
    }
    if k == terminal.Key.text("j") or k == terminal.Key.down {
        return row + 1;
    }
    if k == terminal.Key.text("k") or k == terminal.Key.up {
        return max(row - 1, 0);
    }
    return row;
}

fn main() uses console, input, clock {
    match terminal.key_mode() {
        case ok() {
        }
        case err(e) {
            print("(" + e + ": keys come from the input)");
        }
    }
    let ws = new list[workers.Worker[int, str]];
    match workers.start_worker(ticker) {
        case ok(w) {
            push(ws, w);
        }
        case err(_) {
            print("no worker");
        }
    }
    var row = 0;
    while row >= 0 {
        match terminal.receive_key_or_first(ws, workers.Wait.forever) {
            case ok(next) {
                match next {
                    case key(k) {
                        let to = moved(row, k);
                        if to != row and to >= 0 {
                            print("row " + str(to));
                        }
                        set row = to;
                    }
                    case resized {
                        print("redraw");
                    }
                    case input_ended {
                    }
                    case arrival(a) {
                        match a.message {
                            case ok(text) {
                                print(text);
                            }
                            case err(_) {
                                set row = -1;
                            }
                        }
                    }
                }
            }
            case err(_) {
                set row = -1;
            }
        }
    }
    terminal.line_mode();
}
```

```stdin
jjk
```

```output
(not a terminal: keys come from the input)
row 1
row 2
row 1
tick 1
tick 2
tick 3
```

Input that is not a terminal (a pipe, a file, a test's input) is read as keys too, so a console is
tested by piping keys into it. `key_mode()` then says `not a terminal`. Under `vo test` it always does,
so a test never changes the terminal it runs in. A key that is waiting comes before a worker's message,
and a resize comes before a key.

## The terminal is given back

`line_mode()` turns echo and line editing back on. The program also gives the terminal back however it
ends: returning from `main`, `exit`, a runtime error, `--timeout`, Ctrl-C (which still ends it in key
mode), SIGTERM or SIGHUP. Ctrl-Z gives it back while the program is stopped; after `fg` key mode is on
again and the program gets `resized`, so it draws its screen again. Only SIGKILL, which no program can
catch, leaves the terminal without echo. Typing `reset` and Enter restores it.

Workers, tasks and request workers never switch the terminal. In a worker, `key_mode()` and the keys are
R0007, and in a task they are E0511, as reading the input is.

## Recording

`vo run --record` holds what each call gave (the mode, the size, every key and which source each wait
chose), so `vo replay` shows the same screens without a terminal.
