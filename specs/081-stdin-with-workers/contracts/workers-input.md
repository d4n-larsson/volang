# Contract: std.workers additions

```vo
# What `receive_line_or_first` gives.
#     let hi: result[str] = ok("hi"); let e: LineOrArrival[int] = LineOrArrival.line(hi); e == LineOrArrival.line(hi) is true
export variant LineOrArrival[Out] {
    # A line of standard input, as `read_line` gives it: `err("eof")` once, at the end.
    line(result[str]);
    # A worker's message, end or failure, as `receive_first` gives it.
    arrival(Arrival[Out]);
}

# The next line of standard input or the first arrival from the workers, whichever comes first; a line
# waiting comes before a waiting message. After `line(err("eof"))` the input is no longer waited on.
# `err(timed_out)` when the limit passes; `err(ended)` when the input and every worker have ended.
# A partial line (no line end yet) is not a line. R0007 in a worker.
#     let ws: list[Worker[int, str]] = []; let eof: result[str] = err("eof"); receive_line_or_first(ws, Wait.forever) == ok(LineOrArrival.line(eof)) is true
export fn receive_line_or_first[In, Out](ws: list[Worker[In, Out]], wait: Wait) -> result[LineOrArrival[Out], WorkerError] uses input
```

(The doc example runs with standard input at its end, as every doc example does.)

## Reference

The `std.workers` row lists `receive_line_or_first` after `receive_first`.

## Recording format

One new `EVK_WORKER` event name, `wait`, whose value is one 8-byte word (0 timed out, 1 input, 2
workers). Recordings made before this change hold no such event and replay as before.
