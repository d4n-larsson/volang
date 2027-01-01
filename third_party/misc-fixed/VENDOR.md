# X.Org font-misc-misc 1.1.3: the 6x10 font (vendored)

The font of `std.window`'s `draw_text` (spec 167 research R9).

- Source: <https://www.x.org/releases/individual/font/font-misc-misc-1.1.3.tar.xz>, sha256
  `79abe361f58bb21ade9f565898e486300ce1cc621d5285bec26e14b6a8618fed`.
- License: public domain. The whole of the archive's `COPYING`, and the file's own `COPYRIGHT` property:

  > "Public domain font.  Share and enjoy."

  > COPYRIGHT "Public domain terminal emulator font.  Share and enjoy."

- Security: data only, read by `tools/window_font.py` when the table is made, never by vo.

## Kept files (unmodified)

- `6x10.bdf` sha256 99abf27fa2ca5a5171cad3df13aed2d4c55e73698cb141981b3e2268c733f64c

## Use

`tools/window_font.py` makes `src/window_font.c` from it: characters 32 to 126 and 160 to 255.
