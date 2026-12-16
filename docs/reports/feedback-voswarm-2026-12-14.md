# Feedback from the voswarm experiment (2026-12-14)

voswarm (`~/dev/priv/voswarm`) is a BitTorrent-like tracker and peer. An agent built it with vo 0.29.0 and
then 0.30.0, and wrote a retrospective at the end. Each item below is checked against 0.30.0.

## Done or drafted

- [x] Long-running TCP programs, and a clean stop at SIGTERM: spec 120 (0.30.0).
- [x] Reading part of a file: spec 119, `fs.read_at` (0.30.0).
- [x] Big-endian integer helpers: spec 118 (0.30.0).
- [x] Waiting on many connections at once: spec 121, `tcp.wait` (0.31.0).
- [x] Dialed and accepted connections in one list: spec 122 (0.31.0; `tcp.Conn` only). voswarm's `Sock` variant and its wrappers
      (about 30 lines) go away with it.
- [x] Replacing a file from a file on disk: spec 123, `fs.replace_file` (0.31.0).

## Done after the retrospective (not released yet)

- [x] **W0702 counted tests.** Tests next to their code, which W0705 asks for, pushed a file over 400 lines.
      Spec 127: only code outside tests and properties counts against 400, and the whole file is capped at
      800, the limit for `tests/`.
- [x] **`==` on a variant wasn't shown in the docs.** voswarm listed all 11 `TcpError` cases to tell a
      timeout apart, though `e == tcp.TcpError.timed_out` already worked. `TcpError`'s doc now says so, with
      two examples. The reference already says variants compare with `==` and has no budget left for an
      example.
- [x] **The test clock moves on every read.** Under `vo test`, `now_ms()` returns 0, 1, 2, ..., so timing
      edges depend on how often code reads the clock. The site's determinism guide now says to cross an edge
      with `time.advance` and compare with `>=`. The `--clock-ms` row of `vo test` says "one more on each
      reading". The reference already said so.
- [x] **`vo fmt --check FILE` checks only that file**, while `vo check FILE` follows imports. The site's
      `vo fmt` page now says so and recommends `vo fmt --check .` or `src`.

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
