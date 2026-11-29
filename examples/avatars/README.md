# Avatars

A service that takes pictures from its users and stores only pictures it made itself. What a stranger
sends may be 40 MB, may not be a picture, and a phone's photo carries the place it was taken; none of
that is kept.

## Run it

```sh
cd examples/avatars
mkdir -p data
../../bin/vo run src/main.vo        # serve on http://localhost:8080 (Ctrl-C stops it)
../../bin/vo test src/main.vo       # two tests through handle_bytes; no network, no file
```

```sh
curl -X PUT --data-binary @photo.jpg localhost:8080/users/7/avatar     # {"format":"jpeg","width":384,"height":512}
curl -o avatar.jpg localhost:8080/users/7/avatar                       # the stored JPEG
curl -X PUT --data-binary @notes.pdf localhost:8080/users/7/avatar     # 415: the bytes are a PDF document
```

A page sends the file the same way: `fetch("/users/7/avatar", { method: "PUT", body: file })`.

## Taking the file

The routes are the whole interface. `on_upload` makes a route whose body is bytes and says how many it
takes at most; a longer body is answered 413 before the operation runs:

<!-- code: src/main.vo fn avatars_app -->

## Making the picture the service keeps

<!-- code: src/main.vo fn put_avatar -->

`image_info` reads only the header, so a picture that is too large is refused before any work.
`fit` reads the JPEG or PNG and writes a new JPEG of at most 512 by 512: scaled down with its
proportions kept, turned upright, and with nothing of the upload but its pixels. Its `err`s have the
kinds `unsupported_media`, `bad_image` and `image_too_large`, which `std.web` answers with 415, 422 and
422, so `try` passes them on as they are.

## Serving it

<!-- code: src/main.vo fn get_avatar -->

`bytes_reply` answers with the bytes, their content type and `X-Content-Type-Options: nosniff`.

## Testing

The tests call the application with `handle_bytes` and a database in memory: the store is generic in
its effects, so the same operations run on a file when served and without one in a test.

<!-- code: src/main.vo fn call -->
