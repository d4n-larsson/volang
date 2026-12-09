# Results: Waiting on standard input and workers at once

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

`std.workers.receive_line_or_first(ws, wait)` gives a `LineOrArrival[Out]`: `line(result[str])`, what
`read_line` gives, or `arrival(Arrival[Out])`, what `receive_first` gives. It is vo over one new internal
operation, `__worker(8, ws, wait)`, which only waits (stdin polled with the workers' pipes) and says
which source is ready; the line or the message is then read, recorded and replayed by `read_line` and
`receive_first` as before. About 90 lines of C (`src/workers.c`, `src/rt_io.c`) and 40 of vo.

## Measured

| Criterion | Result |
|---|---|
| SC-001 order and latency | `tests/workers.py` `input/order-and-latency`: ticks every 100 ms, lines written at 250 and 550 ms, input closed at 750 ms: the 16 lines in the expected order, each line and the end printed within 20 ms of being written (x86-64). ARM64 and RISC-V under qemu: the order of the lines and each once (timing there is qemu's). `input/partial-line`: `hel` then `lo\n` 300 ms later prints `you: hello` once, after the second write, ticks in between. |
| SC-002 replay | 100 recordings of lines written at random times racing a worker's ticks every 20 ms: 47 different outputs, each replayed to its own stdout, stderr and status (10 of 10 under qemu, 9 and 10 different outputs). |
| SC-003 idle CPU | 2 s of waiting against 0 ms: between -0.4 and 3.0 ms of CPU difference over runs (noise; the wait is one `ppoll`). |
| SC-004 volume | 100,000 lines: 0.03–0.04 s through the wait with an idle worker, 0.02–0.03 s with `read_line` (x86-64); 0.23 / 0.16 s on ARM64 and 0.26 / 0.18 s on RISC-V under qemu. |
| SC-005 | Reference 15,174 of 15,200 tokens (+3: the `std.workers` row); 526 doc examples, 0 failures; the guide section's example checked; `make test` passed (1,609 and 310 golden cases, 39 workers checks); the workers cases on ARM64 and RISC-V (28 of 28 each); the workers cases under the instrumented build and under GC stress at interval 1. |

## Golden cases

`tests/cases/workers/`: `line_first`, `line_types`, `line_wait` (R0007 for a negative wait),
`line_timeout` (R0009), `line_mixed`, `line_end_once`, `line_rest`, `line_rest_bytes`, `line_in_worker`
(R0007), `line_task` (E0511), `line_effect` (E0501); step cases `tests/cases/workers/line_replay/` and
`tests/cases/trace/line_wait/`; `tests/cases/test/line_wait`. `tests/workers.py` group `input` (7
checks). No existing golden case changed.

## Decided while implementing

- **`LineOrArrival`, not `Event`**: `std.security` exports `Event`, and `tests/doc_conformance.py`'s
  probes resolved the bare name to `workers.Event` (five failures). Research R1 records it.
- **No header line in `std/workers.vo`**: any line above the existing items moves every line number in
  the existing golden traces that pass through the module. The new items are at the end of the file.
- **A payload inside a generic variant's case is not inferred**: `ok(LineOrArrival.line(err("eof")))`
  is E0307; the examples bind `let eof: result[str] = err("eof");` first. Programs match on the value
  rather than build it, so this was left as is.
- **A replay that meets the new event where the recording has another** reports R0014 naming both
  (`wait` and `first`), checked by hand.

## Found, not changed

`read_line` is refused only in a std.workers worker (R0007) and a task (E0511). A request worker or a
server's background function may `uses input`; each reads the inherited fd 0 with its own copy of the
program's buffer, so request workers reading at once can split the input. The new wait behaves the
same there (FR-012 as amended); the background function case is checked (`input/background`).

## Files changed outside the plan's list

- `.specify/memory/constitution.md`: 1.8.0, the reference budget is 15,200 tokens (what the tooling
  already used), decided before implementing.
- `tests/cases/test/line_wait.*`, `tests/cases/trace/line_wait/`: added by the analysis, as tasks.
