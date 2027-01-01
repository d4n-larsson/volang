---

description: "Task list for vo-lang spec 167: std.window"
---

# Tasks: std.window, a window, a canvas and keys for 2D games

**Input**: design documents in `specs/167-window/`

**Prerequisites**: plan.md, spec.md, research.md (R1–R13), data-model.md, contracts/, quickstart.md

**Tests**: required (constitution IV). In each story they land first and fail before the code is written.

**Organization**: by user story. Story 1 stands alone. Stories 2, 3 and 4 build on each other in that order, because they share one connection.

## Conventions

- **Paths** are from the repository root. `contracts/` and `research.md` are those of `specs/167-window/`.
- **After a task that changes `src/` or `std/`**: `make quick AREA=window`. **At each checkpoint**: `make test`, once. Never two suites at once.
- **Golden files**: a case is `NAME.vo`, `.cmd`, `.code` and `.out`, as `tests/cases/library/matrix_basics.*`.
- **C rules**: freestanding, no warnings, no undefined behavior. Root every collected value across an allocation (`GC_ROOT`), call `POLL` in
  loops over pixels, and use no 128-bit division and no floating point.
- **[P]**: other files than its neighbours, and nothing unfinished needed.
- **Commits**: when the user asks.

---

## Phase 1: Setup

- [X] T001 Find the cuts in `docs/reference.md` that pay for this feature: a library row, an effect row and the word `window` in the canonical order,
  about 40 tokens. Shorten existing rows without losing a fact, after running `make` so that `python3 tests/ref_examples.py` compares current
  files. Write each cut and the count it frees in `specs/167-window/results.md` (new). **If 40 tokens cannot be found, stop and ask the user.**
- [X] T002 [P] Vendor the font: `third_party/misc-fixed/6x10.bdf` from a released version of X.Org's `font-misc-misc`, unmodified, with
  `third_party/misc-fixed/VENDOR.md` in the form of `third_party/stb/VENDOR.md` (version, archive SHA-256, kept files, license text). If the
  license text is not a dedication to the public domain or a permissive license, stop (research R9).
- [X] T003 Write `tools/window_font.py`, which makes `src/window_font.c` from `third_party/misc-fixed/6x10.bdf`: a `const unsigned char` table of 191
  glyphs (32–126, then 160–255), 10 bytes each, the left pixel in the highest bit. Running it again gives the same file. Commit the made file, as
  `src/text_width_table.c` is. (Needs T002.)
- [X] T004 [P] Add the area `window` to `tools/quick.sh`, in the four places that `matrix` and `image` have: cases `library window effects doc`; scripts
  `ref_examples.py doc_conformance.py std_names.py window.py`; files `src/canvas.c src/window.c src/window_font.c std/window.vo tests/window*.py`.

---

## Phase 2: Foundational

**Purpose**: an empty module that loads, so that each story adds only its own part. No public item yet.

- [X] T005 Add the builtin `__canvas` (id 171) without an effect: `B_CANVAS` and `B_LAST` in `src/vo.h`; the name and the loose typing beside `B_MATRIX` in
  `src/check_expr.c`; `BU_CANVAS`, `BUILTINS_NOT_REPEATED`, the static assertions and the dispatch in `src/rt_call.c`; no entry in
  `builtin_effects`. It must not be in `BUILTINS_REPEATED` (research R1). `long canvas_op(long op, long a, long b, Node *call)` goes in a new
  `src/canvas.c` and raises R0007 "Internal" for an unknown op, as `matrix_op` does.
- [X] T006 Create `std/window.vo` with its module comment (what it is, a program of ten lines, that drawing has no effect and the window does). Add it to
  `STD_FILES` in `Makefile` and to `doc_modules` in `src/doc.c`. Add its library row to `docs/reference.md` with the cuts of T001. Update the
  golden files that list modules or hold std's fingerprint, and check in the diff that nothing else changed in them.

**Checkpoint**: `make test` passes, and `import std.window;` checks.

---

## Phase 3: User Story 1 - Draw and test without a display (Priority: P1) 🎯 MVP

**Goal**: a canvas that vo code draws on, reads, loads from a PNG or JPEG and writes as a PNG.

**Independent test**: `tests/run.sh` on `tests/cases/library/window_*`, with `DISPLAY` unset.

### Tests first

- [X] T007 [P] [US1] `tests/cases/library/window_canvas.vo`: `new_canvas` is opaque black; `rgb`; `fill` writes its color as it is, alpha too; `fill_rect` with
  alpha 0, 1, 127, 128, 254 and 255; a width or height of 0 or less; colors above 32 bits use the low 32; `c.pixels[y * c.width + x]` read and set.
- [X] T008 [P] [US1] `tests/cases/library/window_sprites.vo`: `draw` and `draw_part` inside, over each edge and corner, wholly outside, at the smallest and
  largest `int`; part of the rectangle outside the sheet; alpha 0 leaves the canvas; a canvas drawn onto itself, also through a second
  `Canvas` record that holds the same list.
- [X] T009 [P] [US1] `tests/cases/library/window_lines_text.vo`: lines in all eight directions, one pixel, ties, ends at ±1,000,000; text with `å`, `ä`, `ö`, a box for
  `€`, `\n`, scales 1, 3 and 64, text that starts left of the canvas. Print small canvases as rows of `#` and `.` so a reviewer can see them.
- [X] T010 [P] [US1] `tests/cases/library/window_picture.vo` with images from `tests/cases/image/files`: an RGB PNG, one with transparency, a JPEG with an EXIF
  orientation; `picture(to_png(c))` equals `c`, also with color under alpha 0; the errs for a GIF, a cut-off PNG and a side over 4096; the SHA-256
  of one `to_png`, so that the platforms are compared.
- [X] T011 [P] [US1] `tests/cases/library/window_misuse_*.vo`, one per R0012 in the canvas table of `contracts/std-window.md`: sides 0 and 4097, a canvas whose
  `pixels` is too short, `rgb(256, 0, 0)`, a line coordinate of 1,000,001, text scales 0 and 65.
- [X] T012 [P] [US1] `tests/cases/library/window_reference.vo`: a plain vo version of every drawing function, written from the contract and not from the C, and a
  `prop` for each that compares all pixels on canvases of 1 to 24 pixels a side with coordinates around and far outside them. Add `tests/window_seeds.py`,
  after `tests/matrix_seeds.py`, which runs it with seeds 1 to 10 (SC-001: 1,000 inputs each).

### Implementation

- [X] T013 [US1] In `std/window.vo`: `Canvas`, the private records `Box`, `Line`, `Blit` and `Words` with the field order of `data-model.md`, `valid(c)` ("both sides
  are 1 to 4096 and `len(pixels) == width * height`"), and `new_canvas`, `rgb`, `fill` and `fill_rect` with their `requires`.
- [X] T014 [US1] In `src/canvas.c`: a function that reads a `Canvas` by position and checks it again before memory is touched; the blend of FR-003,
  `(s * a + d * (255 - a) + 127) / 255` for each channel and alpha 255; clipping that cannot overflow; `fill` and `fill_rect`. `POLL` once a row.
- [X] T015 [US1] `draw` and `draw_part` in `std/window.vo` and `src/canvas.c`. Compare the two `List` pointers, not the records, to see a canvas drawn onto itself,
  and copy the source rectangle first then. Opaque pixels take a path without the blend.
- [X] T016 [US1] `draw_line` in `std/window.vo` and `src/canvas.c` by research R11: the minor offset at step `k` is `(2 * k * m + n) / (2 * n)`. Clip the range of `k`
  on the longer side before the loop.
- [X] T017 [US1] `draw_text` in `std/window.vo` and `src/canvas.c` with the table of `src/window_font.c`. Step over the text by character, skip what is outside
  without walking its pixels, and end a line when it has passed the right edge. (Needs T003.)
- [X] T018 [US1] `picture` and `to_png`: in `src/image.c`, split the part of `image_op` that decodes and turns from the part that scales and encodes, without
  changing any result of `std.image`. Fill a `list[int]` from the decoded pixels, keeping the color under alpha 0. Encode with three channels when every
  pixel is opaque, else four. Running out of the work area in `to_png` is R0006 at the user's call (research R10).
- [X] T019 [US1] Doc comments for every item so far in `std/window.vo`, each with an example that `tests/doc_examples.py` runs and the rules of
  `contracts/std-window.md`. Add `tests/cases/doc/module_window.*`.
- [X] T020 [US1] Run the story under the collector and the sanitizers: `tests/run.sh --stress 1` on `tests/cases/library/window_*` with the stress build, then the
  same cases with the instrumented build. Add `window_seeds.py` to `make test` in `Makefile`.

**Checkpoint**: story 1 passes on x86-64, ARM64 and RISC-V. It could be released alone.

---

## Phase 4: User Story 2 - A window that shows frames (Priority: P1)

**Goal**: `open_window`, `show`, `close_window`, at a steady pace.

**Independent test**: `python3 tests/window.py --group open`, `--group frames` and `--group xvfb`.

### The effect

- [X] T021 [US2] Golden cases in `tests/cases/effects/`: `window_missing.vo` (E0501 with its fix), `window_unused.vo` (W0501), `window_scope.vo` (the effect takes no
  scope), `window_order.vo` (`vo fmt` puts `window` after `shared`), and a `vo.effects` record with it.
- [X] T022 [US2] Add the effect: `EF_WINDOW` (16384) and `EF_ALL` (32767) in `src/vo.h`, with a comment that `builtin_effects` has room for one more;
  `es_names` in `src/effects.c`; E0509's text in `src/check_effects.c` and `docs/errors.md`; the effect row and canonical order in `docs/reference.md`;
  `tests/doc_conformance.py`; `editors/vim/syntax/vo.vim` and what else `tests/grammars.py` names.
- [X] T023 [US2] Add the builtin `__window` (id 172) with `EF_WINDOW` in `builtin_effects`, in the same places as T005. `window_op` goes in a new `src/window.c`.

### Tests first

- [X] T024 [US2] `tests/window.py` with an X server of its own in Python, in a private directory for the socket if the runtime allows it, else on a free
  display number. It accepts exactly the requests of `contracts/x11.md`, keeps the last frame, and fails on anything else. Groups, as in
  `tests/terminal.py`:
  - `open`: the window's size, title and smallest size; with and without a cookie; each `WindowError` with its cause from `contracts/std-window.md`;
    a server that never answers ends in `other` within 11 s; a second window is `too_many`; a window opened after a close.
  - `frames`: the pixels sent equal the canvas, scaled, for scales 1, 2, 3 and 16; strips at the request limit; a larger and a smaller window; 60 fps
    for 2 s; a late frame is not made up for; a slow server has at most one frame on its way; the connection ended gives `closed`.
  - `ends`: return, `exit`, a runtime error, `--timeout` (R0009), Ctrl-C and SIGTERM each end the program at once, with today's status.
  Times are multiplied under emulation, as in `tests/terminal.py`.
- [X] T025 [P] [US2] Golden cases in `tests/cases/window/`: `no_display.vo` (run with `DISPLAY` unset), `in_test.vo` (`vo test` gives `no_display` always),
  `misuse_*.vo` (R0012 for `scale` 0 and 17, `fps` 0 and 241, a title over 1,000 bytes, a canvas of another size), `in_worker.vo` (R0007), `in_task.vo` (E0511).

### Implementation

- [X] T026 [US2] In `std/window.vo`: `Window`, `WindowError`, `window_error_text`, `open_window`, `show` and `close_window`, with their `requires`. C answers with the
  case's name and its text, and the wrapper makes the variant. `show` returns an empty list until story 3.
- [X] T027 [US2] In `src/window.c`, connecting (research R12): read `DISPLAY`, `XAUTHORITY` and `HOME` with the runtime's own reader (`src/rt_effects.c`, near line 456);
  find the cookie; connect to `/tmp/.X11-unix/X<N>` without blocking; read the setup with every count checked against what was received, at most 1 MiB;
  choose the 24-bit visual. 10 seconds for all of it. Every failure closes the socket and leaves no window.
- [X] T028 [US2] In `src/window.c`, opening: the requests 2 to 7 of `contracts/x11.md`, in that order, except the keyboard's (3 and 4, story 3). Requests are
  numbered so that an error is matched to its request.
- [X] T029 [US2] In `src/window.c`, one loop that sends and receives together over `ppoll`, with `sendto` and `MSG_NOSIGNAL`, an input buffer of 64 KiB and a strip
  buffer of 256 KiB, mapped at open and unmapped at close (research R3, R4).
- [X] T030 [US2] In `src/window.c`, `show` in the four steps of research R5. The scale is the largest whole number that fits the window, at least 1. Use the monotonic
  clock in nanoseconds (check which clock `sys_clock_ns` in `src/sys.c` reads). Handle `deadline_ms` and the stop signal as `rt_sleep` does, and call
  `out_flush()` before the wait.
- [X] T031 [US2] `window_forget()` in `src/window.c`, called beside each `term_forget()` in `src/task.c`, `src/workers.c`, `src/serve_workers.c` and
  `src/tls_front.c`: closes the connection and refuses every later `__window` call (R0007). E0511 for `EF_WINDOW` in `src/check_func.c`, with its own
  sentence. Add a case to `tests/window.py` that a child process does not hold the socket.
- [X] T032 [US2] Group `xvfb` in `tests/window.py`: start Xvfb on a free display, run a program that draws one pattern, read the screen back with `GetImage` and compare.
  Skip with a printed note when Xvfb is not installed. Add `window.py` to `make test`.
- [X] T033 [US2] `tests/window_speed.py`, with `--quick`: SC-002 (640 × 360 at scale 2 with 200 half-transparent sprites of 32 × 32, at most 25% of a core) and SC-003
  (600 frames, 99% within 2 ms), against Xvfb. Write the numbers in `specs/167-window/results.md`. If SC-002 is missed, follow the remedies in
  plan.md, risk 2. Add it to `make gate`, not to `make test`.

**Checkpoint**: a program shows moving pictures. It cannot be steered yet.

---

## Phase 5: User Story 3 - Keys and mouse (Priority: P1)

**Goal**: `show` returns events, and `is_down` tells which keys are held.

**Independent test**: `python3 tests/window.py --group keys` and `--group mouse`.

### Tests first

- [X] T034 [US3] Group `keys` in `tests/window.py`. The Python server sends:
  - a held key with repeated presses: one `key_down`, one `key_up`;
  - a press and release between two frames, in order;
  - every named key, `f(1)` to `f(12)`, keypad arrows and Enter, and an unknown key as `other`;
  - both Shift keys, released one at a time: one `key_down`, and `key_up` with the last;
  - `å` on a Swedish map, with and without Shift;
  - `MappingNotify` right before a press (the new map counts) and while a key is held (the release matches its press);
  - lost focus with two keys held: two `key_up`, then `focus_lost`;
  - a close request: `close_asked`, and the window stays open;
  - 2,000 presses without a `show`: at most 1,024 events and no `key_up` without its `key_down`;
  - after each list, `is_down` agrees with it for every key;
  - an event sent just before the frame time is in that `show`'s list, 500 of 500 times (SC-004).
- [X] T035 [US3] Group `mouse` in `tests/window.py`: positions in canvas pixels at scales 1 and 3, over the border (below 0 and past the canvas); many moves give the last
  one, in its place; the three buttons; both wheel directions; clicks while many moves arrive.
- [X] T036 [P] [US3] Golden cases `tests/cases/window/misuse_key_*.vo`: `is_down` with `char("A")`, `char(" ")`, `char("")` and `char("ab")` is R0012.

### Implementation

- [X] T037 [US3] In `std/window.vo`: `WindowEvent`, `GameKey`, `MouseButton`, the two-way translation between `GameKey` and the key codes of `data-model.md`, the events
  made from C's list of three numbers each, and `is_down` with its `requires`.
- [X] T038 [US3] In `src/window.c`, the keyboard at open: XKB's `DetectableAutoRepeat` and `GetKeyboardMapping` (requests 3 and 4 of `contracts/x11.md`), and the
  translation from keysym to key code by research R7. A `ponytail:` comment names what happens without XKB.
- [X] T039 [US3] In `src/window.c`, key events with `held[256]` ("per keycode the key code its press gave, 0 when up"): repeated presses dropped, two keycodes for
  one key counted, lost focus, and the map read again at `MappingNotify` before the next key is translated.
- [X] T040 [US3] In `src/window.c`, mouse, wheel, `WM_DELETE_WINDOW` and `DestroyNotify`, and the event list's limit: "at most 1,024 per `show`", a dropped press takes its
  release with it, and room for 256 more releases.
- [X] T041 [US3] In group `xvfb` of `tests/window.py`, press real keys through the XTEST extension (`specs/167-window/prototype/ev.py` has the requests): a key held for 1 s
  gives one `key_down` and one `key_up`; after `setxkbmap se`, keycode 34 gives `char("å")`. This was not confirmed in research R7. If it fails, find out
  why before going on.

**Checkpoint**: the spec's example runs as written.

---

## Phase 6: User Story 4 - Record and replay a game (Priority: P2)

**Goal**: a recorded session replays without a display, and a changed picture is found.

**Independent test**: `python3 tests/window.py --group replay`, with `DISPLAY` unset for the replays.

### Tests first

- [X] T042 [US4] Group `replay` in `tests/window.py`: 20 recorded sessions with random keys replay to the same output and status (SC-005); `is_down` gives the same; a program
  with another color is reported as changed at frame 1; a recording of a failed `open_window` and of `closed` replays; nothing waits in a replay; a
  recording made before this feature replays.
- [X] T043 [P] [US4] Golden cases in `tests/cases/replay/` with hand-written recordings: a damaged event list (a count that is not a multiple of three, an unknown kind, a number out
  of range) gives the report that other damaged recordings give.

### Implementation

- [X] T044 [US4] The event kind `EVK_WINDOW` (65) in `src/vo.h` and `src/replay.c` by `contracts/recording.md`: `EVK_LAST`, `ev_names`, `d_table` ("shows `$1`"),
  `n_table`, the key of its name in `rcd_event`, and its reading near line 1537.
- [X] T045 [US4] In `src/window.c`: record and replay `open_window` and `show`. The name is `frame N, checksum XXXXXXXX`, CRC-32 (`gzip_crc`, made able to go on from an
  earlier value) over the sides and the low 32 bits of each pixel, computed only when recording or replaying. In replay the held keys are set by the same function
  from the events.

**Checkpoint**: all four stories pass.

---

## Phase 7: Polish and release

- [X] T046 Group `fuzz` in `tests/window.py`, with `--count` and `--seed`: the server answers with wrong lengths, cut replies, impossible counts, endless data, random events
  and early ends. Run 10,000 with the instrumented build (SC-006), and add 200 to `make test`. Every defect found becomes a case of its own.
- [X] T047 Review `src/canvas.c`, `src/window.c` and the change in `src/image.c` with the `c-review` skill, and fix what it confirms.
- [X] T048 [P] `docs/security.md`: S3 says what `window` reaches (the display's socket, `DISPLAY`, `XAUTHORITY`, `HOME`, the authority file, the machine's name) and that a program sees
  only its own window's keys; the adversary table gains the X server, whose answers are not trusted; recordings hold the keys pressed.
- [X] T049 [P] The site: `site/docs/guide/games.md` with a small complete game, tests of its drawing and its rules, how to look at a frame with `to_png`, how to embed a sprite, and
  that `--record` keeps every key pressed in the window. Add it to `site/mkdocs.yml`, `window` to `site/docs/guide/effects.md`, and a section to
  `site/docs/guide/standard-library.md`. No spec numbers and no plans on the site.
- [X] T050 [P] `CHANGELOG.md`, and the spec's row in `docs/roadmap.md`, whose "Out of scope" list gets the exception too.
- [X] T051 Run everything in `specs/167-window/quickstart.md` except the part by hand: `make test`, `make gc-check`, the instrumented build, and the new cases on ARM64 and RISC-V.
  Write the outcome of each requirement and criterion in `specs/167-window/results.md`, with what was not run.
- [ ] T052 **With the user**: "By hand (SC-007)" in `specs/167-window/quickstart.md`, on an X11 desktop and on a Wayland desktop with XWayland. Write in
  `specs/167-window/results.md` which desktops were used and what was seen.
- [ ] T053 Set the spec's status in `specs/167-window/spec.md`.

---

## Dependencies

```text
Setup (T001–T004) → Foundational (T005–T006) → US1 (T007–T020) → US2 (T021–T033) → US3 (T034–T041) → US4 (T042–T045) → Polish (T046–T053)
```

- **T001 comes first**: without the cuts the feature cannot ship, so nothing else is worth starting.
- **US2 needs `Canvas`** from US1 (T013), not the rest of US1.
- **US3 needs US2**'s connection and loop (T027–T030). **US4 needs US3**, since a recording holds the events.
- **T021–T022** (the effect) need only the foundation, and can be done before US1 is finished.

## Parallel work

- **Setup**: T002 and T004 beside T001.
- **US1**: the six test tasks T007–T012. T013–T018 share two files, so they go in order.
- **US2**: T025 beside T024. **US3**: T036 beside T034. **US4**: T043 beside T042.
- **Polish**: T048, T049 and T050.
- Most of `src/window.c` is one file and one state, so stories 2 to 4 gain little from more hands.

## Strategy

1. **MVP: phases 1 to 3.** Drawing, sprites, text and PNG, without a window or a new effect. Stop here and look: an agent can already draw a game's
   frame, see it and test it.
2. **Stories 2 and 3 together** make the first playable game. Story 2 alone is a milestone, not a release.
3. **Story 4**, then polish. T052 needs a person at a screen, so plan it with the user.
