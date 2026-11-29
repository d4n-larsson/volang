# Data Model: A service receives images and controls them

## `image.ImageInfo` (public record, `std/image.vo`)

| Field | Type | Meaning |
|---|---|---|
| `format` | `str` | `"jpeg"` or `"png"` |
| `width` | `int` | pixels as shown: after the orientation in the file is applied |
| `height` | `int` | likewise |

Always within the limits: an image over them has no `ImageInfo`, only an `err`.

## Limits (constants in `src/image.c`, stated in `vo doc` and in every `image_too_large` message)

| Name | Value |
|---|---|
| side | 16,384 pixels |
| pixels | 25,000,000 |
| working memory | 268,435,456 bytes (256 MiB) |
| JPEG quality | 85 |

## Error kinds (`err("KIND: DETAIL")`)

| Kind | From | Status in `std.web` |
|---|---|---|
| `unsupported_media` | `image_info`, `fit` | 415 |
| `bad_image` | `image_info`, `fit` | 422 |
| `image_too_large` | `image_info`, `fit` | 422 |
| `invalid` | `fit` (box side below 1, unknown output format), `content_type` | 500 (not a default kind) |

## The work area (internal, `src/image.c`)

One mapping of 256 MiB of address space per call: mapped at its start, unmapped at its end (and at
the start of the next call when a time limit left in between). State: base, next free offset, last
piece (for `realloc` in place). Pieces in the order
they are taken for `fit`: decoder struct, work buffer, input pixels, row sums, result pixels, encoder
buffers, encoded bytes. The result is copied to a `bytes` value on the collected heap last.

## Decoded image (internal)

| Field | Meaning |
|---|---|
| width, height | as stored in the file |
| channels | 3 (RGB) when the file has no transparency, 4 (RGBA, not premultiplied) when it has |
| orientation | 1 to 8, from EXIF; 1 when absent or unreadable |
| pixels | width × height × channels bytes in the work area |

## `web.Route` (public record, one field added)

| Field | Type | Meaning |
|---|---|---|
| `method`, `pattern`, `segments`, `run` | as today | |
| `max_body` | `int` | 0: the body is text (every route made by `on_get` … `on_request`). 1 to 16,777,216: an upload route; the body is bytes and at most this long |

A program that writes `new Route { ... }` itself must add `max_body: 0`
(`vo edit add-field` does it); routes are normally made by the `on_...` functions.

## A request on its way through `std.web`

| Body | Route matched | Steps see | The operation gets | Answer otherwise |
|---|---|---|---|---|
| UTF-8 | text route | the text | as today | |
| UTF-8 | upload route, within the limit | the text | the bytes | |
| not UTF-8 | upload route, within the limit | `""` | the bytes | |
| any | upload route, over the limit | the text or `""` | not run | 413 problem |
| not UTF-8 | text route, or none | nothing: no step runs | not run | bare 400, as today |
| over 16 MiB | any | nothing | not run | bare 413 from the runtime, as today |

## An answer on its way out

| Made by | Between operation and `handle_bytes` | Leaves as |
|---|---|---|
| `json_reply`, `problem`, any text `Response` | as today | the text's bytes |
| `bytes_reply(status, content_type, b)` | body: base64 text; headers: `Content-Type`, `X-Content-Type-Options: nosniff`, `Vo-Body: base64` | `b`, without `Vo-Body` |

`handle_request` (the text entry): the same, then the body as text; bytes that are not UTF-8 give the
500 problem "the answer is bytes: call handle_bytes".
