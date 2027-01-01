# Results: std.window

## The reference's budget (T001)

`tests/ref_examples.py` counts words, so 15,200 tokens are 11,692 words. The reference had 11,691. These cuts freed 17:

| Was | Now | Words | Why nothing is lost |
|---|---|---|---|
| (built into `vo`), its items written | with its items written | 2 | '(built into `vo`)' dropped; the section title and `vo doc` say it |
| `pad_left`, `lines`, ... \| | `pad_left`, `lines` \| | 1 | '...' dropped; `vo doc` lists a module |
| `parse_hex`, ... \| | `parse_hex` \| | 1 | same |
| `group_by`, ... \| | `group_by` \| | 1 | same |
| \| `std.shared`: what workers share \| | \| `std.shared` \| | 3 | the library table says what it is |
| - Large inputs come in pieces: `each_line | - Large inputs: `each_line | 3 | 'come in pieces' dropped; 'per piece' follows |
| pure: the function cannot do any of these, so the same | pure: none of these, so the same | 4 | shorter |
| `on_get` (etc.), `on_upload` | `on_get`, `on_post`, `on_upload` | 0 | names the next one instead of '(etc.)' |
| neighbors and ranges of the ordered collections | neighbors and ranges of ordered collections | 1 | shorter |
| everything it does and everything its callees declare | everything it does and its callees declare | 1 | shorter |

The library row takes 12, the effect row 5 and the canonical order 1.

## Criteria

Measured 2027-01-01 on a 13th Gen Core i7-1355U, x86-64 build, against a private Xvfb.

| Criterion | Target | Result |
|---|---|---|
| SC-001 drawing equals plain vo | 1,000 inputs a function, three platforms | 1,000 each, 0 differences, on x86-64, ARM64 and RISC-V (the last two under qemu) |
| SC-002 processor time | at most 25% of a core | 17.2%, 17.2%, 17.3% in three runs (the C prototype: 19%) |
| SC-003 frames within 2 ms | 99% of 600 | 100%; 99% are within 0.18 ms |
| SC-004 events in the first `show` after they arrive | always | 500 of 500 |
| SC-005 replay | 20 sessions | 20 of 20, without a display |
| SC-006 broken server | 10,000 runs, nothing found | 10,000 under ASan and UBSan, 0 findings; about 4 in 10 got past the opening |
| SC-007 by hand on two desktops | one X11, one Wayland | X11: **met** (KDE). Wayland: **not tried** (T052) |

The reference is at 15,199 of 15,200 tokens by `tests/ref_examples.py`.

## What was run

- `tests/window.py`: 146 checks in 8 groups. All but `ends`, `fuzz` and `xvfb` also with a collection at every allocation (`frames` excepted), and
  `frames`, `keys`, `mouse` and `replay` on ARM64 and RISC-V. All but `xvfb` with the sanitizers.
- `make lint`, `make site`, `make gc-check` (1,876 cases at interval 64 and at interval 1, 0 failures).
- `make test`: everything passes except `spec_identity.py`, which fails on three programs of specs 164 and 165 (`annotations/option`, `option_bad`,
  `hole/effects_record`): the old build it compares with lacks `std.cli` and `value_or`, and W0602 now names `expect_ok`. None of it is this feature's, and it was left alone.

## What differs from the plan

- **The mouse's events carry a record.** A variant's case holds one value, so `mouse_moved(int, int)` cannot be written. They are `mouse_moved(Spot)`,
  `mouse_down(Click)` and `mouse_up(Click)`. The spec is corrected.
- **XKEYBOARD's own events are needed.** A client that uses the extension is not told by `MappingNotify` when the layout changes while the window is open:
  `å` came as `[` in the first test against Xvfb. The window now asks for `NewKeyboardNotify` and `MapNotify`.
- **`ClearArea` after a resize.** A frame already on its way is drawn at its old place after the server has cleared the window.
- **`is_down` with `f(0)` or `other(-1)` is R0012** too, since those keys never come either.
- **A `--timeout` closes the window before it is reported.** A server in the same process goes on after it, and half a request could have been sent
  (found in the review, T047).
- **No case for a scope on `window`.** The checker accepts a scope on every effect without scopes (`clock("x")` too) and says nothing. That is older than this.
- `tests/run.sh` unsets `DISPLAY`, so no golden case can open a window on the desktop of whoever runs it.

## Limits kept

Named in `ponytail:` comments in `src/window.c`: the older keysyms of Greek, Cyrillic and Central European letters are `other`; only the first of several
separate screens is used; without XKEYBOARD a held key repeats.

## By hand (T052, SC-007), not finished

| Desktop | Seen |
|---|---|
| KDE on X11 (Xorg), 2027-01-01 | The user ran the spec's example twice and reported that all of it worked: holding the arrow moves the square evenly and letting go stops it, switching window stops it, a larger window scales in whole steps with black around, closing ends the program, and Ctrl-C removes the window |
| Wayland with XWayland | not tried |
