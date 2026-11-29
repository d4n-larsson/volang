# Feature Specification: A service receives images and controls them

**Feature Branch**: `068-image-uploads`

**Created**: 2026-11-29

**Status**: Implemented

**Input**: User description: "Image handling for services: a vo web service can receive an uploaded image
and control it. Two parts. (1) std.image, a narrow native module: image.info(b: bytes) -> result[Info]
reads only the header and gives format, width, height; image.fit(b: bytes, max_w: int, max_h: int,
format: str) -> result[bytes] decodes JPEG or PNG, applies the EXIF orientation, scales down to fit the
box (never up), and re-encodes as JPEG or PNG, which drops EXIF and all other metadata. An image over a
pixel limit is refused from the header before decoding. Implementation vendors the public-domain stb
single-header libraries (stb_image, stb_image_resize2, stb_image_write) into third_party/, static, no
dependencies; the decoder is a C parser on a trust boundary, so it goes under the existing fuzz and fault
builds. (2) std.web gets a route whose body is bytes, so a client can send the raw file as the request
body (today std.web accepts only JSON and urlencoded forms; only http.serve_bytes takes binary bodies),
with a size limit on the body. Out of scope: multipart/form-data, WebP/AVIF/GIF, cropping, rotation on
request, any pixel-level API. Motivating app: kvittra (~/dev/priv/kvittra), which runs in a scratch
container image, so calling an external program such as ImageMagick is not available."

Background: a service like kvittra (short posts, profiles) sooner or later wants pictures: an avatar, a
photo in a post. Today a vo service cannot do this in any controlled way:

- **Nothing reads an image.** The standard library has no function that says what a run of bytes is, how
  large the picture in it is, or that makes a smaller one. The only way is `process.run_with_bytes` with
  an external program, which a service in a `scratch` container image does not have, and which puts a
  second, unchecked program on the path of every upload.
- **A `std.web` application cannot take the bytes in.** A route's request body is text: a body that is
  not UTF-8 is answered 400 before any operation runs. Only `http.serve_bytes`, below `std.web`, takes
  binary bodies, and a service that uses it gives up routes, steps, typed inputs and error statuses.
- **A `std.web` application cannot give the bytes out.** A route's answer has a text body, so a stored
  picture cannot be served by the service that stored it.

Storing what a stranger sends, unread, is the thing a service must not do: the file may be 40 MB, may
not be a picture at all, may carry the phone's GPS position in its metadata, and is later sent to every
other user's browser. "Control" means: the service decides the format, the largest size in pixels and
in bytes, and stores only a picture it encoded itself.

How this answers Principle VI: receiving a file over HTTP and bounding it is part of a backend service,
as form bodies and cookies are. Showing pictures (pages, galleries, client-side resizing) stays with the
frontend.

What this spec must keep:
- **Principle III**: the same bytes in give the same bytes out on every platform; a broken or hostile
  file gives an `err`, never a crash, a hang or a runtime fault of the toolchain.
- **Principle V**: the smallest surface that covers the need; the reference stays within its budget.
- **The vendored-code rules** of the constitution, if third-party code is used.
- **Every existing `std.web` and `std.http` program** behaves as before.

## User Scenarios & Testing *(mandatory)*

The users: AI coding agents writing a vo service that accepts pictures from its users, the people who
review that service, and the people who operate it.

### User Story 1 - Make a picture safe to store (Priority: P1)

An agent writing kvittra's avatar feature has the uploaded bytes in hand. It calls one function with
the bytes, a box of 512 by 512 and "jpeg", and gets back the bytes of a JPEG that fits the box, stands
the right way up and carries no metadata; or an `err` that says the upload was not a picture the service
accepts. It stores the result and never the original.

**Why this priority**: this is the gap itself. Without it nothing else in this spec is useful, and with
it alone a service on `http.serve_bytes` can already accept pictures.

**Independent Test**: golden programs that read image files from the test directory, call the function
and print the result's format, size in pixels and a checksum of its bytes; the same programs on all
three platforms; a fuzz run feeding damaged files.

**Acceptance Scenarios**:

1. **Given** a 4000 by 3000 JPEG, **When** it is fitted to 512 by 512 as JPEG, **Then** the result is a
   JPEG of 512 by 384 that any browser shows.
2. **Given** a 200 by 100 PNG, **When** it is fitted to 512 by 512, **Then** the result is 200 by 100:
   a picture is never made larger. It is still encoded again.
3. **Given** a phone photo whose metadata says "rotated 90 degrees" and holds a GPS position, **When**
   it is fitted, **Then** the result's pixels stand upright, and the result holds no orientation, no
   position, no camera data, no comment and no embedded thumbnail.
4. **Given** a PNG with transparent areas, **When** it is fitted as PNG, **Then** the transparency is
   kept; **When** as JPEG, **Then** the transparent areas are white.
5. **Given** bytes that are not a JPEG or a PNG (a GIF, a PDF, text, an empty value), **When** fitted,
   **Then** the answer is an `err` whose kind says the format is not accepted, and names the format when
   it is a known one.
6. **Given** a file that starts as a JPEG or PNG and is cut off or damaged, **When** fitted, **Then**
   the answer is an `err` whose kind says the image is damaged; no partial picture is returned.
7. **Given** a file whose header declares more pixels than the limit (a "decompression bomb" of a few
   kilobytes that declares 60000 by 60000), **When** fitted, **Then** it is refused with an `err` before
   any pixel is decoded, in time and memory that do not depend on the declared size.
8. **Given** the same input bytes and arguments, **When** fitted on x86-64, ARM64 and RISC-V, **Then**
   the three results are byte for byte the same.

---

### User Story 2 - Look before accepting (Priority: P1)

Before doing any work, the service asks what the bytes are: format, width, height. It answers a 9000 by
9000 scan with "at most 4096 pixels a side" without decoding it, and records the size in pixels beside
the stored picture so that clients can lay out the page.

**Why this priority**: a service needs the size in pixels for its own rules and its own records, and
the answer must be cheap enough to give for every request.

**Independent Test**: golden programs printing the answer for a set of files, including damaged ones
and ones whose orientation swaps width and height.

**Acceptance Scenarios**:

1. **Given** a JPEG or a PNG, **When** asked, **Then** the answer gives the format, the width and the
   height in pixels as the picture is shown (after its orientation is applied).
2. **Given** bytes of another format or none, **When** asked, **Then** the answer is the same `err` as
   in story 1.
3. **Given** a file of any size, **When** asked, **Then** only its header is read: the answer for a
   20 MB photo takes about as long as for a 20 KB one.

---

### User Story 3 - A route that receives a file (Priority: P1)

The agent adds `PUT /me/avatar` to kvittra's `std.web` application. The client sends the file as the
request body. The route says how many bytes it accepts at most; its operation gets the context, the
bytes and the path variables, and answers like any other operation. The application's steps
(authentication, request log, CORS) run around it as around every route, and a body over the limit is
answered 413 without the operation running.

**Why this priority**: without it the application must leave `std.web` to accept one file, and every
service would write its own size check.

**Independent Test**: golden programs that build an application with such a route and call it through
`handle_request` with test requests, without a network; one served case with a real connection.

**Acceptance Scenarios**:

1. **Given** a route that accepts up to 5 MB, **When** a client sends a 2 MB JPEG as the body, **Then**
   the operation receives exactly those bytes.
2. **Given** the same route, **When** the body is larger than 5 MB, **Then** the answer is 413 in the
   application's problem format and the operation does not run. A body over the server's cap on any
   message (16 MiB) is refused while it is being read, as today.
3. **Given** the same route with an authentication step, **When** the request has no credentials,
   **Then** the answer is 401 as for any other route and the operation does not run.
4. **Given** an operation that returns the `err` of story 1 or 2 unchanged, **When** the upload is not
   an accepted picture, **Then** the client gets a 4xx answer in the problem format that says why (415
   for a format that is not accepted, 422 for a damaged or too large picture), not a 500.
5. **Given** a test, **When** it builds a request with a bytes body, **Then** it can call the
   application with it as it does with a JSON request today.
6. **Given** any route that is not such a route, **When** a body that is not UTF-8 arrives, **Then**
   the answer is today's 400.

---

### User Story 4 - A route that answers with a file (Priority: P2)

kvittra stores avatars in its database and serves `GET /users/{id}/avatar` itself. The operation
answers with the bytes and their content type, and the browser shows the picture.

**Why this priority**: many services put stored files behind a file server or an object store, and
those need only stories 1 to 3. A service without one cannot show what it accepted.

**Independent Test**: golden programs calling such a route through `handle_request` and printing the
answer's status, headers and a checksum of the body; one served case fetched with `http.get_bytes`.

**Acceptance Scenarios**:

1. **Given** a route whose operation answers with bytes, **When** it is requested, **Then** the client
   receives exactly those bytes, with the content type the operation gave and the right length.
2. **Given** the same route, **When** the application's steps run around it, **Then** they see and may
   change the status and the headers as for any answer.
3. **Given** an answer made from the format an image was encoded to, **When** the service uses the
   standard library's helper for it, **Then** the content type is the right one for that format and the
   answer tells browsers not to guess another.

### Edge Cases

- **The declared content type**: never trusted. What the bytes are is decided from the bytes; a PNG
  sent as `image/jpeg` is a PNG.
- **A box with a side below 1**, or an output format other than the two: an `err` that says the
  argument is invalid, before the bytes are looked at.
- **A very wide or very tall picture** (10000 by 3): each side of the result is at least 1 pixel.
- **A picture that already fits**: encoded again all the same, so that the stored bytes are always the
  service's own encoding, without metadata.
- **Progressive JPEG, grayscale, 16-bit PNG, palette PNG, interlaced PNG**: accepted; the result is 8
  bits per channel.
- **CMYK JPEG**: accepted when it can be shown correctly; otherwise an `err` of the "not accepted"
  kind. Never wrong colors silently.
- **Animated PNG**: the first frame is the picture.
- **An embedded color profile** (wide-gamut phone photos): dropped with the other metadata; the pixel
  values are kept as they are, so colors may look slightly less saturated. Recorded as a known limit.
- **Bytes after the end of the image** (a file with something appended): not in the result.
- **A photo straight from a phone in HEIC, or WebP, AVIF, GIF, BMP, TIFF, SVG**: not accepted; the
  `err` names the format so the client can be told to send JPEG or PNG.
- **Memory**: fitting needs memory in proportion to the pixels of the input; the pixel limit bounds
  it. A program that runs out of memory stops with the structured runtime error it has today.
- **An empty body on an upload route**: the operation receives empty bytes and decides.
- **A request with a body on a route that answers bytes but receives none**: as for today's routes.
- **Effects**: looking at and fitting an image need no effect; they read no file, clock or network.

## Requirements *(mandatory)*

### Functional Requirements

**Reading an image**

- **FR-001**: The standard library MUST have a function that, given bytes, answers the image's format
  (`jpeg` or `png`), width and height in pixels as shown, reading only the header.
- **FR-002**: The standard library MUST have a function that, given bytes, a largest width, a largest
  height and an output format (`jpeg` or `png`), answers the bytes of a new image: the same picture,
  upright, scaled down with its proportions kept so that it fits the box (not scaled when it already
  fits), encoded in the output format.
- **FR-003**: The result MUST contain nothing of the input but its pixels: no EXIF or other metadata,
  no comments, no thumbnails, no color profile, no trailing bytes.
- **FR-004**: Accepted input MUST be JPEG (baseline and progressive, color and grayscale) and PNG (all
  standard color types and bit depths, interlaced or not). Any other input MUST be an `err`.
- **FR-005**: An image whose header declares more than the pixel limit, a side longer than the side
  limit, or a need for more working memory than the memory limit, MUST be refused before decoding; the
  limits are fixed, documented, and stated in the `err`.
- **FR-006**: Every failure MUST be an `err("KIND: DETAIL")` with one of a small documented set of
  kinds that tell apart: a format that is not accepted, a damaged image, an image over the limits, and
  an invalid argument. No input may crash, hang or fault the program; a damaged image never yields a
  partial picture.
- **FR-007**: Both functions MUST be deterministic and identical on every supported platform: equal
  inputs give byte-identical results. They MUST need no effect.
- **FR-008**: JPEG output MUST use one fixed, documented quality; transparency MUST be kept in PNG
  output and flattened onto white in JPEG output.

**Receiving and answering bytes in `std.web`**

- **FR-009**: `std.web` MUST have a route whose operation receives the request body as bytes, whatever
  they are, together with the context and the path variables, and whose declaration states the largest
  body in bytes. The limit has no default: the service writes it.
- **FR-010**: A body over the route's limit MUST be answered 413 in the problem format without running
  the operation. The server's cap on a message (16 MiB) stays the bound on what is read into memory:
  a longer body is refused while it is read, as today, and a route's limit cannot be above the cap.
- **FR-011**: `std.web` MUST let an operation answer with a bytes body and a content type.
- **FR-012**: Steps, error statuses, path patterns, health and info routes MUST work for these routes
  as for all others; a step sees the request's method, path, query and headers and the answer's status
  and headers. The body a step sees is the text when the body is UTF-8, and empty otherwise.
- **FR-013**: The kinds of FR-006 MUST have default statuses in `std.web` (415 for a format that is
  not accepted, 422 for a damaged image or one over the limits), so that an operation can pass the
  `err` on unchanged.
- **FR-014**: The standard library MUST give the content type for a format (`image/jpeg`,
  `image/png`), and an answer made for an image MUST tell the browser not to guess a different type.
- **FR-015**: A test MUST be able to build a request with a bytes body and call an application with
  it through `handle_request`, and to read a bytes answer, without a network.
- **FR-016**: Routes that exist today MUST behave exactly as before, including the 400 for a body that
  is not UTF-8.

**The whole**

- **FR-017**: `vo doc` MUST show the new functions with examples that `vo test` runs; the site's
  standard-library pages and the changelog MUST describe them; the reference stays within its budget,
  and any growth is stated.
- **FR-018**: The decoding code MUST be exercised by the malformed-input fuzzer with damaged JPEG and
  PNG files and MUST pass the instrumented build, the fault builds and the collector stress build with
  no reports.
- **FR-019**: A service using these functions MUST build to the same single static executable as
  today and run in an empty container image; no external program or library is used at run time.
- **FR-020**: One example program in `examples/` MUST show the whole path: an upload route with a
  limit, the look, the fit, storing, and a route that serves the result.

### Key Entities

- **Image info**: what the header says: format, width and height as shown.
- **Box**: the largest width and height a service accepts for a stored picture.
- **Pixel limit, side limit**: the fixed bounds above which an image is refused unread.
- **Upload route**: a route with a largest body in bytes whose operation receives bytes.
- **Bytes answer**: an answer with a status, headers and a bytes body.
- **Error kinds**: not accepted, damaged, over the limits, invalid argument.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: An agent that has only `vo doc` and the reference writes a working avatar upload (a
  route with a limit, fitted to a box, stored, served) in a `std.web` application in at most 40 lines
  of its own code and without leaving `std.web`.
- **SC-002**: For every file in the test set of accepted images, the result is a valid image of the
  requested format that fits the box, and a search of its bytes finds none of the metadata markers and
  none of the planted strings (GPS position, comment text) of the input.
- **SC-003**: For every test image and argument set, the results on the three platforms are
  byte-identical.
- **SC-004**: At least 1,000,000 fuzzed inputs derived from JPEG and PNG files produce only results or
  documented `err`s: no crash, no hang, no report from the instrumented build.
- **SC-005**: A 12-megapixel JPEG is fitted to 1024 by 1024 in under 1 second on the reference
  machine; the look at any header takes under 1 ms.
- **SC-006**: A 100 MB body sent to an upload route with a 5 MB limit is answered 413 while the
  service's memory grows by no more than the message cap (16 MiB), and a 6 MB body is answered 413
  without the operation running.
- **SC-007**: A file of under 100 KB that declares more pixels than the limit is refused in under
  1 ms, with no growth in memory.
- **SC-008**: Every existing golden case of `std.web` and `std.http` keeps its output byte for byte.
- **SC-009**: The service executable grows by less than 250 KB per platform (2% of today's 12 MB).

## Assumptions

- **Names** (to be fixed in planning): a module `std.image` with `info` and `fit`; in `std.web`, an
  upload route beside `on_request` and a bytes answer beside `json_reply`. The spec fixes what they do,
  not how they are spelled.
- **Limits** (set in planning, research R4): 25 million pixels, 16,384 pixels a side, and 256 MiB of
  working memory for one image. A current phone's default photo is 12 to 24 megapixels and needs 54 to
  190 MB while it is fitted; the memory limit is reached only by very large 16-bit or unusually coded
  images. A service that wants a lower bound checks the look's answer first. The limits are not
  parameters: one more number to get wrong. The working memory is outside `--max-memory`, as SQLite's
  is.
- **JPEG quality 85**, not a parameter. A service that needs another does not exist yet.
- **Largest upload**: bounded also by the existing 16 MiB cap on a message; a route's limit above the
  cap is refused when the route is made. Larger uploads (video) are another feature.
- **The raw file is the body.** A browser sends it with `fetch(url, { method: "PUT", body: file })`;
  an HTML form without a script cannot. This is accepted: pages belong to the frontend (Principle VI).
- **Vendored code** (decided in planning, research R1 to R3): the description names the stb libraries.
  `stb_image` itself says to use Wuffs where security matters, so the decoder is Wuffs (MIT or
  Apache-2.0, written for hostile input, no allocation, no floating point); the encoder is
  `stb_image_write` (public domain), which only ever sees pixels the service made; scaling is vo's own
  integer code, so nothing in the path depends on floating-point rounding except the JPEG encoder,
  measured identical on the three platforms.
- **Color**: pixel values are passed through as if sRGB; no color management.
- **Scaling quality**: an area average (each result pixel is the mean of the input pixels it covers),
  which is the right filter for making a picture smaller and is exact in integers. Once shipped it is
  part of the byte-identical output.
- **Serving** adds no caching headers of its own; an operation adds what it wants to the answer.

## Out of Scope

- `multipart/form-data`, and so file uploads from an HTML form without a script.
- WebP, AVIF, HEIC, GIF, BMP, TIFF and SVG, as input or output.
- Cropping, rotating or flipping on request, filters, drawing, text, and any access to pixels.
- Scaling up; exact sizes that change the proportions; thumbnails cut to a square.
- Animation: only the first frame of an animated PNG.
- Color management and keeping color profiles.
- Streaming a body to disk or to another service, bodies over the 16 MiB cap, resumable uploads,
  range requests.
- Scanning for unwanted content, and virus scanning.
- Storing files: where the bytes go (database, disk, object store) is the service's choice.
