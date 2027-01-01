# Feature Specification: budgets, clocks and stops that say what is true

**Created**: 2027-01-01

**Status**: Implemented (2027-01-01), see [results.md](results.md)

**Input**: points 2, 5 and 12 of the notes of the agent that built vofka (a simplified Kafka) with vo 0.49.0. Three things said something
that was not so:

1. A budget in `vo.spec` named the effects of a requirement's functions, and a function passed in could have any other. The agent used that:
   a client that wants to know about Ctrl-C must ask `http.stopping()`, which needs `serve`, and the client's budget has no `serve`.
2. Under `vo test`, a `tcp.wait` of 250 ms took 250 ms and moved `now_ms()` by 1. A loop with a deadline would turn for a very long time.
3. The reference said that `keys` works on an `ordered_set`. It was E0301.

## Decisions

- **D1. A budget also holds for what is passed in.** This reverses spec 064, US3/AC6 ("what the caller passes in under `E` is the
  caller's"). A reader of `vo.spec` takes the budget as what the requirement's code can do, and the code runs what it is given. The
  error is E0514 at the call that passes the effect, where the choice is made, with a note at the annotated function.
- **D2. It follows functions in between.** When `twice[H](f)` passes `f` on to the annotated `client`, the call of `twice` is checked.
  Otherwise one helper would be the way around. A generic function used as a value (`let f = client;`) is not followed.
- **D3. Tests may pass anything**, as budgets don't apply to them (064, AC7).
- **D4. `std.time.stop_requested()`, which needs `clock`.** D1 alone would leave a client no honest way to ask. That the program is asked to stop is
  a fact that comes with time, as `now_ms()` is, and `sleep` is the wait it ends. It has the same answer as `http.stopping()`, whose effect
  stays: with another one, programs that declare `serve` for it would get W0501. No second `scripted_stopping`. Another name, as no two std modules
  export the same one (spec 056).
- **D5. The stop ends a waiting `read_line` too**, with `err("eof")`. A command line program is often there when Ctrl-C comes, and once it had
  asked, the signal did nothing at all there. Half a line is no line. A program that reads all of its input is ended by the signal: part
  of it would pass for all of it.
- **D6. A wait whose limit passes moves a fixed clock on by that limit**, as `sleep` does: std.tcp, std.udp, HTTP requests, std.workers. Not by
  what it really took, which differs from run to run. A wait that ends before its limit moves nothing, for the same reason.
- **D7. `keys` of an `ordered_set` gives its elements as a list.** The runtime could do it already, and the agent needed it.

## Requirements

- **FR-001**: a call outside the tests that binds an effect parameter of a budgeted function to an effect outside the budget is E0514, also
  through functions that pass it on.
- **FR-002**: `time.stop_requested()` is false until the first SIGTERM or SIGINT and true from then on, in a program that declares `clock` only.
- **FR-003**: after that question, the signal ends a waiting `read_line` with `err("eof")`, and a program in `read_stdin` with the signal.
- **FR-004**: each wait with a time limit moves a fixed clock by exactly its limit when that passes, and by nothing when it does not. In a
  worker it moves the worker's own clock. `vo replay` moves nothing.
- **FR-005**: `keys(s)` of an `ordered_set[T]` is a `list[T]`, in the order of the set.
- **FR-006**: the reference, the site, `vo explain` and the changelog say this, and the reference stays within its budget.

## Left as it is

A budget on `client` does not hold for its parts, such as `client/consume`; each part has its own budget or none.
