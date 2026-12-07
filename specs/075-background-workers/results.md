# Results: workers started by a server's background function

- `tests/cases/serve_workers_steps/background_workers`: two workers started by the background function
  answer its messages (42, 100, 8), the one that calls `exit(0)` reads as ended, the server stops with
  status 0 and `no-children` finds 0 processes left. Before the change: R0007 and `background_ended` logs.
- `tests/cases/workers/nested`, `nested_task`: a worker and a task still stop with R0007 (new wording).
- Under the instrumented build (ASan, UBSan) the case runs clean.
