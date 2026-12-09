# Quickstart: validating terminal input

Prerequisites: `make` (builds `build/vo`); a real terminal for the manual check; Python 3 for the
automated ones.

## By hand: an operator console sketch

`console.vo`: key mode; a worker emits a tick every second; the loop redraws a status line on each
tick and resize, prints the name of each key, and leaves on `q` or Escape (calling `line_mode()`).

Run `build/vo run console.vo` in a terminal:

- typed keys are not echoed; arrows print `up`, `down`, ...; `é` prints `text é`; Ctrl-A prints
  `ctrl a`;
- resizing the window prints the new size;
- `q` ends it; the shell echoes again.
- Run it again and press Ctrl-C, then Ctrl-Z and `fg`: the shell is usable each time; after `fg` the
  screen is redrawn.

## Without a terminal

`printf 'a\033[A\001' | build/vo run console.vo`: `key_mode()` says `not a terminal`; the keys are read
and named all the same (`text a`, `up`, `ctrl a`), then `input_ended`.

## Record and replay

In a terminal: `build/vo run --record r.jsonl console.vo`, press a few keys, `q`. Then
`build/vo replay r.jsonl`: the same output, without touching the terminal.

## Suites

- `make quick AREA=terminal`
- `python3 tests/terminal.py`
- `python3 tests/ref_examples.py` (budget), `python3 tests/doc_conformance.py`
