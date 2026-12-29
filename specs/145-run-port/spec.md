# Feature Specification: another port at start-up

**Created**: 2026-12-29

**Status**: Implemented, see [results.md](results.md)

**Input**: the agent that built the game `spy_vs_spy`: "The port is part of the declared effect, `serve("8095")`.
Every test server on another port meant copying the source, editing the constant, updating `vo.effects` and
rebuilding." It asked for an option like `--workers`.

What exists: a `vo test` can serve on a free port (`tcp.listen("0")` and `tcp.serve_address`, spec 097). What is
missing is running the program itself, unchanged, on another port: two copies beside each other, a browser
test, or a machine where the port is taken.

## Decisions for review

- **D1. `vo run --port N FILE`**, and `--vo-port N` for a built executable, as `--workers` has both. N is 1 to
  65535.
- **D2. Only the port changes, never the interface.** `"8095"` stays on this machine and `"0.0.0.0:8095"` stays on
  all interfaces. `--port 0.0.0.0:9000` is a usage error. So `vo.effects` still tells a reviewer who can reach the
  program; the port in it becomes the default.
- **D3. The person who starts the program decides, not the program.** The program cannot read or set the option.
  The grant is checked against the address as written, so nothing in the source or in `vo.effects` changes.
- **D4. It applies to the HTTP server**: `http.serve`, `serve_workers`, `web.serve_app` and the others that take an
  address, with or without TLS. `tcp.listen` and `udp` keep their ports: a program may open several, and one number
  cannot say which. A server on `tcp.serve_address(l)` keeps the listener's port.
- **D5. A note on stderr says the port in use** (`note: serving on port 9000 (--port) instead of 8095`), since the
  program may print the declared one. With an option that had no effect, a note says that, as `--workers` does.
- **D6. Not an environment variable.** `serve` with a port from `env` already works for a program that wants it, and
  the declaration then honestly says "any address".

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Two copies beside each other (Priority: P1)

1. **Given** a program that serves on `"8095"`, **when** it runs with `--port 9000`, **then** it answers on
   127.0.0.1:9000 and nothing listens on 8095.
2. **Given** a copy already running on 8095, **when** a second starts with `--port 9000`, **then** both answer.
3. **Given** the program built with `vo build`, **when** it starts with `--vo-port 9000`, **then** the same holds.
4. **Given** any of these, **then** `vo check` and `vo.effects` are as before.

### Edge Cases

- **The port is taken**: the ordinary error, naming the port that was tried.
- **`--port 0`**, a word, or more than 65535: a usage error (T0001).
- **`--port` with `check`, `test` or `replay`**: a usage error, as for `--workers`.
- **`--record`**: the recording holds the declared address, so it replays without the option.
- **A server in a `std.workers` worker** keeps its own port: with the program's, the two would want the same one.
- **A program that serves twice, one server after the other**: both use the port.

## Requirements *(mandatory)*

- **FR-001**: D1 to D5, with a step case for each scenario and edge case.
- **FR-002**: The grant check uses the declared address, and a test shows that `--port` cannot widen the interface.
- **FR-003**: The option is in `vo run`'s and `vo build`'s pages, in the MCP server's `run` tool and in
  `docs/security.md`. The reference is at 15,197 of 15,200 tokens: its words are paid for by shortening others.

## Success Criteria *(mandatory)*

- **SC-001**: `spy_vs_spy` runs on 8095 and on another port at the same time, from the same unchanged source.
- **SC-002**: `make test` passes.

## Assumptions

- Changing the interface at start-up is out of scope. It decides who can reach the program, so it belongs in the
  declaration a reviewer reads.
