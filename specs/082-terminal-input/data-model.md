# Data model: Terminal input

## Key (std.terminal)

| Case | Payload | Bytes (R3) |
|---|---|---|
| `text` | `str`: one printable character | one UTF-8 character, not a control byte |
| `enter` | | `\n` or `\r` |
| `tab` | | `\t` |
| `backspace` | | 0x7f or 0x08 |
| `escape` | | 0x1b alone (nothing after it for 50 ms, or the end of input) |
| `up`, `down`, `right`, `left` | | `ESC [ A`–`D`, `ESC O A`–`D` |
| `home`, `end` | | `ESC [ H`/`F`, `ESC O H`/`F`, `ESC [ 1 ~`/`4 ~`, `ESC [ 7 ~`/`8 ~` |
| `insert`, `delete` | | `ESC [ 2 ~`, `ESC [ 3 ~` |
| `page_up`, `page_down` | | `ESC [ 5 ~`, `ESC [ 6 ~` |
| `f` | `int`: 1 to 12 | `ESC O P`–`S`, `ESC [ 11 ~`–`15 ~`, `17 ~`–`21 ~`, `23 ~`, `24 ~` |
| `ctrl` | `str`: the letter, lower case | 0x01–0x1a except Tab (0x09), Enter (0x0a, 0x0d), Backspace (0x08) |
| `unknown` | `bytes`: as they came | anything else (Alt+key, modified keys, invalid UTF-8, a cut sequence) |

## Size (std.terminal)

| Field | Type |
|---|---|
| `rows` | `int` |
| `columns` | `int` |

## KeyOrArrival[Out] (std.terminal)

| Case | Payload | When |
|---|---|---|
| `key` | `Key` | a key was waiting first (or with nothing else) |
| `resized` | | the window was resized (or the program continued after Ctrl-Z) since the last `resized` |
| `input_ended` | | the end of input, given once |
| `arrival` | `workers.Arrival[Out]` | as `receive_first` gives it |

Order when several are ready: `resized`, then the key (or the end), then the workers in list order.

## Terminal state (runtime, `src/terminal.c`)

| State | Meaning |
|---|---|
| `term_saved` (36 bytes), `term_on` | the settings before key mode; key mode is on |
| `winch_fd` | the SIGWINCH signalfd while key mode is on, else -1 |
| `resize_pending` | a resize (or a continue after Ctrl-Z) not yet answered |

Transitions: **line mode** → `key_mode()` (fd 0 a terminal) → **key mode** → `line_mode()`, `vo_exit`, a
handled signal → **line mode**. **key mode** → Ctrl-Z → **stopped, line settings** → continued → **key
mode**, `resize_pending`.

## Recording

| Event | Kind | Name | Value |
|---|---|---|---|
| `key_mode()` | `EVK_TERMINAL` | `mode` | `ok` or the err text |
| `size()` | `EVK_TERMINAL` | `size` | two words, or the err text |
| a key | `EVK_TERMINAL` | `key` | its bytes (empty: the end) |
| the wait's answer | `EVK_WORKER` | `wait` | one word: 0–3 |
