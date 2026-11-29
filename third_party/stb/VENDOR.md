# stb_image_write v1.19 (vendored)

Pinned by `tools/vendor_stb.sh 6b5799bae8a1fe3792691ef4b72ae26434c3e799` (spec 068 research R2).

- Source: <https://github.com/nothings/stb>, `stb_image_write.h`, commit `6b5799bae8a1fe3792691ef4b72ae26434c3e799` (the project publishes no
  releases, so the pin is a commit: constitution, Implementation Constraints).
- License: public domain (or MIT, at the user's choice). From the end of the file:

  > ALTERNATIVE B - Public Domain (www.unlicense.org)
  > This is free and unencumbered software released into the public domain.
  > Anyone is free to copy, modify, publish, use, compile, sell, or distribute this
  > software, either in source code form or as a compiled binary, for any purpose,
  > commercial or non-commercial, and by any means.
  > In jurisdictions that recognize copyright laws, the author or authors of this
  > software dedicate any and all copyright interest in the software to the public
  > domain. We make this dedication for the benefit of the public at large and to
  > the detriment of our heirs and successors. We intend this dedication to be an
  > overt act of relinquishment in perpetuity of all present and future rights to

- Security: the encoder only ever sees pixel buffers vo made; fixes are followed in the
  repository's commit log.

## Kept files (unmodified)

- `stb_image_write.h` sha256 5d89edc8bffd848f3e138b2a1dbec67aadbed591894bde16ade7c83dc233af9b

## Compile options

The macros at the top of `src/image_stbw.c`: static, no stdio, no assert, allocation from the
image work area. Built with `IMG_FLAGS` in the Makefile.
