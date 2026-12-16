# Feature Specification: vo spec status from results already recorded

**Feature Branch**: `108-spec-status-results`

**Created**: 2026-12-11

**Status**: Implemented (2026-12-11; not released)

**Input**: finding 7 of `docs/reports/feedback-kvitter-2026-12-11.md`. `vo spec status ENTRY` runs the tests naming
each requirement, which in kvitter is all 160 of them. `make test` runs the vo tests, and `make accept`
runs `vo spec status` at its end to fail on a requirement proven nowhere: the same tests again, 3.6 of the
5.4 minutes of the browser tests. kvitter proposed `vo test --record FILE` and `vo spec status --from FILE`,
failing when the program changed (by hash).

Review (2026-12-11):
- **`--results FILE` on both commands.** `--record` already means recordings of a test's inputs
  (spec 054), so one option name, `--results`, says what the file is: `vo test --results FILE` writes it,
  `vo spec status --results FILE` reads it instead of running.
- **The file:** a first line with the program's fingerprint (the one recordings carry: FNV-1a over the
  program files' paths and texts, `tests/` included), then a line per test that ran, its identifier and
  status, as `--json` writes them.
- **T0017 (new)** when the fingerprint differs, when a test the status needs has no line (a run with
  `--filter` or `--test`), or when the file cannot be read. `vo.spec` is not a program file: requirements
  may change between the two runs, as they are read from it each time.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - One test run for the tests and the requirements (Priority: P1)

**Independent Test**: `tests/cases/test_steps/results`: `vo test --results r.jsonl` writes the file;
`vo spec status --results r.jsonl` gives the same report as running, in text and JSON; a requirement added
to `vo.spec` shows as unproven; a changed program, and a missing file, are T0017; `--results` with
`vo run` is T0001.
