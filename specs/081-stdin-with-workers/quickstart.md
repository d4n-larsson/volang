# Quickstart: validating stdin with workers

Prerequisites: `make` (builds `build/vo`).

## A line and a polling worker

`poll.vo`: a worker emits `"tick N"` every 100 ms; the main loop prints each event.

```vo
import std.time;
import std.workers;

fn ticker(link: workers.Link[int, str]) uses clock {
    for i in 0..20 {
        time.sleep(100);
        if workers.emit(link, "tick " + str(i)) != ok() {
            return;
        }
    }
}

fn main() uses console, input, clock {
    let ws = new list[workers.Worker[int, str]];
    match workers.start_worker(ticker) {
        case ok(w) {
            push(ws, w);
        }
        case err(_) {
            print("no worker");
        }
    }
    var open = true;
    while open {
        match workers.receive_line_or_first(ws, workers.Wait.forever) {
            case ok(event) {
                match event {
                    case line(r) {
                        match r {
                            case ok(text) {
                                print("you: " + text);
                            }
                            case err(e) {
                                print("input: " + e);
                                set open = false;
                            }
                        }
                    }
                    case arrival(a) {
                        match a.message {
                            case ok(text) {
                                print(text);
                            }
                            case err(_) {
                            }
                        }
                    }
                }
            }
            case err(_) {
                set open = false;
            }
        }
    }
}
```

Run: `(sleep 0.25; echo hello; sleep 0.3; echo bye) | build/vo run poll.vo`

Expected: `tick 0`, `tick 1`, `you: hello`, `tick 2` … `tick 4`, `you: bye`, `input: eof`, in that
order, each printed as it happens.

## Ready input is deterministic

`printf 'a\nb\n' >in.txt; build/vo run poll.vo <in.txt` prints `you: a`, `you: b`, `input: eof` before any tick,
every run.

## Record and replay

`(sleep 0.25; echo hello) | build/vo run --record r.json poll.vo`, then `build/vo replay r.json`: the
same output, at once, without a terminal or workers.

## Suites

- `make quick AREA=workers`
- `python3 tests/workers.py`
- `python3 tests/ref_examples.py` (budget), `python3 tests/doc_conformance.py`
