# Results: another port at start-up (2026-12-29)

`--port` replaces the port in `rt_serve_listen` (`src/serve.c`), where every HTTP serve function opens its socket, after
`io_serve_listen` has checked the declared address against the grant and before a recording is written with it. A
`std.workers` worker starts with the option cleared.

| | Result | How it was checked |
|---|---|---|
| FR-001, FR-002 | met | `tests/cases/serve/port_option`, with a program refused for its interface that `--port` does not help |
| FR-003 | met | the pages, `tests/mcp.py`, `docs/security.md`; the reference stays within its 15,200 tokens |
| SC-001 | met | a copy of `spy_vs_spy`, unchanged, on two other ports at once; both gave its page |

TLS was tried by hand (`http.tls` on another port answered over HTTPS); no case covers it. It takes the same path.

The game prints "Double Blind is on http://localhost:8095" whatever the port. The note on stderr gives the right one (D5).
