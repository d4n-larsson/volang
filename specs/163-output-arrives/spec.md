# Feature Specification: what is printed arrives, or somebody is told

**Created**: 2027-01-01

**Status**: Implemented (2027-01-01), see [results.md](results.md)

**Input**: point 1 of the notes of the agent that built vofka with vo 0.49.0. Its consumer printed messages and then told the broker that they
were consumed, while they were still in vo's buffer of 64 KB. A kill at that time lost them for good. And `consume > /dev/full` told the
broker the same for messages that nobody got, and ended with status 0.

What was printed was written before `sleep`, `read_line`, `tcp.accept`, `tcp.wait` and a worker's message, each with a flush of its own. The
other waits had none: the reads of `std.tcp` and `std.udp`, connecting, HTTP requests, running a program.

## Decisions

- **D1. Before every wait for the network or another program**, in the one place where all network waits pass, so a new one cannot forget
  it. A read that finds its bytes already there writes nothing out: a program that prints each line it reads stays as fast.
- **D2. Before everything that tells somebody else**: a send over the network, an HTTP request, the start of a program. A flush before the
  wait alone would leave the case of the note: the commit is sent before the answer is waited for.
- **D3. Not before a file or a database is written.** That would be a system call for each, and most programs don't need the order. A
  program that does calls `flush_stdout`.
- **D4. `print` keeps its type.** A `result` from every `print` would be handled nowhere. The failure is kept: `bytes.flush_stdout()` returns
  it, once, and otherwise the program ends with T0009 and status 74. A status of its own that isn't 0 stays. The program goes on until it
  ends: a server must not stop because the disk of its log is full.
- **D5. Standard error is left as it is**: there is nowhere left to report to.
- **D6. An interrupted write and a full non-blocking pipe are not failures**: the write is done again, after waiting for room. Both lost output
  in silence. This was found while testing D4.

## Requirements

- **FR-001**: when a program is killed while it waits for the network or for a program it started, all it printed before has been written.
- **FR-002**: when a peer gets bytes the program sent, or a program it starts runs, all it printed before has been written.
- **FR-003**: `flush_stdout()` writes what was printed, and is an err exactly when a write to standard output failed since the last call. Its
  outcome is recorded and replayed. In a `std.workers` worker it is ok when the program has the output; in `vo test`, always.
- **FR-004**: a program, or a command of vo, whose output could not be written and that was not told ends with T0009 on standard error, and
  with 74 when it would have ended with 0.
- **FR-005**: nothing is lost through a non-blocking pipe.
- **FR-006**: the reference, the site, `vo explain` and the changelog say this, and the reference stays within its budget.
