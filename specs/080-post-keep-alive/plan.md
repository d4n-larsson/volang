# Implementation Plan: Kept connections for clients that only send POSTs

**Spec**: [spec.md](spec.md)

## Summary

`src/net.c`, `kept_take`: when the request is not a GET and the matching kept connection is not
proven, wait on it for POLLIN until 50 ms after its response (`since + PROBATION_MS`): readable means
the server closed it (or sent something unasked), so it is closed and skipped; still quiet means the
server keeps connections, and it is used (and proven when put back, as every reused connection is).

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | No API; programs that only POST get kept connections without doing anything. | Pass |
| II. Machine-readable feedback | No new message or code. | Pass |
| III. Determinism | Connection reuse is invisible to programs and recordings (the request text keeps its `Connection: close` line). | Pass |
| IV. Test-first | `tests/http_keep.py` failed on the old build with the new expectations. | Pass |
| V. Minimal surface | Reference unchanged. | Pass |
| VI. Backend services | Operate: webhook senders, API clients and anything that POSTs keep one connection per server instead of one per request (no handshake, no SYN drops at small backlogs). | Pass |

## Complexity Tracking

| Rejected | Why |
|---|---|
| Reuse any kept connection for any method | 44% of POSTs failed against a server that closes after each response (TCP acknowledges a request the server then drops; resending could carry it out twice). |
| Retry such POSTs on a new connection | Could carry a request out twice (bug sweep 2, finding 16). |
