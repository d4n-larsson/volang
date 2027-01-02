# Results

2027-01-02, x86-64 build.

- **SC-001**: 200 random moments with SIGINT and 200 with SIGTERM, each with `--record` and `--profile`: every one ended by the signal, with a profile,
  and replayed with status 130 or 143 and the same output (`tests/interrupted.py --count 200`, 494 checks at the time, 0 failures, 2 minutes). `make test` runs it
  with 20 of each.
- **SC-002**: a run without the options has no handler for either signal (`SigCgt` in `/proc`).
- Stopped while it computes, sleeps, reads a line, accepts a connection, waits for a child, waits for a worker, is in the terminal's key mode, and shows
  frames in a window: each within a second, with the files complete. All but the first two also replayed.

## Found on the way

- **What was waited for when the signal came was recorded as `denied`**, and the replay was then R0010. That record is for what R0010 stopped. It is now left out.
  A time limit (R0009) in the same place still writes it.
- **Ending the workers was recorded** as an answer that the program had never asked for. The files are now completed before the workers and children are
  ended.
- **The path of somebody else's recording is now printed**, so its control bytes are escaped (spec 013, L7). Without that, a recording could have sent escape
  sequences to the terminal. Found when the golden case of spec 013, C5 changed its wording.
- **A signal that the run was started with ignored** (Ctrl-C, for a script's background job) ended it, since the handler took the place of the
  ignoring. It stays ignored now.

## Limits kept

- **A replay can print a little more than the run did**: it goes on to the last recorded input, and the signal may have come before the program had printed what it
  made of it.
- **Standard output that nobody reads** (a full pipe): the run waits to write it, as at any end. The second signal ends it.
- The `ponytail:` comment in `src/serve.c`: a signal in the instant between looking at the deadline and beginning an endless wait is not seen by that wait.
