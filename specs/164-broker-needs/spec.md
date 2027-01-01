# Feature Specification: what a broker missed

**Created**: 2027-01-01

**Status**: Implemented (2027-01-01), see [results.md](results.md)

**Input**: points 3, 4, 6, 7, 11 and 15 of the notes of the agent that built vofka (a small Kafka) with vo 0.49.0. Each had a way out in
the program that cost lines, memory or an exact answer.

## Decisions

- **D1. `truncate_file` never makes a file longer.** The system call fills up with zeros. With a wrong size that would damage a log in silence. The
  name has `_file` because `std.text` has a `truncate`.
- **D2. `sync` is a function of its own, not a setting of the writes.** What costs is the disk, once per call, and a log wants it once for
  many appends. It takes a directory too, where the names are.
- **D3. `write_some` answers 0 when nothing fit, not an error.** The connection is whole, and the caller goes on with the others.
- **D4. Over TLS it sends one record at most, and begins only when the socket has room.** A record that is begun must be finished before
  anything else is sent. When one still gets stuck until the limit, the connection ends with `timed_out`.
- **D5. `wait_any` beside `wait`.** A new field in `Ready` would break programs that build one in a test.
- **D6. The clock that goes forward is the test's clock in a test**, and moves as `now_ms` does. Two names for two units: a number of
  microseconds from a function called `elapsed` would be taken for milliseconds.
- **D7. A line over the limit is skipped to its end**, without being held in memory, so the program can report it and go on.
- **D8. Limits on an `Option` are its value's**, in the same places as on a plain field. `@default` and `@header` stay as they are.

## Not done

- **A limit of 0 means ten minutes** (point 8). Another meaning would change programs that use it on purpose.
- **`expect_ok(r)`** (point 13): spec 156 (D2) chose against it. Open.
- **`void` for a type parameter, shadowing, the errors after E0343, a file for `--mutate`** (points 9, 10, 14 and part of 15): each is a change of its own.

## Requirements

- **FR-001**: `fs.truncate_file(path, size)` leaves the first `size` bytes of a regular file. A size past the end or below 0 is an err and changes nothing.
  `fs.sync(path)` returns when the file or directory is on its disk. Both need `file.write`, keep to its scopes and are recorded.
- **FR-002**: `tcp.write_some` sends a first part of the data and returns its length; the parts it reports, in order, are what the peer gets. It returns
  `ok(0)` when the connection took nothing within the limit. A test's recording holds the bytes, other recordings the count.
- **FR-003**: `tcp.wait_any` also returns the connections that take bytes or are closed. `tcp.wait` is as before, and old recordings of it replay.
- **FR-004**: `time.elapsed_ms()` and `elapsed_us()` never go back while the program and its workers run. They need `clock`.
- **FR-005**: `bytes.read_stdin_line(limit)` gives the bytes before the next line end, or an err for a longer line, whose rest is skipped.
- **FR-006**: `@range`, `@size` and `@pattern` on an `Option` field hold for its value when there is one. E0329 when they do not fit what it holds.
- **FR-007**: `vo test --mutate` writes each survivor out before it tries the next change.
- **FR-008**: the reference, the site and the changelog say this, and the reference stays within its budget.
