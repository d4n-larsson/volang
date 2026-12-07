# Feature Specification: Workers started by a server's background function

**Feature Branch**: `075-background-workers`

**Created**: 2026-12-07

**Status**: Implemented (2026-12-07; not released)

**Input**: found building a webhook relay in vo (an agent-written service: signed webhooks in, signed
deliveries out, retries with backoff). The natural shape is `serve_app_background`: request workers
accept events, and the background function dispatches deliveries. Delivery needs many attempts at a
time, each independent of the others (a slow subscriber must not hold up the rest), which is what
`std.workers` gives. But `start_worker` in the background process stopped with R0007 ("not in a worker,
a task or a serving worker"), and `concurrent_map` over a batch waits for the batch's slowest. The relay
had to start its workers from `main` before serving and make them coordinate through the database:
claim rows, poll for work, write each claim and each outcome as its own commit.

## User Scenarios & Testing

### User Story 1 - A pool of workers beside the requests (Priority: P1)

A service's background function starts workers, hands each a piece of slow work (an HTTP call), and
takes their answers as they arrive with `receive_first`. Request workers are unaffected. When the
server stops, the workers end with the background process; nothing is left running.

**Independent Test**: `tests/cases/serve_workers_steps/background_workers`: the background function
starts two workers, exchanges messages with them (one of them calls `exit`), the server is stopped, and
no process is left.

**Acceptance Scenarios**:

1. **Given** a server with a background function, **When** the function calls `start_worker`, **Then**
   it gets a worker as `main` would, and `tell`, `receive`, `receive_first` and `stop_worker` work on it.
2. **Given** such workers, **When** the server stops (with or without a teardown), **Then** every worker
   ends with the background process.
3. **Given** a worker the background started, **When** it calls `exit(0)` or fails, **Then** the
   background gets `ended` or `failed`, as a program gets them from its own workers.
4. **Given** a request worker, a `concurrent_map` task (also one inside the background function) or a
   worker, **When** it calls `start_worker`, **Then** it still stops with R0007.

### Edge Cases

- The background function returns or fails and the server starts it again: its workers ended with the
  previous process (they die with their parent); the new run starts its own.
- A worker started by the background is not part of the server: `http.stopping()` is false in it, as in
  any program's worker, and it holds none of the server's descriptors' roles.
- `vo replay` does not run the background function (spec 070 R10), so its workers are not replayed.

## Requirements

- **FR-001**: `start_worker` is allowed in a server's background process itself (not in a task inside it).
- **FR-002**: Workers started there end when the background process ends, however it ends.
- **FR-003**: In such a worker, the server's socket pair, teardown and stop are not its own, and it is
  not a task: its exit and its errors are a worker's.
- **FR-004**: The R0007 message names the allowed places: the program itself or a server's background
  function.
