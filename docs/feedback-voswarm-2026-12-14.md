# Feedback from the voswarm experiment (2026-12-14)

voswarm (`~/dev/priv/voswarm`) is a BitTorrent-like tracker and peer. An agent built it with vo 0.29.0 and
then 0.30.0, and wrote a retrospective at the end. Each item below is checked against 0.30.0.

## Done or drafted

- [x] Long-running TCP programs, and a clean stop at SIGTERM: spec 120 (0.30.0).
- [x] Reading part of a file: spec 119, `fs.read_at` (0.30.0).
- [x] Big-endian integer helpers: spec 118 (0.30.0).
- [x] Waiting on many connections at once: spec 121, `tcp.wait` (implemented, not released).
- [x] Dialed and accepted connections in one list: spec 122 (implemented, not released; `tcp.Conn` only). voswarm's `Sock` variant and its wrappers
      (about 30 lines) go away with it.
- [x] Replacing a file from a file on disk: spec 123, `fs.replace_file` (implemented, not released).

## Todo

- [ ] **W0702 counts tests.** `rule_file_size` (`src/check_structure.c`) counts every code line, `test`
      and `prop` blocks included, so tests next to their code (which W0705 asks for) push a file over 400.
      Proposal: only code outside tests and properties counts against 400, and the whole file is capped at
      800, the limit for tests/. Needs a small spec.
- [ ] **`==` on a variant isn't shown in the docs.** voswarm listed all 11 `TcpError` cases to tell a
      timeout apart. `e == tcp.TcpError.timed_out` already works. Add an example line to `TcpError`'s
      doc comment, and one to the reference's `match` or variant section if the budget allows.
- [ ] **The test clock moves on every read.** Under `vo test`, `now_ms()` returns 0, 1, 2, ... so timing
      edges depend on how often code reads the clock. Only one line of the reference says so. Add it to
      `now_ms`'s doc and to the site's testing guide.
- [ ] **`vo fmt --check FILE` checks only that file**, while `vo check FILE` follows imports. Say this in
      the `fmt` docs, and recommend `vo fmt --check src`.

## Decided against (deliberate behaviour)

- Ignoring a result takes a `match`. The retrospective also counts "results can't be ignored" as a
  strength. The shortest form today is `match f() { case ok(_), err(_) { } }`.
- `has` and `all` can't be local names, and `import std.text` takes the name `text`. Both errors suggest
  a fix.
- `repeat` lives in std.text, not among the builtins.
- Reading keys needs `input`. The voswarm kit's grant leaves it out on purpose, and its SPEC.md asks
  for no UI.

## For the experiment kits, not vo

- The load step prints throughput and memory but has no pass mark. Set one (for example 50 MiB/s and
  200 MiB on an idle machine), or say the numbers are only reported.
- Don't change a kit's SPEC.md while an agent is working on it. If a change can't wait, say so in a
  message to the agent.
- Say which effect `tcp.listen` needs (`serve`) next to the grant, since `serve` reads as HTTP-only.
