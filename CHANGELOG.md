# Changelog

What changed in each released version of vo, for people and agents who use it. The record of every
decision is in [`specs/`](specs/) and summarized in [`docs/roadmap.md`](docs/roadmap.md); what a version
may and may not change is in [`docs/stability.md`](docs/stability.md).

## Unreleased

- **`std.window`: 2D games.** A canvas with rectangles, polygons, round corners, lines, sprites (`picture` reads PNG and JPEG), text and `to_png` needs no effect, so a
  game's drawing is tested without a display. `open_window`, `show`, `is_down` and `close_window` have the new effect `window`: a window on an
  X11 display or through XWayland, with keys as they are held and the mouse. Sessions can be recorded and replayed. `scripted_window` runs the loop
  around the window in a test, and a picture that has not changed is not sent again.
- **A program whose `main` has `window` has no time limit** under `vo run`, as one with `serve`.
- **`expect_ok(r)` in a test gives the value of a result**, and fails the test when it is an `err`, which it shows. It takes the place of a
  `match` with `expect(false)`. A program with a function of its own called `expect_ok` must rename it (E0202).
- **One mistake in a generic call is one error.** An anonymous function whose types cannot be told (E0343), as in `start_worker(fn(link) { ... })`,
  also gave "does not declare E" (E0501) in every function and test that called it. A wrong argument no longer gives E0343 or E0310 as well.
- **Ctrl-C keeps the recording and the profile.** SIGINT or SIGTERM to `vo run` with `--record`, `--trace`, `--profile` or `--mem-stats` left an
  empty file and no report. Now they are completed, the exit status is still the signal's, and `vo replay` plays such a recording to its last
  input. A second signal ends the program at once.
- **`vo run --record` with an absolute path gives a recording that can be replayed.** The program is run by its path under the current directory.
  One that is not under it is T0001; before, the run ended well and `vo replay` called the recording incomplete. `vo replay` now also says
  when the program is not there.
- **`vo version` says `X.Y.Z-dev` between releases**, so that what is built from `main` is not taken for the last release.
- **An anonymous function with written parameter types and no return type**, `let f = fn(x: int) => x + 1;`, is one error (E0342) with a fix that
  works. It also gave E0301 in its body and an error at each use, and the fix left the return type out.
- **`vo test --mutate` counts survivors for each function**, most first, and leaves out private functions that only tests call. The summary names
  them. In JSON `mutation_summary` has `functions` and `test_helpers`.
- **An `else` in a `match` on a variant is one error** (E0415), not three, also as `case _`. Its fix writes the missing cases in place of the `else`.
- **`std.lists` has `count`, `filled` and `flatten`.**
- **A local named like a builtin (E0203) gets a better name from the fix**: `length` for `len`, `all_items` for `all`, not `len_value` and `all_value`.
  For a function or a constant (E0202) the message suggests one: `keys_of`, `find_in`.
- **`vo test --mutate --in FILE`** changes the code of one file only. The tests are still the whole program's. In `vo mcp` it is `in`.

## 0.50.0

- **A budget in `vo.spec` also holds for what is passed in.** A function annotated with a requirement could be given a function with
  an effect outside the requirement's budget, through an effect parameter, and nothing was said. That call is now E0514. This can
  report an error in a program that checked before: widen the budget, or pass something else. Tests may still pass anything.
- **`time.stop_requested()` says that Ctrl-C or SIGTERM came**, for a program that serves nothing. It needs `clock`; `http.stopping()`, the
  same answer, needs `serve`. In a program that has asked either, the signal now also ends a `read_line` that waits.
- **A wait whose time limit passes moves the clock of a test**, as `sleep` does: `std.tcp`, `std.udp`, HTTP requests and
  `std.workers`. A loop with a deadline could run almost for ever in `vo test`. A test that counts on the old clock may need another
  number. The same with `--clock-ms`.
- **`keys(s)` lists an `ordered_set`.** The reference said so, and it was E0301.
- **What a program prints is out before it waits for the network or another program, and before it sends anything.** It stayed in
  memory during `tcp.read`, an HTTP request or `process.run`, so nothing was seen until later, and a kill lost it.
- **Output that cannot be written is no longer lost in silence.** On a full disk or a closed pipe the program ends with T0009 and
  status 74 where it ended with 0. `bytes.flush_stdout()` writes what was printed and returns the failure to the program.
- **A full non-blocking pipe as standard output loses nothing.** Some programs that start others give them such a pipe; most
  of a long output was dropped.
- **`fs.truncate_file(path, size)` cuts a file short** and `fs.sync(path)` waits until it is on the disk.
- **`tcp.write_some` sends what a connection takes now** and says how much, and `tcp.wait_any` also waits until a connection takes bytes. One
  loop can serve many clients without waiting for the slowest.
- **`time.elapsed_ms()` and `time.elapsed_us()`**: a clock that only goes forward, for measuring and for deadlines.
- **`bytes.read_stdin_line(limit)` reads a line of any bytes**, also one that is not UTF-8, and keeps a `\r`.
- **`@range`, `@size` and `@pattern` work on an `Option` field**, such as an optional flag of `std.cli`. They were E0329.
- **`vo test --mutate` prints each survivor when it is found**, not at the end.

## 0.49.0

- **`@cases(20)` above a `prop` sets how many inputs it gets, `@timeout(30)` above a `test` or `prop` its time limit.** For slow
  tests, where 100 cases and 10 seconds don't fit. Fewer cases still reach the large inputs. `vo test --timeout` goes before `@timeout`.

## 0.48.0

- **`vo init skill` writes instructions for an AI agent** into a new or an existing project (`.claude/skills/vo-spec/SKILL.md`, for
  Claude Code): requirements in `vo.spec` first, a test for each, and `vo spec status` for what is done.
- **`vo reference` by section.** `vo reference --list` prints the introduction and the sections with their sizes, `vo reference types json`
  only those that are named. Alone it prints everything, as before. `vo mcp` has a tool `reference` that does the same.
- **`vo --help`, `vo COMMAND --help` and `vo --version`** work. They were T0001.
- **`vo run --profile` says where the time goes.** After the run it lists the functions by their share of the CPU time, their own
  (`self`) and with what they call (`total`); an anonymous function by its place. With `--json` it is a `profile` record.
- **`any` and `all` are about four times as fast.** They now run as `map`, `filter` and `fold` do.
- **`vo spec status` says what holds a requirement back.** `tick` with a passing test is still `unproven` while `tick/speed` is,
  and a line under it now says so: `held back by tick/speed`. In JSON it is `held_back_by`, with all of them.
- **`_` as a parameter of an anonymous function:** `map_err(r, fn(_) => "no number")`. It was E0110.
- **`expect(false)` no longer warns (W0603).** It marks the branch a test must not reach, such as `case err(_)`.
- **Requirements have names instead of numbers in what vo shows:** `vo init web` writes `items/refused` in its `vo.spec` where it
  wrote `FR-003`, and the reference and `vo explain` do the same. The rules for an ID are unchanged, so `FR-003` works as before.

## 0.47.0

- **What may stop a command that worked in 0.46.0:** a folder or file vo is not permitted to read. `vo check DIR`, `vo fmt DIR` and
  `vo test DIR` left out such a folder below DIR, `vo test` printed `0 passed, 0 failed` when it could not read `tests/` or a
  file in it, and `vo run` and `vo build` went on without migrations they could not read. Each is now T0002 (exit 66). Name
  the folder with the program (`vo check src`) when another one beside it, such as a database's, is closed to you.
- **Fixed: a worker that asked `http.stopping()` was ended by the stop when every process of the program got the signal**, as
  `systemd` and Ctrl-C send it. It now finishes, as it did when only the program got it.
- **Parquet files: `std.parquet`.** The typed, compressed tables of DuckDB, Spark, pandas and warehouses.
  `parquet.open_table(path, max_bytes)` reads a file's description, `each_row` gives its rows as your records, reading only the
  columns they have, and `read_column` one column of a file you don't know; `record_text` writes the record that fits a file.
  `write_rows`, or `create`, `add_row` and `finish` for more rows than fit in memory, write one. Lists, maps and structs in a column, and
  Zstandard, are not read.
- **Numbers of binary formats in `std.bytes`:** `from_uint_le` and `to_uint_le`, least significant byte first, and
  `float_to_bits` and `float_from_bits`.
- **`http.fetch`: a URL that somebody else chose.** For link previews, feeds and imports. It connects to public addresses only,
  checked where the connection is made, follows redirects under the same check, and stops at the time and size you
  state. `get`, `post` and `send` are as they were.
- **Fixed: a TLS server could keep a client past its time limit.** One that sent session tickets without end was read
  without end, by `http.get`, `std.tcp` and every other TLS client, and `--timeout` didn't stop it either. Each read now
  checks both limits.
- **Forms with files: `web.form_parts` and `http.multipart`.** `form_parts(r)` takes a `multipart/form-data` body apart, as
  browsers, `curl -F` and webhooks send it, in a route made by `on_upload`; `part` and `part_text` read one field.
  `multipart(parts)` makes such a body for `post_bytes`. A damaged form is answered 400.
- **`text.find_from` is as fast as `find`.** It compared at every position in vo before.
- **Writing gzip: `bytes.to_gzip`, and compressed answers: `web.compressed`.** `to_gzip(b)` is what `from_gzip` and the gzip
  tool read, about as small as `gzip -6` makes it. The step `web.compressed("/reports")` sends text and JSON answers under a
  path compressed to clients that accept it. It is never on by itself: compressing a secret together with text a stranger
  chooses gives the secret away.
- **Encrypting data: `crypto.seal` and `crypto.unseal`.** `seal(key, data, "users/42/totp")` encrypts a secret a program must
  read again, such as an API key in its database. `unseal` gives it back only with the same key and the same context, else
  `err("cannot unseal")`. It is XChaCha20-Poly1305, from the Monocypher library already in vo.
- **Rate limits: `std.shared` and `web.rate_limit`.** `web.rate_limit("/api", shared.limit("api", 10, 60000), key)` is a step
  that lets each caller make 10 requests a minute and answers the rest with 429 and `Retry-After`. All workers of
  a server count together, in memory. `shared.take(limit, key)` is the same for anything else. Both need the new effect
  `shared`, since one request can now see what another left. `web.peer_address(r)` is the caller's address without its port.
- **`std.cli` reads the command line into a record.** `cli.parse_args(args(), options)` checks flags as `from_json` checks a
  body: the field `max_output: int` is `--max-output 5`, with its `@default` and limits, and every problem is in one `err`,
  which names the closest flag for a misspelled one. `cli.command` picks a command and `cli.usage` writes the usage text from the same record.
- **`vo check` no longer runs out of memory beside many folders.** Several unknown names in a program next to a large folder
  such as `node_modules` could end in T0003 instead of their errors. The same is fixed for `vo check`, `vo fmt` and `vo test`
  of a folder, and for `embed_dir`, with 20,000 folders or so below it.
- **A misspelled name is reported as one beside many `.vo` files.** With more than some 256 of them below the entry file, it
  gave "one file too many: a program has at most 256 files", since the search for a file to import counted each as the program's.
- **`vo check DIR` checks every folder.** One nested more than 64 levels deep made it leave out others without a word; `vo fmt`
  and `vo test` did the same.
- **`embed_dir` refuses a path with control characters.** With a NUL in it, the path could make the checker list a folder
  outside the repository (names only, no contents). A folder whose names cannot be read is now E0218 rather than taken as
  empty or complete.
- **Large requests no longer stop a server that is short of memory.** With `--max-memory 64`, one 16 MiB request ended the
  server with R0006. At the default limit, many at once could do it when the program held some 250 MiB itself. The server now checks that
  a request fits beside the program's own data before it takes it, and answers 503 when it doesn't. It also makes two
  copies fewer of each request.
- **Fixed:** a setting called `body` that isn't text could not come from the environment with `web.load_settings`.
- **Fixed:** `vo doc` left `std.udp` out of its list of modules.

## 0.46.0

- **What may change a program written for 0.45.0:** `embed_dir` is a builtin now, so a program that has a function or variable
  of that name must rename it.
- **Faster on x86-64 and ARM64:** vo now translates a program's functions to machine code when it starts (spec 144). What programs
  print, their errors and their recordings are the same. Programs that run mostly in vo's own code are about 2× as fast on
  the geometric mean on x86-64:
  - reading text character by character 2.6×, function calls 2.5×;
  - arithmetic loops, records, generic functions and function values 2×;
  - a mix of list work with `sort` 1.3×, building text 1.1×;
  - counting in maps, and servers that mostly parse HTTP and query SQLite, about as before.

  On ARM64 the mean is 1.8×. A program starts about 0.4 ms later (measured on x86-64). Nothing to turn on. RISC-V runs as
  before, and so do `--trace`, `--coverage`, `--mutate`, and systems that refuse executable memory. Tests that are mostly
  loops can therefore take about 5 times as long with `--coverage` as without.
- **`vo run --port N`** (`--vo-port N` for a built executable) serves HTTP on another port than the declared one, without a
  change to the source or `vo.effects`: for two copies beside each other, or a port that is taken. Who can reach the server stays
  as declared.
- **`embed_dir("web", ["html", "js"])`** puts a folder's files into the program, as `embed_bytes` does one: a map from path to
  bytes of the files with these endings. `web.embedded(files, name)` answers a request with one of them and its content type.
- **Shorter `vo.effects`:** the record no longer lists pure functions and tests, so it changes only when a program's effects
  do. A function that is not listed counts as pure, as before: when it gains an effect, `vo check` reports E0504. Records with
  `pure` lines are still read, and the next `vo effects --update` leaves those lines out. The record that `vo effects FILE`
  prints is shorter too; its first lines, for `main` and the tests, are the same.
- **A keyword as a field name** (`result: int;`) is now one error, which shows how to keep the word as the JSON key:
  `@json("result")` above a field with another name.
- **`case _` in a `match`** is now reported as one error that says to write `else`, with a fix.
- **Fixed, the fix of E0505** (an anonymous function that captures a `var`): in the condition of a `while` it copied the
  variable once, before the loop, which could then never end; now it copies on every pass. In an `else if`, and
  in a function inside another's `=> expr`, it gave text that does not parse; now the copy goes before the whole statement.
- **Fixed, a crash:** a generic function that calls itself without end crashed `vo` when the stack was full; now it stops
  with R0005, as other functions do.
- **Fixed, memory:** a generic function that calls itself or another one that calls it back left some memory behind with
  every call, so millions of calls ended with R0006 (out of memory) or slowed a server down. Now they leave none.

## 0.45.0

- **Fixed, access control:** `web.bearer_auth` and `web.api_key_auth` passed on whatever text the check returned, and
  `security.current_user` reads a user in JSON as that user. Where users choose their own names, one named
  `{"name":"eve","roles":["admin"]}` got the role. Such a text is now a user of that name without roles.
- **What may change a program written for 0.44.0:** a check that returned a user in JSON on purpose, to give roles, no
  longer does. Give roles with `security.secure` and one of its ways of signing in. Any other text is passed on as before.

## 0.44.0

A sweep for bugs in what changed since 0.13 found 76; 74 are fixed. The most important:

- **Fixed, memory:** a program that passes `vo check` could crash or corrupt its memory when it compared, rendered or copied generic
  records; so could a matrix with an absurdly large size, which now stops with R0006.
- **Fixed, servers under clients that do not behave:** connections that flood pongs, never read their answers, send
  empty messages or never finish a large one could stop a server from answering, end it with R0006, or hold up its stop
  past `--drain` and past a second signal. A worker killed at the wrong moment could hang the server.
- **Fixed, stopping an HTTPS server:** the answers it was sending were cut off. They are now sent whole, within the
  drain. A 413 or 431 no longer gets lost over HTTPS, and a clean stop ends a TLS read.
- **Fixed, SQLite:** a text or blob too large for SQLite's memory was stored as NULL with `ok`; now it is an `err`. A
  repeated `select *` gave values under the wrong names after the table changed. A migration that stopped with a runtime
  error made every later transaction fail. `Changes.changed` is 0 for a statement that changes no row.
- **Fixed, credentials:** `Set-Cookie` and `--redact` headers could stay in clear in test recordings when a head came
  in pieces or after a 1xx answer. Record such tests again, and look through recordings you have shared. After a failed `start_tls`
  nothing can be written in plain text: the connection is `closed`.
- **Fixed, sign-in:** signing in with an old session's cookie removed the new session. A rule whose path ends in `/`
  covers what is below it; before, it matched nothing, and the next rule decided. An account without a password no longer
  answers faster than an unknown name. `start_session` keeps the account's name, not the one it was given.
- **Fixed, `vo test`:** it could crash when two tests use an `entry:` path, and the end of the input, TLS pairs and UDP
  names carried over from one test to the next. A damaged recording is T0008, not a crash.
- **Fixed, tools:** `vo edit` works in programs with a `tests/` folder; `vo impact` and `vo check` no longer crash on some
  diffs and failed imports; the E0402 fix no longer joins two patterns.
- **Fixed, library:** `parse_time`, `resolve_url` and others give an `err` for text that is not ASCII, where they stopped
  the program; `start_of` and `end_of` are right up to year 9999; `html_unescape`, `path.clean`, `glob_match` and
  `from_base64url` are fast on hostile text. F1 to F5 work on the Linux console.
- `security.current_user` now says that a check for `web.bearer_auth` must not pass on a name its users choose
  freely: a name that is a user in JSON is read as that user, with its roles.
- **What may change a program written for 0.43.0:**
  - A file scope that leaves the repository, or would read as an anchor (`./home:x`), is refused (E0506), and `entry:..` counts as wider than `entry:`.
  - `value_or` on a `result[void]` is E0301.
  - `pragma foreign_keys` in a migration file is refused. It did nothing there, so rebuilding a table deleted the rows that refer to it.
  - `embed` in a file of `tests/` is relative to that file, as documented.
  - `tcp.serve_tls` with the pair of a running HTTPS server is `err(invalid)`: load the pair again with `http.tls`.
  - A test that uses UDP and is not the first to do so must be recorded again.

The whole list is in [`docs/reports/bug-sweep-2026-12-28.md`](docs/reports/bug-sweep-2026-12-28.md).

## 0.43.0

- `json.encode` writes the text directly and takes about a third of the time. A NaN inside a `Json` value made by
  hand is now `null` in its place; before, the whole text was `null`.
- JSON answers and requests, `from_json`, `==`, `clone` and `sqlite.row_as` go over a record's fields once. They
  searched from the first field for each one, so records with many fields, or comments between them, were slow:
  reading JSON into records of 40 fields with comments takes a sixth of the time, and `clone` of them as well.

## 0.42.2

- The results of pure calls are remembered (spec 140). A function without effects that takes one to four
  numbers or bools and returns one, called again with the same arguments, answers from a table: `fib(38)`
  takes 1 ms instead of 1 s. Nothing to turn on. A function whose arguments don't repeat stops being
  remembered after a few thousand calls. Programs that don't repeat such calls run as fast as before.
  A recursion that stopped with R0005 can now finish when its calls repeat. Not under `--trace`,
  `--coverage` or `--mutate`.
- `sqlite.row_as` and `query_as` are faster: a row whose columns are the record's fields, each of its type,
  becomes the record directly. Reading 200,000 rows took 0.12 s instead of 0.22 s. Errors are the same.
- Collections no longer read through the program's own syntax and types, which hold nothing the collector
  needs. A server with little live data gains most: 17% less CPU per request in one, whose collections read
  37 MB to manage 160 KB.
- Fixed: a server's first WebSocket conversation or event stream could get other bytes of the server's
  memory in place of the answer, when a collection came at that moment.
- Fixed: a server could end with R0006 when several WebSocket clients sent large messages at once under a small
  `--max-memory`. Messages still arriving now count toward the quarter of the limit that waiting messages may
  use; past it, clients in the middle of a large message wait their turn.
- Fixed: `sqlite` could end the program with a false R0006 instead of returning the error about the wrong number of
  parameters, and `std.terminal`'s size could be wrong, when a collection came at that moment.
- The reference no longer says that a function without `uses` always gives the same result: `std.workers`
  needs no effect, and its answers depend on other processes and on time.

## 0.42.1

- A generic call whose effect parameter only function arguments determine, next to others that the
  expected type binds, checks again as it did in 0.41.0 (spec 139). 0.42.0 gave it the expected type's
  leftover fixed effects and refused the function arguments with E0502. A set with several effect
  parameters now binds them from another set only one to one.

## 0.42.0

- A type whose effect argument has two or more effect parameters, such as `Box[int, uses D, X]`, can be
  passed from one generic function to another (spec 138). It was refused with E0301 naming two types that
  print the same. The parameters bind one to one, in the order they are declared, after those an earlier
  argument already bound.
- E0301 says which type parameter differs when the expected and the found type print the same.

## 0.41.0

- `security.end_session(b, p, ctx, r, answer)`: signs a browser out and answers with `answer`, for a
  sign-out of the application's own, such as a fetch that expects 204 (spec 136). The counterpart of
  `start_session`; `browser_routes`' sign-out does the same and answers 303.
- `Account.data` and `User.data`: the application's own text about a user, such as JSON with its id and
  group (spec 137). `find_account` fills it, and operations get it in `User.data` on every request
  signed in by a password, Basic or a browser session. A token carries only the name and roles, so its
  user's `data` is `""`.
- **What may change a program written for 0.40.0:** every `new security.Account { ... }` and
  `new security.User { ... }` needs the new field (E0214, whose fix adds `data: ""`). The `X-Identity`
  JSON now has a `"data"` key, and `current_user` still reads it without one.

## 0.40.0

- `security.start_session(b, p, ctx, r, name, next)`: signs a browser in with the same session and cookie
  as `browser_routes`' password form, for a sign-in proved another way, such as an OpenID Connect
  callback (spec 135). The account must exist and be enabled. An account with `password_hash: ""` signs
  in only this way.

## 0.39.0

- TLS through a relay, for peers that can't be dialed (spec 133). Both peers dial the relay, and TLS runs
  end to end over the connections it joins:
  - `tcp.serve_tls(c, tls)`: the server side of TLS on a dialed connection, with what `http.tls` returned.
    The handshake happens in the connection's first reads and writes, as on an accepted TLS connection.
  - `tcp.start_tls_pinned(c, pin, timeout_ms)`: `start_tls` with `connect_pinned`'s check of the
    server's certificate, returning once the TLS hello is sent.
- `old(e)` in an `ensures`: the value of `e` when the function started, so a contract can say what a
  function does to its arguments (spec 134): `ensures a.balance == old(a.balance) + amount`.
  - Evaluated once per call, after the `requires` pass. A list, map or record is deep-copied, so prefer
    `old(len(xs))` to `old(xs)`.
  - A failing `ensures` shows each `old(...)` in its trace, beside the parameters.
  - New errors: E0606 (`old(ret)`), E0607 (`old` inside `old` or an anonymous function) and E0608
    (`old(...)` outside `ensures`). `old` is not a keyword: elsewhere it is an ordinary name.

## 0.38.0

- `std.udp`: UDP datagrams over IPv4, enough to ask a home router to forward a port over UPnP or NAT-PMP
  (spec 132). Every call needs `net`.
  - `open_udp()`: a socket on a port the system chooses. `close_udp(s)` closes it.
  - `send_datagram(s, host, port, data)`: one datagram, to a multicast address such as SSDP's
    `239.255.255.250:1900` too. The destination is checked against the grant's `net` scopes, as a TCP
    connection's is.
  - `receive_datagram(s, timeout_ms)`: the next datagram with its sender, as `a.b.c.d:port`.
  - `local_address(host, port)`: this machine's address on the way to `host`.
  - Recorded runs replay without a network.
- A file access under a scoped grant (`file.read("data/")`, `home:...`) no longer resolves the same
  paths over and over (spec 131). It resolves its path once, and each scope's root once per process,
  confirmed on each use with one `statx`.
  - For 1,000 reads under `home:svorm/` with HOME 6 components deep: 54,001 `readlinkat` calls became
    14,014.
  - What is allowed is unchanged, including after a scope's directory is replaced by a link while the
    program runs.

## 0.37.0

- Faster function calls and loops (spec 125), with no change to what programs print, their errors or
  their recordings. On programs that run mostly in vo's own code, against 0.36.0:
  - about 1.2× on the geometric mean;
  - naive recursive `fib` 1.48×;
  - a character-by-character parser loop 1.72×;
  - `map` and `fold` with lambdas 1.18×.

  Programs that spend their time in maps, strings, HTTP or SQLite were already within about 1.5× of
  Rust and Java, and are unchanged.
  - **Calls:** a direct call reaches its function's code directly.
  - **Conditions:** `and`, `or` and `not` in a condition compile to jumps, and comparing a `str` with a
    literal is one instruction.
  - **Callbacks:** `map`, `filter` and `fold` call their function without leaving the interpreter's loop.
- **What may change a program written for 0.36.0:** the value stack is 40 MiB instead of 32 MiB, so
  deep recursion stops with R0005 later than before, never sooner. Recursion through `map`, `filter` or
  `fold` callbacks stops on that stack now, also deeper than before.
- Fixed: `tcp.connect_pinned` could report a wrong pin itself, rather than on the first read or write
  as 0.36.0 says, when the server answered before the call returned (a server on the same machine).
  It now only sends its hello, whatever has already arrived.

## 0.36.0

- **What may change a program written for 0.35.0**: `tcp.connect_pinned` now returns once the connection
  is made and the TLS hello is sent. The rest of the handshake happens in the connection's first reads
  and writes, as on an accepted TLS connection (spec 130). Two peers whose loops dialed each other at the
  same moment used to wait on each other until both limits ran out. A wrong pin or a failed handshake is
  now `tls(...)` on the first read or write, not on `connect_pinned`, and the connection is then closed.
- On a TLS connection whose handshake isn't done yet, dialed pinned or accepted, a write no longer waits
  for the handshake: it keeps up to 64 KiB to send when the handshake is done, in the connection's next
  read or write. A larger write waits for the handshake within its own limit, as before.

## 0.35.0

- **What may change a program written for 0.34.0**: on a TLS listener, `tcp.accept` now returns as soon as
  a client connects. The handshake happens in that connection's first reads and writes, within their
  limits (spec 129). A client that connects and sends nothing used to hold `accept` for its whole limit,
  so one cheap connection could stall a server's loop. A failed handshake, such as a plain-text client,
  is now `tls(...)` on the first read instead of on `accept`.
- `tcp.connect_pinned(host, port, pin, timeout_ms)`: TLS to a peer known by its certificate's SHA-256 rather
  than by a certificate authority (spec 128). The peer's own certificate must have that hash and must be
  self-signed with the CA bit, as `tcp.self_signed` and `openssl req -x509` make it, and current. The
  server must hold its key. The trust store and the host name aren't consulted, and no `--ca-file` is
  needed. Verification stays as strict as `connect_tls`'s, with the pinned certificate as the only root.
  `tcp.fingerprint(pem)` gives a certificate's pin, as `openssl x509 -fingerprint -sha256` does.
- `tcp.self_signed(name)` makes a peer's identity: a P-256 key and a self-signed certificate with no expiry,
  as PEM texts for `http.tls`, and its pin. It needs `entropy`, and under `vo test` it gives the same result
  every run. `fs.write_private(path, b)` writes a file atomically with mode 600 from the start, for keys
  and other secrets. Five more files of the vendored Mbed TLS 4.1.2, unmodified, are now built in, for
  certificate writing.

## 0.34.0

- W0702 no longer counts tests and properties against a file's 400 code lines, so tests can sit next to
  their code, as W0705 asks, without pushing the file over. A file with its tests is held to 800 code
  lines, the limit of a file in `tests/` (spec 127). An `@allow("W0702", ...)` that the new count makes
  unnecessary is reported as unused (W0706).
- Docs:
  - `tcp.TcpError` shows how to test for one case with `==`.
  - The determinism guide explains that the test clock moves on every reading.
  - `vo fmt`'s page says `--check FILE` doesn't follow imports.

## 0.33.0

- Ed25519 signatures (RFC 8032) in std.crypto: `ed25519_keypair()`, `ed25519_sign(secret, message)`,
  `ed25519_verify(public, message, signature)` and `ed25519_public(secret)` (spec 126). Unlike an HMAC,
  whoever checks a signature can't make one, so a program can publish signed updates to readers it
  doesn't trust. The secret is the 32-byte seed; `verify` answers `false` for a malformed key or
  signature. The signing code is Monocypher 4.0.2 (CC0), vendored under `third_party/monocypher`.

## 0.32.0

- **What may change a program written for 0.31.0**: `http.Request` and `http.BytesRequest` have a new field,
  `peer`, so a request built by hand with `new http.Request { ... }` needs it. The error (E0214) names the
  field and its fix adds `peer: ""`, which keeps the old meaning (spec 124).
- A served request's `peer` is the client's `"a.b.c.d:port"`: the other end of the TCP connection, the same
  as `tcp.Conn.peer`, over TLS too. It is never taken from `X-Forwarded-For`. `web.request` gives `""`, and a
  test sets an address with `set r.peer = ...`. Recordings keep it, and a recording made before 0.32.0
  replays with `""`.

## 0.31.0

- `fs.replace_file(from, to)`: moves a file over another in one step, syncing its data first, so a reader of `to`
  never finds it missing (spec 123). A file assembled on disk, too big to hold in memory for
  `write_atomic`, now replaces its target without first deleting it. `rename` still refuses an existing
  target.
- `tcp.wait(conns, listeners, timeout_ms)`: sleeps until a connection has something to read or a listener
  has a connection waiting, and returns their indexes (`tcp.Ready`), using no CPU while all are idle
  (spec 121). Before this, a program read each connection in turn with a 1 ms limit, which cost about 1 ms
  per idle connection on every round. At the stop (after `http.stopping()`) the wait ends with nothing
  ready. Part of a frame left by a read that timed out isn't ready until more bytes arrive, so a peer that
  stops halfway can't keep it spinning. Every std.tcp function that takes a time limit now says in its own
  doc that 0 means 600000.
- A dialed `tcp.Conn[uses net]` and an accepted `tcp.Conn[uses serve]` both fit `tcp.Conn[uses net, serve]`,
  so one list can hold both (spec 122). Lists don't widen: `list[Conn[uses net]]` is still not
  `list[Conn[uses net, serve]]`. Other types with effect arguments stay exact. A list literal with an
  expected type checks each element against it.

## 0.30.0

- **What may change a program written for 0.29.0**: `vo run` gives a program whose `main` uses `serve` no
  default time limit (it was 10 s); `--timeout SEC` still sets one. A program that relied on the default
  to end a server now runs until it is stopped (spec 120).
- Servers written with std.tcp (spec 120): they run until stopped, and once a program has asked
  `http.stopping()`, SIGTERM or SIGINT makes it true instead of ending the program. The wait in progress
  ends as at its time limit, the program's workers get the signal, and the program finishes its work and
  ends itself. A second signal or `--drain` ends it as the signal would; a program that never asks ends
  at the first signal, as before.
- `bytes.from_uint_be(n, width)` and `bytes.to_uint_be(b, at, width)`: unsigned big-endian numbers of 1 to
  8 bytes, as binary formats and network protocols write lengths, ports and counts (spec 118). A number
  that does not fit its width, or a read past the end, stops the program with R0007.
- `fs.read_at(path, offset, n)`: up to n bytes of a file from a byte offset, without reading the rest
  (spec 119).
- The doc comments of `http.serve_workers_background` and `web.serve_app_background` say what
  `with_teardown`'s already did: with a setup from `http.with_teardown`, the background function sees
  `stopping()` at the stop and is waited for, so it can finish its work; without one it is ended at once.

## 0.29.0

- **What may change a program written for 0.28.0**: `decimal.allocate` gives the left-over units to the
  parts with the largest remainders (the earlier part on a tie), where it gave them to the first parts:
  splitting 1.00 by `[1, 2]` gives 0.33 and 0.67, not 0.34 and 0.66. The parts still sum to the amount,
  each within a unit of its share; `split_evenly` is unchanged.
- `vo edit rename` and `vo edit add-field` refused every edit of a program importing std.text or std.json
  (T0006, the modules' own builtins reported as undefined): the check of the edited program lost which
  files are the standard library's. Fixed.
- std.time: `http_date`, `parse_http_date` (all three HTTP date forms), `mail_date`, `weekday_name`,
  `month_name` and `ago` (spec 117).
- Small helpers (spec 117): `crypto.sha256_hex`, `random_token` and `same_text`; `bytes.to_text_lossy`
  (U+FFFD for bad UTF-8, as the WHATWG decoder), `from_latin1` and `without_bom`; `math.floor_div` and
  `floor_mod`; `json.quote` and `json.encode`.
- std.security: `sign_webhook` and `check_webhook`, HMAC-SHA256 webhook signatures with a timestamp
  window against replays (spec 117).
- std.csv, a new module: `parse_csv` and `write_csv` for RFC 4180 text with `,` or `;`; and
  `text.fill_template` for `{name}` templates, whose err names a missing value (spec 117).

## 0.28.0

- **What may stop or change a program written for 0.27.0**:
  - `text.align_left` and `align_right` pad to a width in terminal columns (`display_width`), not
    characters: ASCII is unchanged, and `align_left("日本", 4)` no longer adds spaces.
  - `http.Url` has a field `user`, the part before `@`: add `user: ""` to a `new Url { ... }` (E0214 says
    so, and `vo check --json`'s fix inserts it).
    `parse_url` now reads a user part and an `[IPv6]` host (without brackets in `host`), where it gave
    "bad host" and "IPv6 addresses are not supported"; the clients (`get`, `post`, `send`, ...) refuse a
    URL with a user part, `err("credentials in a URL are not sent: URL")`, and still do not connect to
    an IPv6 host.
  - `fs.set_mode` sets a directory's bits too, where it gave `err("not a regular file")`.
- Text (std.text): `html_escape` and `html_unescape` (the HTML 4 entities, `&apos;`, numeric
  references); `truncate`, `fit_columns` and `wrap` by terminal columns, never splitting a character
  from its marks, an emoji sequence or a flag; `is_letter`, `is_digit`, `is_space`; `has_control` and
  `strip_control`; `squish`, `slug`, `distance` and `closest` (for "did you mean").
- HTTP (std.http, std.web): `form_encode` and `with_query` from `Pair`s, `header_in` for any header
  list (a `BytesRequest`'s too), `resolve_url` (RFC 3986), `bearer_token`, `text_reply`,
  `with_response_header`.
- `std.path`, a new module without effects: `base`, `dir`, `stem`, `ext`, `clean`, `join_path` (an
  absolute part is joined under, never instead of, the first), `relative`, `glob_match` (`*`, `?`, `**`).
- Files (std.fs): `write_atomic` (a reader sees the old file or the new one whole), `delete_tree`,
  `copy` and `copy_tree` (bits kept; a private file is never written readable), `walk_relative` (with
  directories to skip), `real_path`. Recordings gain the events `write_atomic` and `real_path`.
- `workers.retry(options, worth_retrying, f)`: capped exponential backoff with full jitter, a number of
  attempts and a time budget, for any error type; `backoff_ms` and `supervise` (restart a worker loop).
- Intervals in std.collections (`Interval`, `interval`, `overlaps`, `in_interval`, `merge_intervals`,
  `subtract_intervals`, half-open); `top_k_by`, `unique_by`, `partition`, `chunks` in std.lists;
  `parse_duration` and `duration_text` (`"1h30m"`), `start_of` and `end_of` a day, week, month or year
  in a zone, and `add_business_days` and `business_days_between` in std.time (spec 114).
- `crypto.sha1` and `crypto.hmac_sha1` (RFC 2104), for the formats that require SHA-1 (TOTP two-factor codes,
  older webhook signatures, OAuth 1.0a); `bytes.to_base32` and `from_base32` (RFC 4648, unpadded, either case),
  as authenticator apps take a secret (spec 116).
- `std.matrix` (spec 115): `Matrix` (row-major `data`), `zeros`, `identity`, `from_rows`, `to_rows`,
  `transpose`, `matmul`, `mat_vec`, `dot`, `norm`, `nearest(m, q, k)` (cosine ranking, for stored
  embeddings), `solve` (LU with partial pivoting) and `least_squares` (Householder QR). The loops run in C;
  every result is defined to the bit and equal on every platform. Ranking 10,000 embeddings of 1,536 floats
  takes about 10 ms.

## 0.27.0

- A file scope may name a file: `file.read("app.toml")` grants that one file, `file.write("report.txt")`
  may create it and `file.delete("app.lock")` may remove it. Such a scope compiled before but did not
  work: `info` said the file was missing and reading or writing it failed. Whether a scope is a file or a
  directory is what is on the disk when the program runs, as `"data"` and `"data/"` are the same scope.
  `vo fmt`, `vo.effects` and messages show a scope as it was written: `"app.lock"`, where they showed
  `"app.lock/"`, and `"data"` stays `"data"` where `fmt` added the slash.
  A scope directory is still never removed. SQLite writes a journal beside a database, so a database
  still needs a scope for its directory.

## 0.26.0

- **What may stop or change a program written for 0.25.2**: a file path that is inside the scopes as
  written but that a symbolic link leads out of is now `err("link outside the scope")` (from
  `read_file` and `write_file`: `"cannot read PATH: link outside the scope"`) instead of R0010, so a
  program that walks a tree holding such a link can report it and go on, where it stopped with exit 70.
  Nothing outside the scope is read or written either way; a path outside as written (`..`, absolute)
  is still R0010. The same holds for every `std.fs` function, SQLite's `open` and a process's working
  directory, and a literal such path is no longer E0503 at `vo check`.
- `std.fs.mode(path)` gives a file's or directory's permission bits as three octal digits, such as
  `"644"`, and `std.fs.set_mode(path, bits)` sets a regular file's, such as `"600"` for a private file
  (vo creates files as 644). With them a build tool's cache restores outputs with their permissions.
  `set_mode` and `set_executable` now also change a file its owner may not read.

## 0.25.2

- E0110 for a method call (`r.is_ok()`) no longer offers a fix to a function that does not exist: when
  no function by that name is in scope, the message says so and there is no fix, where it suggested
  `is_ok(r)` and following that gave E0201. `xs.len()` still gets the fix `len(xs)`.

## 0.25.1

- A test whose server, worker or task logged more than its pipe held could time out: the records went
  up a pipe the test read only when it received from that process or ended, so a full pipe held up the
  server's answer. Pipes are 64 KB when the user's pipe budget is used up, as with several `vo test`
  runs at once. The records now go straight into the test's output, in order with the test's own.

## 0.25.0

- **What may stop or change a program written for 0.24.0**: `embed` and `embed_bytes` are builtins, so a
  function by either name is E0202 and a local E0203. An `entry:` scope that climbs with `..` is E0506
  when the only git repository above the entry file is at or above the home directory (a home kept in
  git); it counted as the program's repository before.
- `embed("PATH")` gives a file's text and `embed_bytes("PATH")` its bytes, read once when the program is
  checked: the program needs no `file.read`, and `vo build` carries the files in the executable. PATH is
  a literal or a constant, relative to the file that names it, inside the entry file's git repository (or
  its directory without one); at most 16 MiB a file and 64 MiB in all. `embed` may be a constant's value
  and may stand where a literal is required, so `sql(embed("report.sql"))` checks the file's SQL. A
  changed embedded file is a changed program for replays, `vo test --results` and `vo impact`. Mistakes
  are E0218 (new) (spec 111).

## 0.24.0

- **What may stop or change a program written for 0.23.0**: nothing known.
- std.fs `modified(path)`, when a file or directory last changed, in milliseconds since 1970, and
  `executable(path)`, whether a file's owner may run it (file.read); `set_executable(path, on)` (file.write)
  lets whoever may read a regular file run it, or no one. A build tool compares times instead of hashing
  every file, and keeps an output's executable bit without a shell (spec 110).
- `vo replay` of a run that R0010 stopped because a path inside the scope was a link out of it stops with
  the same R0010; it was R0014, naming the path twice.

## 0.23.0

- **What may stop or change a program written for 0.22.0**: `value_or` is a builtin, so a function by
  that name is E0202 and a local E0203. A program file that imports a file of its `tests/` folder is E0217. Under `vo test`, what a worker, a server or a task the test started
  logs is the test's output (shown under a test that did not pass), no longer on stderr.
- `value_or(r, default)`: a result's `ok` value, or the default on `err`, for any error type; the result's
  type may come from the default (`value_or(json.from_json(j), new Page {...})`) (spec 101).
- std.text `find_from(s, sub, from)`, std.lists `concat(xs, ys)`, std.json `covers(whole, part)` (the
  fields and elements of `part` are in `whole`: for checking a few fields of a reply). `==` on `Json`
  values already compares objects without regard to key order; std.json now says so (spec 102).
- A test or property, and any function in the program's `tests/` folder, may have 100 statements before
  W0703, and a file in `tests/` 800 code lines before W0702; the messages name the limit (spec 103).
- E0504 and E0514 note each function that brings in an effect once, at its first call, with the number of
  other calls; they had a note per call (spec 104).
- A test file imports a module of `tests/` as `import tests.x;` (`tests.support.x` in a folder under it):
  a place for helpers the tests share. Its imports resolve as the entry file's do, and it is held to the
  test limits; the program's own code cannot import it (new E0217) (spec 106).
- A function of the program's `tests/` folder may use `expect` and `expect_eq`, so a test helper checks
  its own steps; a failure there names the check and the test's call (`called from the test at ...`,
  `called_at` in JSON), and a test calling such a function is not W0602 (spec 107).
- `vo test --results FILE` writes each test's result after the program's fingerprint, and
  `vo spec status --results FILE` reads them instead of running the tests again; T0017 (new) when the
  program changed since or a test it needs has no result (spec 108).
- A file scope may start at the entry file's directory, `"entry:../web/"`, and `std.fs.entry_path(p)`
  builds paths there: the same files wherever the program is started. Its `..` components come first and
  stay inside the git repository that holds the entry file (E0506); a built program has no entry file
  (spec 109).
- `time.advance(ms)` moves a fixed clock (every `vo test`, `--clock-ms`) as `sleep` does, workers' and
  servers' clocks with it, and says so where a test needs a later time; with the real clock it is R0007
  (spec 105).

## 0.22.0

- A program's tests may be in files under `tests/` beside its entry file (`src/tests/*.vo` for
  `src/main.vo`). They import as the entry file does, so they reach every module of the program; `vo test`
  runs them after the program's own, `vo check` and `vo effects` check and record them
  (`tests/NAME.vo:...`), W0705 does not report them, and `vo run` and `vo build` leave them out: the
  place for tests that reach across the program, such as end-to-end tests of a service (spec 100).

## 0.21.0

- **What may stop or change a program written for 0.20.1**: under a fixed clock (`vo test`, `--clock-ms`),
  a worker now sees the time the program or test slept; it saw only the clock's value when it started.
- A test's `time.sleep` moves the clock of the workers it started, and of the servers they run, so an
  end-to-end test can let time pass for its server (a token from an earlier second, an expiry). A worker's
  own sleep still moves only its own clock (spec 099).

## 0.20.1

- **What may stop or change a program written for 0.20.0**: nothing known.
- A package pinned at a directory outside the program's (`vo package main.vo e2e ../src`) is named
  `@NAME/path.vo` in `vo.effects`, as one inside is; it was named by its absolute path.
- W0705 no longer reports a test that calls a package's functions: it tests the package (with code of
  the program's to run it on), and it cannot move into the package.

## 0.20.0

- **What may stop or change a program written for 0.19.0**: nothing known.
- `vo init [TEMPLATE]` starts a project in the current directory from a template built into `vo`:
  `hello` (the default: a pure function, its test and a `main`) or `web` (a JSON service on SQLite under
  `data/`, its routes tested without a network, with `vo.spec`). The project passes `vo check` and
  `vo test` as written, and `vo init` prints the commands to run next. It never overwrites: if a file it
  would write exists, it names them all and writes nothing (new T0016). `vo init --list` lists the
  templates (spec 096).
- Serving on a free port: `tcp.serve_address(l)`, with `l` from `tcp.listen("0")`, is an address every
  serve function (`http.serve`, `serve_workers`, `web.serve_app` and their forms) accepts in place of
  `"PORT"`. The port is known before serving starts, so a test can serve its app in a worker and send it
  requests with no port number written anywhere (guide: "Serving on a free port"). The server owns the
  listener from then on. A TLS listener is refused. Serving now flushes what the program printed before it
  starts. The refusal of a bad serve address, `"0"` among them, now names this way (spec 097).

## 0.19.0

- **What may stop or change a program written for 0.18.0**: an absent key for an `option.Option[T]`
  field now reads as `none`, as `null` does; it was `missing`. A JSON input (`from_json`, a std.web
  body) that leaves out an `Option` field is now accepted (spec 084).
  A file scope starting `home:` or `config:` now names a directory in the user's home or configuration
  directory, no longer one by that name under the start directory, and a scope starting `~/` is E0506
  (fix: `home:`) (spec 086).
  std.web answers a request with a malformed percent escape (a `%` without two hex digits) with a
  400 problem; it used to keep the `%` as it was. `parse_url` refuses IPv6 literal hosts by name
  (spec 088). `clone` is now a builtin name: a local, parameter or function of that name is E0203
  (spec 089).
- `@json("key")` on a record field names its JSON key, both ways: `to_json`, `json_reply` and std.web's
  answers write it, `from_json` and request bodies read it, and problems name it. Database rows,
  settings and std.web's top-level input fields keep the field's name (spec 084).
- std.json: `from_json_lenient(j)` is `from_json` that skips keys the record does not declare, at every
  depth: for reading another service's answer (spec 084).
- std.bytes: `from_gzip(b, max_bytes)` reads gzip data (one or more members) into at most `max_bytes`
  bytes; damaged data, or more than `max_bytes`, is `err("invalid gzip: ...")` (spec 085).
- File scopes in the user's own directories: `file.write("config:app/")` (`$XDG_CONFIG_HOME`, else
  `$HOME/.config`) and `file.read("home:notes/")` (`$HOME`); `std.fs.config_path(p)` and `home_path(p)`
  give their paths without an `env` effect. Confined at run time as other scopes; under `vo test` each
  test gets its own home, removed when it ends; recordings keep the directories found, so a replay with
  another `HOME` gives the same run (new event `anchor`) (spec 086).
- std.process: `start_detached(program, arguments, vars)` starts a program without a shell and returns
  as soon as it runs; it outlives the call and vo (a session of its own, `/dev/null` streams), and its
  exit status is never seen. `inherited(names)` gives `NAME=value` for the named variables that are set
  (under `env`). Under `vo test` nothing starts and `started()` lists the starts asked for; recordings
  hold a `detach` event and a replay starts nothing (spec 087).
- Small std gaps (spec 088): std.http `percent_encode` (query values), `percent_encode_path` (a path
  segment: keeps `:` and `@`), `percent_decode`, and `parse_url` with its `Url` record; std.bytes
  `to_base64url`, `from_base64url`; std.crypto `uuid4()` (entropy); std.text `display_width` (terminal
  columns, Unicode 16), `trim_start`, `trim_end`, `rfind`. std.web and std.security use them.
- `clone(v)` (a builtin): a deep copy of any value, so `let c = clone(s); set c.text = t;` changes
  only the copy; records, lists, maps and collections are copied all the way down, functions and
  handles kept. Instead of the `new T { ..s, f: v }` syntax the veamo feedback proposed (spec 089).
- Several cases or values may share a `match` arm, `case home, end, insert { }`: every case is still
  named (E0401 still reports one added later); such an arm binds nothing (new E0416). There is no
  `ignore(r)`: dropping an error stays a visible `match` (spec 090).
- A program's doc example may start with statements before `EXPR is VALUE`
  (`#     let b = new Box { n: 2 }; twice(b) is 4`), the form std's examples use; E0605's message
  names it (spec 091).
- R0009's message says when its limit was the default (no `--timeout` given) and how a program meant to
  run longer is run: `--timeout 0` or `vo build` (for a test: `vo test --timeout SEC`) (spec 093).
- `json.from_json_lenient` reads `null` for a field with `@default(v)` as `v`, as it reads an absent key;
  `from_json` and std.web inputs still refuse it (spec 094).
- `vo fmt` writes a call, list or record literal one item per line when an item before its last is a
  function literal with a block body (or holds one): nothing follows a body's closing `}` on its line, and
  no line ran past 100 columns unbroken behind one (spec 095).

## 0.18.0

- **What may stop or change a program written for 0.17.0**: nothing known.
- std.workers: `receive_line_or_first(workers, wait)` waits on standard input and the workers together
  and gives a `LineOrArrival`: a line, as `read_line` gives it, or an arrival, as `receive_first` gives
  it. A line waiting comes first; a partial line is not a line; the end of input is given once.
  Recorded and replayed (spec 081).
- std.terminal (new): `key_mode()` stops the terminal echoing and waiting for Enter, and
  `receive_key_or_first(workers, wait)` gives each key as it is pressed (`Key`: text, Enter, arrows,
  F1–F12, Ctrl with a letter, ...), a resize, or a worker's arrival, whichever comes first; `size()` gives
  rows and columns. The terminal is given back however the program ends (Ctrl-C, SIGTERM and SIGHUP
  included; Ctrl-Z until it continues), except SIGKILL. Piped input is read as keys too; under `vo test`
  key mode and the size say "not a terminal". Recorded and replayed (spec 082).
- std.http: `tls(address, certificate_file, key_file)` gives an address on which every server form
  (`serve`, `serve_workers`, std.web's `serve_app`, event streams, WebSockets, `tcp.listen`) answers TLS
  1.3 and 1.2: HTTPS without a proxy in front. A mistake in the files is its `err`, before anything is
  served; replaced files are used within a minute without a restart; handshakes run beside the server,
  which never sees the key. Recordings hold the file names only (spec 083).
- std.tcp: `accept` shows what the program printed before it waits for a connection (spec 083).

## 0.17.0

- **What may stop or change a program written for 0.16.1**: `to_json`, `json_reply` and std.web's answers
  write a std.option `Option` as `null` (for `none`) or its value (for `some`) instead of `"none"` and
  `{"some": value}`, and `from_json` reads it so (`{"some": value}` is now a problem). A std.web step whose
  prefix ends in `/` now guards the paths it was meant to (see below). `pragma busy_timeout = MS` no longer
  replaces vo's waiting: a run's `--timeout` now also ends a wait for a locked database.
- std.web: a step's prefix ending in `/` (`bearer_auth("/admin/", check)`) covers what the prefix without
  it covers. It used to match no path at all, so `bearer_auth` and `api_key_auth` with such a prefix left
  every route open.
- std.workers: a server's background function (`serve_app_background`, `serve_workers_background`) may
  start workers, a pool for slow work beside the requests; they end with the background process
  (spec 075).
- std.json, std.web: `Option` is JSON's nullable value, both ways, also in lists, maps and request
  bodies (spec 076). `some(none)` of an `Option[Option[T]]` is written `null` and reads back as `none`.
- std.sqlite: a statement waiting for a locked database retries after 1, 2, 4 and 8 ms, then every
  10 ms (it was every 10 ms), up to 5 s; `pragma busy_timeout = MS` sets that limit for the connection
  (0 to 600000, else E0323), and a wait never passes `--timeout` (R0009) (spec 077).
- std.sqlite: WAL mode, `pragma journal_mode = wal`: readers do not wait for a writer, also in other
  processes; PATH-wal and PATH-shm are beside the database, in its scope. A program that may only read
  reads a WAL database through them opened read-only (spec 079).
- std.http: a client that only sends POSTs (or PUTs, ...) keeps its connections too: a kept connection
  also counts as proven once it stayed open 50 ms after its response, and such a request waits for that
  rather than opening a new connection; a server that closes after each response is seen doing so and
  gets a new connection, as before (spec 080).
- Schema migrations (spec 074): a program keeps numbered SQL files in `migrations/SET/` beside its entry
  file; `std.migrations.named("SET")` gives a set, and std.sqlite's `migrate`, `migrate_to`,
  `migration_status` and `take_over` apply, check or take over a database, each file once, in its own
  transaction, noted in the table `vo_migrations`, under the write lock. `vo check` checks the files
  (E0126 to E0129) and applies a SQLite set to an empty database (E0323 in the file); `vo build` carries
  them; `vo impact` lists migrations a change adds, edits or removes; recordings hold each file run. A
  program without `migrations/` is unchanged.
- Checker: an expected type passes through `map_err` (also nested), `try map_err(...)` and the function of
  `map` and `concurrent_map` to a generic call that needs it, so `push(pool, try map_err(workers.start_worker(
  fn(link) { ... }), text))` and `map(xs, fn(i) => workers.start_worker(fn(link) { ... }))` check (spec 078).

## 0.16.1

- **What may stop or change a program written for 0.16.0**: a server whose streamed response sends more
  than 8 interim `1xx` responses or 64 trailer lines is now a malformed response to `send_stream`.
- std.http: `send_stream`'s time limit now bounds sending the request and receiving the head together,
  and the trailers together, so a server can no longer hold the call by sending interim `1xx` responses
  or trailer lines just inside the limit; more than 8 interim responses or 64 trailer lines are a
  malformed response, and a head over 64 KiB is refused while it arrives, not after 16 MiB (issue #1).

## 0.16.0

- **What may stop or change a program written for 0.15.0**: nothing known.
- std.websocket: rooms with state and a tick. `with_rooms(on_message, on_room)` wraps the message
  function of `serve_held` and every form that takes one; `open_room(name, state, members, tick_ms)`,
  `join_room`, `leave_room`, `set_tick`, `close_room` act on rooms, which are also topics. The server keeps
  each room's state (any `S: json`) between calls and hands a room's events one at a time, in order, to
  `on_room` (`RoomEvent`: `joined`, `message`, `left`, `gone`, `tick`, `closing`), which returns the next
  state; a failed call leaves it as it was. Ticks due while a call runs are skipped and counted. At most
  64 KiB per state and 1,024 rooms (`with_rooms_limited`); `room_failed`, `room_closed`, `http_rooms_open`;
  closing calls at a stop with a teardown; `scripted_room`, `room_state`, `room_opened` for tests.

## 0.15.0

- **What may stop or change a program written for 0.14.0**: a `match` on `websocket.Ending` that lists
  every case needs one more arm, `case stopping`; `vo check` says so (E0401) with the fix that inserts it.
- Cleanup when a server stops: `http.with_teardown(setup, teardown)` wraps the setup of `serve_workers`
  and every serve form built on it, and each worker runs `teardown(state)` once at the stop, after its
  last request (and the background process after each run of its function). Giving a teardown also
  gives held conversations their end call (`Ending.stopping`), tells the background function
  (`http.stopping()`, and its sleep ends) and waits for it, and keeps the last third of `--drain` (at
  most 10 s) for that cleanup; the `stopped` record counts what each step did, and a failing teardown is
  logged (`teardown_failed`). Without a teardown a server stops as before. `scripted_stopping` sets what
  `stopping()` answers in a test.
- The `stopped` record's `drained` counts requests only; since 0.14.0 it had also counted messages
  delivered to held conversations during the drain.

## 0.14.0

- **What may stop or change a program written for 0.13.1**: nothing known.
- std.websocket: conversations the server holds. `ws_hold(r, options, topics, text, first)` hands a
  request's WebSocket to the server process, which holds it without a worker; each message goes to the
  message function given to `serve_held` (or `serve_held_background`, `serve_held_bytes`, and
  `web.serve_app_held`), one at a time per conversation, with an `Incoming.ended` last call. `send_datagram`,
  `publish_held`, `publish_held_except`, `join_topic`, `leave_topic` and `close_held` act on
  conversations by `HeldId`; `scripted_held` and `held_sent`, `held_published`, `held_state`,
  `held_accepted` test them. Up to 4,096 per server (held streams included) instead of 63.
- Diagnostics: `if p > LIMIT {` with a constant written in capitals is E0207 with the snake_case fix
  (it was E0110 with the fix `new LIMIT`); `time.now()` gets E0214's fix (`now_ms()`), and a function
  with an undefined name gets no W0501 for the effect the name needed.

## 0.13.1

- **What may stop or change a program written for 0.13.0**: nothing known.
- std.sqlite: `atomically(db, f)` is `transaction` for an `f` that returns `result[void]`, which
  0.13.0 refuses as `transaction`'s `T` (E0301).

## 0.13.0

A release of fixes: the second bug sweep of the toolchain and the library found 72 bugs, and all are
fixed ([docs/reports/bug-sweep-2026-12-03.md](docs/reports/bug-sweep-2026-12-03.md)).

- **What may stop or change a program written for 0.12.0**:
  - Programs the checker accepted and should not have now fail it: `==` on function values whose
    effects differ (E0308); a value arm (`case 0`, `case "red"`) in a `match` on a variant or a result
    (E0201); a type parameter bound to `void`, and `map` over a function that returns nothing (E0301);
    an undefined name in the object of a field call (E0201); operator chains, `not` and types nested
    more than 5,000 deep (E0115); a constant that does not fold (E0212).
  - `exit` reached in a test or property is the new runtime error R0017: the test is an error and the
    run goes on, where the whole `vo test` run ended with the status given.
  - A failed `expect` inside a worker fails the test (the worker crashed and the test passed). A
    worker's failure that a test did not receive is replayed too: such a test passed on `--replay`.
  - Effects: `vacuum into` (or any SQLite write) under `file.read` alone is R0010; a `process` grant
    for `/bin/x` no longer allows `.//bin/x`.
  - Packages: a versioned entry of `vo.packages` must name a directory inside the program's
    (E0703), and `vo package --dir` outside it is a usage error. A package's files are read once: what
    runs is what was hashed. More than 10,000 version tags, or a repository tree of more than 500,000
    entries, is refused (E0706).
  - std.web: a `+` in a path variable is `+` (it was a space). A path's percent-encoded letters,
    digits, `-`, `.`, `_` and `~` are the characters themselves before steps, rules and routing see it.
    A route built by hand with a `max_body` gets the upload as base64 text.
  - std.http: a 1xx, 204 or 304 response goes out with no body and no Content-Length. An interim
    `103` before the answer is passed over (`http.get` gave the 103). A response with two different
    Content-Length headers is an err. A POST (any method but GET) on a kept connection that is reset
    before an answer is an err, not sent again.
  - A server handler that ends with a runtime error closes the std.tcp connections and listeners it
    opened and rolls back the SQLite transactions it began. A large response past the connections'
    memory budget is answered 503, and a held stream past its share is dropped (`not_reading`).
  - std.sqlite: a closed `Database` is R0007 also after another took its place (it ran on that one),
    so a database opened after another was closed has a new id (64 and up). `row_as` and `query_as`
    refuse a BLOB for a `str` field, TEXT for a `bytes` field, and a column name given twice.
  - std.websocket: `receive_message(s, ms)` and the close handshake keep one time limit for the call
    (pings no longer start it again). `sse.publish`, `subscribe` and taking a connection are R0007
    inside `concurrent_map`.
  - std.metrics: `add_to` and `set_to` are exact past 2^53; more than 32 histogram bounds is R0016;
    label values keep bytes 28 to 31.
  - Recordings: a test's recording through std.tcp redacts what std.http's does (an older recording
    of such a test now differs: record it again). Recording files stay inside DIR: a test name longer
    than 200 bytes as a file name is shortened with a hash, a `..` of the test file's path is
    `%2E%2E`. A recording that cannot be written ends `vo test` with 74. `--record` with `--mutate` is
    a usage error. A replay of a recording made by 0.12.0 notes that the program has changed when it
    imports std.http, std.web, std.sse, std.sqlite, std.websocket or std.metrics.
  - `vo fmt` writes invisible and direction-changing characters in strings as `\u{...}` (so
    `vo fmt --check` reports files that hold them raw), keeps an annotation that stands above an import
    there, and writes a CRLF file's comments without CR. `vo fmt`, `vo edit`, `vo effects --update` and
    `vo package` refuse to write a file that is a link (T0009).
  - Messages: E0208 names a loop variable or a `match` binding as such; SQLite errors report their own
    cause.

- Also fixed, with no change to a correct program's results: a `priority_queue_by` queue returning a
  collected value; out-of-memory reports at the wrong place, or crashing in a generic function; checker,
  `vo query`, `vo doc` and hover crashes (an annotated record field, an import after a use, a `vo.spec`
  budget naming a constant); a server ended by clients that do not read; recordings that held
  credentials sent over std.tcp; property cases sharing workers, connections and published events;
  descriptors leaked when a run or a rename raised; a generic record literal's anonymous function now
  takes its types whatever the field order; `try`, `ok` and `err` work in an anonymous function passed to
  `map`; a recursive variant of ordered parts is ordered; `conf.host` works in a `vo.spec` budget;
  `vo.spec` and `vo.effects` no longer count among a program's 256 files; quadratic and cubic work in
  event-stream parsing, git tags and large `match`es.

## 0.12.0

- **What may stop or change a program written for 0.11.0**: nothing known. std.sqlite now imports
  std.json and std.bytes: for a program that imports std.sqlite, the `files` count in a JSON summary is
  two higher, and a replay of a recording made by 0.11.0 notes on standard error that the program has
  changed, as after any change to the modules it imports. W0702's message is longer.

- std.sqlite: `query_as` and `row_as` give rows as records, a field per column of its name, in place of
  one `int_column(row, "x")` per field: `let found: list[Invite] = try query_as(db, sql("select ..."), [])`.
  A `bool` field takes 0 or 1, an `option.Option[V]` field a column that can be NULL (none for NULL), a
  `bytes` field a BLOB. A column without a field, a field without a column (and no `@default`) and a
  value of another type are problems, all listed in the err, as `from_json` lists them. std.json's
  `from_row` is the conversion, for database packages to give their own rows the same way.
- Fixed: with a `vo.spec` whose `uses` budget names a module's effect set (`uses api.Storage`), checking
  or querying a file that does not import that module ended the toolchain (a crash). It is E0204 at the
  budget now.

- An anonymous function passed where `fn() -> result[T]` is expected and nothing else gives `T` (as to
  `transaction`) takes `T` from its body: `try` and `err(...)` work in it, and its first `ok(v)` or
  result passed on gives the type. `let n = try transaction(db, fn() { ... return ok(5); });` needs no
  type on the binding or on the function. A body that only returns `err(...)` is still E0310.
- W0702 (a file over 400 code lines) names its opt-out in the message: `@allow("W0702", "reason")` on
  the file's first function.

## 0.11.0

- **What may stop or change a program written for 0.10.0**: nothing known. A replay of a recording
  made by 0.10.0 of a program that serves notes on standard error that the program has changed, as
  after any change to the modules it imports.

- **std.sse: event streams the server holds.** A stream answered with `serve_events` keeps one of
  the server's worker processes for as long as it is open (at most 63 streams). For streams whose
  events are decided elsewhere (notifications), `subscribe(r, options, topics, first)` hands the
  stream to the server and returns: the worker is free, and the server holds up to 4,096 streams
  (`max_held`, 1,000 by default) whatever the number of workers. `publish(topic, event)`, from any
  handler, sends an event to every stream on a topic and returns how many. The server sends a comment
  to a quiet stream every 25 seconds, drops a client that has gone or takes nothing for 30 seconds,
  ends them all when it stops, logs each once (`stream_ended`) and counts them in
  `http_conversations_open`. Under `vo test`, `subscribed()` and `published(topic)` give what a test
  subscribed and published. `serve_events` is unchanged.
- **A server can run one background function.** `web.serve_app_background` and
  `http.serve_workers_background` take a function that runs in a process of its own for as long as
  the server runs, for events that come from outside its requests (it calls `publish`); when it
  returns or fails the server logs `background_ended` and starts it again after 1 to 30 seconds. A
  replay does not run it and writes its recorded output.
- A server process that holds streams raises its own soft limit of open files to the hard limit when
  it holds the first; its workers and the programs they start keep theirs.

## 0.10.0

- **What may stop or change a program written for 0.9.0**: an operation's error whose kind is a known
  kind followed by a code in brackets, `err("not_found[x]: ...")`, answered 500 and now answers the
  kind's status with the code.

- **std.web: an application's errors can carry a stable code.** `err("unprocessable[text_length]:
  a text is 1 to 280 characters")` answers 422 as before, and the problem has `"code":"text_length"`
  beside its `detail`. A client that shows its own (translated) text looks it up by the code, so
  rewording the detail no longer changes what it shows. A kind without brackets answers as before.

## 0.9.0

- **What may stop or change a program written for 0.8.0**: `vo.packages` is read for every program
  under it, so a malformed or incomplete manifest (E0703, E0709) now stops a program that imports no
  package too.

- **A program can say which vo it was written for.** A line `vo MAJOR.MINOR.PATCH` in `vo.packages`
  (written by hand; `vo package` keeps it; a manifest may hold nothing else) makes an older toolchain
  refuse the program, **E0712 toolchain_too_old**, and makes `vo check` and `vo test` of a toolchain a
  minor version newer (from 1.0: a major version) warn, **W0707 toolchain_newer**, until the line is
  raised: the moment to read the "what may stop or change a program" entry of the versions in between.
  The line in a versioned package's own manifest says what the package needs (E0712 at its line in the
  program's manifest). vo 0.8.0 and older report the line as malformed (E0703).
- `vo.packages` is now read for every program under it, not only one that imports a package: a
  malformed manifest (E0703) or an incomplete one (E0709) is reported for those programs too.

## 0.8.0

- **What may stop or change a program written for 0.7.0** (each is explained below): `vo test` runs
  the example lines of doc comments and fails when one is false or malformed (E0605); a generic
  function's own scopes are enforced (R0010); `web.Route` has a new field, `max_body`; the `postgres`
  package moved to its own repository; a record field given twice is E0202; and each member of
  `errors` in a `std.web` 400, 415 or 422 answer has two more members, `code` and `params`.
- **`std.web`: each problem of an input has a code.** A member of `errors` in a 400, 415 or 422
  answer was `{"field", "reason"}`, with the reason an English sentence. It now also has `code`, a
  name that does not change between versions (`missing`, `too_short`, `wrong_type`, ...), and
  `params`, the values the reason was made from when the code has any
  (`{"max":10,"unit":"character","got":11}`), so a client can show the problem in its own language.
  `field` and `reason` are as before; a test that compares a whole body adds the two members. The
  codes are listed by `vo doc std.web` and in the guide's page on APIs.
- **Fixed: a problem whose value has a tab or a line break is listed.** `GET /notes?limit=a%09b`
  answered 422 with no `errors` at all; it now answers 400 naming `limit`.
- **Fixed: an effect argument a call infers is the type it prints as.** `let r = mk(a);` where `mk`
  returns `R[uses E]` and `E` comes from the function `a` gave a value that was refused wherever
  `R[uses console, clock]` was written, with `E0301: Expected X, found X` naming the same type twice.
  The two are now one type; giving the variable a type is no longer needed.
- **Pictures from users (spec 068).** New module `std.image`: `fit(b, max_w, max_h, "jpeg")` reads a
  JPEG or a PNG and returns a new JPEG or PNG that fits the box: scaled down (never up), upright, and
  with nothing of the upload but its pixels (no EXIF, position, comment, thumbnail or color profile);
  `image_info(b)` gives the format and size from the header. Limits are fixed and checked before a
  pixel is read (16,384 a side, 25,000,000 pixels, 256 MiB of working memory, outside `--max-memory`);
  failures are `err`s of the kinds `unsupported_media`, `bad_image`, `image_too_large` and `invalid`.
  Equal arguments give byte-identical results on every platform. `std.web` gets `on_upload(method,
  pattern, max_bytes, op)`, a route whose body is bytes with a stated limit (413 above it),
  `bytes_reply(status, content_type, body)`, and `handle_bytes` with `bytes_request` for tests; the
  three image kinds answer 415, 422 and 422. `serve_app` behaves as before for every existing route,
  including the 400 for a body that is not UTF-8. `Route` has a new field, `max_body` (0 unless made by
  `on_upload`): a program that writes `new Route { ... }` itself adds `max_body: 0`
  (`vo edit add-field`). Two libraries are built into the toolchain for this: Wuffs (the decoders;
  Apache-2.0 or MIT) and stb_image_write (the encoders; public domain); the executable grows by about
  210 KB. The reference stays within 15,000 tokens: two rows added to, five shortened (3 words fewer).
  New example: `examples/avatars`.
- **Recordings written by hand.** `vo test --replay` has always run a test on any well-formed
  recording; the guide now shows how to write one for an answer a real service rarely gives (a 503, a
  timeout, a body cut short). T0008 names the recording file instead of the program, the line at fault
  when there is one, and for a test's recording says `vo test --record DIR` instead of `vo run --record FILE`.
  R0014 for a recording without a `fingerprint` says to correct the file instead of recording again,
  which would replace it.
- **Queries and edits see the names in examples (spec 067).** `vo query refs` and `callers` list the
  uses inside the example lines of the program's own doc comments, each naming its example where a use
  in code names its function (`call in example "dist2#1"`; JSON `"in"`). `vo edit rename` renames them
  and `vo edit add-field` adds the field to the records built in them, so the examples pass after the
  edit as before; `--dry-run` lists these changes. `vo query type-at` answers inside an example line,
  and so do the language server's hover, go-to-definition, references and rename. `vo impact` lists the
  examples a diff affects, the ones `vo test --diff` runs. An example that does not check is left out
  of queries and left unchanged by edits, which print the new warning W0604 for it and still succeed.
  `vo check`, `vo run`, `vo build` and `vo fmt` still do not read examples. The reference stays within
  15,000 tokens: one sentence reworded.
- **Richer doc comments, with no new syntax (spec 066).** `vo test` now runs every example line
  (`#     EXPR is VALUE`) in the doc comments of the program's own functions, records, variants, fields
  and cases as a test: `FILE::ITEM#N`, kind `example` in `--list`, reported like a failing `expect_eq`
  at the comment's line. An example of a function may use that function's effects. A doc comment may
  have several example lines (only the first was kept before): `vo doc`, hover and the site show all
  of them, and the doc record gains `examples` beside `example`. A `#` line alone separates
  paragraphs: `description` keeps them apart with an empty line, the new `summary` is the first, lists
  show the summary and `vo doc NAME` and `type-at` every paragraph. **Changed behaviour:** `vo test`
  fails on a program whose example lines are false, and reports a line with five spaces that is not
  `EXPR is VALUE` (new code E0605) or that does not check; `vo check`, `vo run` and `vo build` do not
  read examples. The standard library's own second examples are now run too, which found one that was
  out of date (`std.json.parse_json`). The reference stays at about 14,999 tokens: the sentence on doc
  comments was reworded within its own length.
- **Checked requirements (spec 064).** A program may have a `vo.spec` beside its entry file (or above
  it): one requirement per line, `ID sentence`, and optionally a budget line under it (`    pure` or
  `    uses ...`). With the file, every ID in `@spec` and `todo` must be defined in it (E0125, with a
  fix for a typo), a malformed line is E0123 (with a fix when only the spacing is wrong) and a
  repeated ID E0124. `@spec` is now also accepted above a `fn` (its code), and `todo("FR-001", "what")`
  names the requirement a hole belongs to (W0601 and R0011 carry it, `"spec"` in their records). A
  function annotated with a budgeted requirement must stay inside the budget: E0514 in `vo check`,
  `vo build` and the new command. **`vo spec status ENTRY [ID]`** runs the tests that name a
  requirement and reports each as open (a hole names it), failing, unproven (no test names it) or
  proven; a parent takes the least advanced state of its children; exit 0 when all are proven; T0015
  when there is no `vo.spec`. `vo query specs` lists each requirement with its line of `vo.spec` and
  the functions, holes and tests that name it; `vo impact` ends with the requirements a diff touches
  (role `requirement`). MCP has a `spec` tool. A program without a `vo.spec` prints what it printed
  before, except that it accepts `@spec` on `fn` and `todo(id, what)`. E0117's message names `fn`;
  E0118 also covers a hole's ID. The reference is at about 14,999 tokens (14,998 before): its
  annotation paragraph grew by about 110 words and the same number went from the wording of 30
  sentences elsewhere and from the hole example, with no rule removed.
- **Values that expire (spec 065).** `std.time` gains `Expiring[T]`: a value kept with the moment it
  stops being valid, for tokens, cached responses and leases. `expiring(value, expires_at)` and
  `expiring_for(value, start, ms)` make one; the value is read only with `held.value_at(now)`, which
  returns `ok(value)` before that moment and `err("expired at E, read at N")` from it on;
  `left_ms(held, now)` is the time left. The read needs no effect. An `Expiring` holds a function, so
  it cannot be compared, turned into JSON or returned from a task: keep the value and `expires_at`,
  and wrap them again. The toolchain did not change. The reference stays at about 14,998 tokens: its
  `std.time` row gained 7 words and four sentences near it lost 7.
- **Event streams and WebSockets (spec 063).** `std.sse` reads server-sent event streams
  (`read_events`, which calls a function per event and returns why the stream ended and the last id)
  and answers a request with one (`serve_events`, `send_event`, `keep_alive`); `std.websocket`
  connects (`ws_connect`, `ws://` and `wss://`) and accepts (`ws_accept`, with the origins a route
  admits), then `send_text`, `send_binary`, `receive_message`, `ping` and `close_socket`. Reading needs
  `net`, answering `serve`; no new effect. A route bounds its open conversations (`max_open`; a
  request beyond it gets 503), and a server with fewer than two workers refuses them. Handlers written
  over any effect are tested on `scripted_socket` and `scripted_stream`. Recordings and replay cover
  all four roles. Also new: `web.on_request` (a route whose operation gets the request), the request
  log field `end`, the gauge `http_conversations_open`, and the recording event `serve_take`.
- **Fixed:** `std.http.send_stream` opened a plain connection before each `https://` one and left it
  open; `vo test` now closes the `std.tcp` connections a test left open when the test ends.
- **A generic function's own scopes are enforced (spec 062).** A function with an effect parameter that
  declares scopes, `fn load[E: effects](..., f: fn() uses E) uses E, file.read("cache/")`, was not held to
  them when its caller declared more: its own code could read wherever the caller could. It is now
  stopped with R0010 naming the function, as a function without an effect parameter always was. What it
  is passed (`f`) still does what the caller may do. **This can stop a program that ran before.** If it
  does: widen the function's own scope to what its code touches, or pass that work in as a function.
  **Fixed since:** such a function was also stopped when it called the standard library on a value its
  caller passed in (`sqlite.query(db, ...)` with `db: Database[uses E]`); that is the caller's effect and
  is no longer bound by the function's own scopes.
- **The `postgres` package has its own repository**,
  [vo-postgres](https://github.com/d4n-larsson/vo-postgres), with its tests; `packages/postgres` is gone
  from this one. Add it with `vo package main.vo postgres https://github.com/d4n-larsson/vo-postgres#src`.
- **Fixed: packages in `vo test` and in file names.** `vo test FILE` ran the tests of every package the
  program pins, though only the program's own are meant to run; they run when a file of the package is
  the one tested. A package's files were named by their absolute paths in reports, test ids and the
  fingerprint of a recording, so a recording made in one checkout replayed in another with the note
  that the program differs; they are named from the working directory, as the program's own files
  are. A recording of a program with packages made before this gets that note once more.
- **Fixes that did not lead to a program that checks.** A bare name that is private in a module the file
  already imports was E0204 with a fix that inserted the import again, beside a W0203 whose fix removed
  it; it is now E0201 with the fix that qualifies the name (E0209 then exports the item). E0342 on
  `let n = try sqlite.transaction(db, fn() -> result[int] { ... })` had no fix, and removing the type as
  the message says left the call without its type; the fix now writes `let n: int = ...`.
- **Bug sweep of the C code** ([docs/reports/bug-sweep-2026-11-27.md](docs/reports/bug-sweep-2026-11-27.md)): 48 findings
  fixed, among them `filter` reading outside a list its callback shrank, `set` on a function name passing
  the checker, a server ended by requests that only announce a body, and `vo package --repair` deleting
  a directory a hostile `vo.packages` named. Changes you may notice: `write_file`, `vo fmt`, `vo edit` and
  `vo package` report a write that failed (T0009); a record field given twice is E0202; `--timeout` is at
  most 1,000,000,000; a `sort_by` key may be a `bool` or a variant.

## 0.7.0

- **Versioned packages (spec 061).** `vo package ENTRY NAME https://HOST/REPO[@VERSION]` adds a version of a
  git repository (its tag `v1.2.0` or `1.2.0`; without `@VERSION` the highest) and every package it
  requires, read from the `vo.packages` at the package's root. A program holds one version of each
  package: the highest compatible one that any manifest asks for. Nothing is installed (vo speaks git's
  HTTP protocol), there is no registry, and nothing moves until a command asks: `--outdated ENTRY` lists
  newer versions, `--update ENTRY [NAME]` takes the highest compatible ones, `--repair ENTRY` completes
  a manifest after a merge, `--remove` also removes what only the removed package required, and
  `--dry-run` shows any of these without writing. Each report gives versions, hashes and what the
  packages' effects gained and lost.
- **The manifest** gains `@VERSION` after a source and the word `indirect` for a package that another
  package requires. Existing manifests are unchanged; a toolchain before 0.7.0 reports the new lines
  as malformed (E0703).
- **New codes**: **E0707 package_version_conflict**, **E0708 package_source_clash**,
  **E0709 package_requirement** (also from `vo check`, `run`, `test` and `build` when the manifest
  lacks what a package requires; none of them fetches anything), **E0710 package_version_changed**,
  **E0711 package_version_unknown**.
- **Which URLs are archives**: a URL whose path ends in `.tar`, `.tar.gz` or `.tgz` is fetched as an
  archive, as before. Any other `https://` URL given to `vo package` is now a repository; before, it
  was fetched as an archive whatever its ending.

## 0.6.0

- **Variant cases with fields (spec 060).** A case that carries several values declares them as fields:
  `malformed { path: str; line: int; }`, built with `LoadError.malformed { path: p, line: 3 }` (no `new`)
  and read with `case malformed(m)`, then `m.line`. The fields are read-only (**E0344 case_field_set**).
  Equality, ordering, map keys, JSON (`{"malformed": {...}}`, the format of a record payload), field
  annotations and property tests work as for records. A value prints as it is written,
  `LoadError.malformed { path: "a", line: 3 }`. A case with one field is **E0216 one_field_case**; its fix
  writes `name(T);`. `vo query`/`vo edit` take `Variant.case.field`, and `vo edit add-field` takes
  `Variant.case`.
- **`match` on `int` and `str` (spec 060).** Arms are literals or constants, each once (E0402), and a final
  `else` is required (**E0414 value_match_else**, whose fix adds it). `else` on a variant or `result`
  match is **E0415 match_else_exhaustive** (fix: remove it); `match` on another type is
  **E0345 match_scrutinee**.
- **`std.time.Repeated` removed**: its fields are now those of `time.LocalError.repeated`
  (`time.LocalError.repeated { first: a, second: b }`); a program naming `time.Repeated` gets E0214 saying
  so. The JSON of the value is unchanged.

## 0.5.0

Breaking change first. Applying the first fix of each diagnostic of `vo check --json` (up to four rounds,
`tools/vo_fix.vo`) migrates a program, except an anonymous function nothing gives types to (below): every
example, the standard library, the postgres package, the benchmark solutions and the golden cases
migrated this way (`tests/migrate_059.py`).

- **Anonymous functions take their types from where they are used (spec 059).** They write parameter
  names only: `sort_by(people, fn(p) => p.age)`, `fold(xs, 0, fn(acc, x) => acc + x)`,
  `let shout: fn(str) uses console = fn(s) { print(s); };`. The types come from the function type expected
  at the position (a parameter, a typed `let` or `var`, `return`, `set`, a field, a typed list, a
  payload). In a call, the arguments that are not anonymous functions fix the type parameters first, then
  each anonymous function in turn, its return type from its body where the call leaves it open.
  `let n: int = try transaction(db, fn() { ... })` gives the function its type through `try`.
- **`=> expr`** is the one form of a body that only returns a value; a block is used for every other body.
  `vo fmt` writes it.
- **E0342 lambda_types_written**: a written parameter or return type; the fix removes them, or moves them
  onto an untyped `let`/`var` that binds the function. A written type that differs from the expected one
  is the E0301 it is, so a fix never changes what a program means.
- **E0343 lambda_type_unknown** (no fix): nothing gives the parameter types, as for `let f = fn(x) => x;`
  or a call whose type parameter appears only in the function's own parameters. A `std.web` route
  handler is one: write it as a named function, or bind it with its type.
- **E0413 lambda_single_return**: a block body that only returns a value; the fix writes `=> expr`.
- Hover, `vo query type-at`, traces and runtime error reports show the inferred parameter types;
  `vo query type-at` on a function's, record's or variant's own name gives its type (it gave `?`).

## 0.4.0

Breaking change first. Applying the first fix of each diagnostic of `vo check --json` (up to four rounds,
`tools/vo_fix.vo`) migrates a program: every example, the standard library, the postgres package and the
golden cases migrated this way (`tests/migrate_058.py`).

- **Module imports (spec 058).** An import names a module, and its items are written with the module's
  name: `import std.json;`, then `json.parse_json(text)`, `json.Json`, `new geometry.Point { ... }`,
  `json.Json.number(1.0)`, `uses api.Storage`, `file.read(api.data_dir)`. `import a.b;` loads `a/b.vo`
  (`std.b`, a package's `b.vo`) and binds `b`; `import notes;` loads `notes.vo` beside the file. Builtins and
  the file's own items stay unqualified. The 0.3 form `import std.json.parse_json;` reports **E0215** once
  per file, whose fix rewrites the imports and every use as one edit (text output: `fix: rewrite lines A
  to B`); a library or package file in the 0.3 form still checks. An import of a std item renamed in 0.2
  gets its E0214 fixes first, then E0215's in the next round.
- **No local is named like an imported module.** `let text = ...;` beside `import std.text;` is E0203; the
  fix renames it `text_value` (and E0215's fix does that too).

Added:

- **W0203 unused_import**: a module imported and not used, with the fix removing the line.
- E0201 for a module item written bare (`parse_json` after `import std.json;`, fix `json.parse_json`), a
  missing item (`` `std.json` has no item `nope` ``, with the closest name), a module used as a value, and
  a builtin written with a module (`lists.len`, fix `len`); E0204 for a module used without its import
  (fix `import std.json;`); E0202 for two imports of one module name or a module named like an item; E0214
  at a qualified use of a 0.2 name (`lists.contains`, fix `lists.has_item`).
- Types in messages, fixes and `vo query type-at` are written as the file writes them: `json.Json`, or
  `std.time.DateTime` for a type the file reaches only through another module.
- `vo query` and `vo edit` take `module.name` and `module.Type.member`; renaming renames the item part of
  each `notes.add`.

Changed:

- W0506's fix for the only field of a log record is `[]` (it inserted `new list[Field]` and an import).
- An import that finds no file names the module's file: `Cannot find `money/format.vo``.

## 0.3.0

Breaking changes first. Applying the first fix of each diagnostic of `vo check --json` (up to three
rounds) migrates a program, with no wider grant than it needs (`tests/libchange_rows.py`).

- **A started program's working directory (spec 057).** `std.process.run_with`, `run_with_bytes` and
  `run_lines` take a working directory after the variables; `run` and `run_bytes` are unchanged. `"./"`
  is the start directory (where `run` starts programs) and is always allowed; any other directory must lie
  inside the caller's `file.read` scopes (E0503 for a literal, R0010 at run time), and the three functions
  need `file.read`. A program path with `/` is still found from the start directory. A call in the 0.2
  form reports E0214 with a fix inserting `"./"`, and the function then needs `file.read` (E0501, below).
- **E0501's fix scopes file effects needed only for literal paths.** The fix declared `file.read`,
  `file.write` or `file.delete` without scopes; when every need for one comes from literal paths, it now
  declares those paths' scopes: a file's directory, a directory as written (`read_file("data/a.txt")`
  gives `file.read("data/")`, `run_with(..., "./")` gives `file.read("./")`). Callers get their callees'
  scopes. Any other need keeps the unscoped fix. Code, span and message are unchanged.
- **Literal programs checked in every run form.** A literal program outside the `process` scopes is
  E0503 at check time for `run_bytes`, `run_with_bytes` and `run_lines` too (it was R0010 at run time).

Added:

- A directory that is missing, not a directory, or cannot be entered is `err("directory not found")`,
  `err("not a directory")` or `err("directory not accessible")`, and nothing starts. An empty directory
  is R0007.
- Recordings hold a run's directory (`"dir"`, absent for `"./"`), and replay requires the same one
  (R0014). A run in `"./"` is recorded exactly as by 0.2, so 0.2 recordings replay against migrated
  programs.

## 0.2.0

Breaking changes first. Every one comes with a diagnostic and, where one correction exists, a fix:
`vo check --json` and applying the first fix of each diagnostic (up to three rounds) migrates a program.
Every example, the postgres package and the v1 corpus migrate this way (`tests/migrate_056.py`,
`tests/migrate.py`).

- **Library changes (E0214 `library_changed`).** An import or use of a changed std item reports E0214
  and still checks, with a fix giving the new form:
  - renamed so that no two modules share a name: `lists.contains` → `has_item`, `json.field` →
    `member`, `tcp.close` → `close_conn`, `tcp.send` → `write_all`, `tcp.describe` → `tcp_error_text`,
    `metrics.add` → `add_to`, `sqlite.get`, `get_int`, `get_float`, `get_str`, `get_bytes` →
    `value_column`, `int_column`, `float_column`, `text_column`, `bytes_column`, `http.header` →
    `response_header`, `regex.replace_all` → `replace_matches`, `http.serve_bytes_workers` →
    `serve_workers_bytes`, `random.shuffle` → `shuffled`;
  - lookups that may find nothing return an `Option` (`some(value)` or `none`): `http.response_header`
    and `request_header`, `regex.first_match`, and in `std.collections` `first_key`, `last_key`,
    `key_at_or_above`, `key_at_or_below`, `key_after`, `key_before`, `first`, `last`, `at_or_above`,
    `at_or_below`, `after`, `before`, `peek`, `front` and `back`. Where the old `result` is still read
    (`try`, a `match` on `ok`/`err`, a comparison), the fix wraps the call in `to_result(CALL, "OLD
    ERROR")`, which keeps the program's behavior;
  - `std.regex` takes the text first: `is_match(s, re)`, `first_match`, `all_matches`, `split_on`,
    `replace_matches(s, re, replacement)`; the fix swaps the arguments;
  - `WorkerError.timeout` → `timed_out`, the one name for an expired time limit;
  - removed duplicates of the builtin `now_ms()`: `web.clock_ms` and `time.now` (the fix writes
    `now_ms()`, or `fn() -> int { return now_ms(); }` for a function value);
  - durations in milliseconds: `time.fixed_zone(minutes)` → `offset_zone(ms)`, `web.Cookie.max_age_s`
    → `max_age_ms` (sent as whole seconds), `security.Browser.lifetime_s` → `lifetime_ms`; the fix
    converts a literal (`fixed_zone(330)` → `offset_zone(19800000)`), multiplies another value, and
    reads a field as `(c.max_age_ms / 1000)`. The tz records' fields say their unit: `Zone.starts_s`,
    `offsets_s`, `ZoneRule.std_offset_s`, `dst_offset_s`, `RuleDay.time_s`.
- **A local may not take a builtin's name** (E0203, as the program's own functions): a `let`, `var`,
  parameter, loop or `case` variable named `len`, `min`, `lower`, ... The fix renames it to
  `NAME_value`, at its declaration and each use.
- **Literals have one spelling** (E0105 with a fix): `1E9` and `1e+9` are `1e9`, `007` is `7`. A float
  literal that rounds to zero (`1e-400`) is an error, as one too large is, and so is
  `-0x8000000000000000` (the negation overflows).
- **Error texts** (values a program may compare; no diagnostic, so check comparisons with these):
  - parsing is `invalid KIND: TEXT; DETAIL`, a document `invalid KIND at POSITION: DETAIL`:
    `parse_time` (`invalid time: 2026-13-01; month 13 is outside 1-12`), `bytes.from_hex` and
    `from_base64` (`invalid hex: abc; odd number of hex digits`), `parse_json` and everything reading
    JSON through it (`invalid json at line 1, column 7: ...`), `parse_regex` (`invalid regex at byte 0:
    ...`), `parse_sql` (`invalid sql: ...`); std.web's body reason drops its `not JSON: `;
  - sqlite drops the `error: ` prefix of a plain error (`unable to open database file`); `constraint:`,
    `busy:`, `readonly:` and the other kinds stay;
  - sqlite's `no column `NAME`` and `ambiguous column `NAME`` have backticks, and `float_column` converts
    an INTEGER;
  - std.time's `local_error_text`, std.workers' `worker_error_text` (new) and std.tcp's
    `tcp_error_text` give a sentence per case.
- **Time limits:** every `timeout_ms` takes 0 to 600,000; 0 means the longest, 600,000 (10 minutes).
  `http.send` and `send_bytes` took 0 as "only the run's `--timeout`": an HTTP request under
  `--timeout 0` is now bounded at 10 minutes. Other values are `err("invalid: the time limit must be 0
  to 600000 ms")`; `with_deadline` clamps instead.
- **Releasing a resource needs no effect**: `tcp.close_conn` and `close_listener`, like `sqlite.close`.
- **The postgres package** follows std.sqlite: its readers are `value_column`, `int_column`,
  `float_column` (converting an integer), `text_column`, `bytes_column` and `time_column`. The package
  is not in the E0214 table: its users rename by hand.

Additions:

- `bool` and variants are ordered: `false < true`; a variant by case in declaration order, then by
  payload. So every `key` type is ordered, a generic `K: key` can be sorted, and an enum-like variant
  can key an `ordered_map`.
- `[]` takes its type from the context (an annotation, a parameter, a return type, a field), as `ok(1)`
  does; with none it is E0306.
- A named effect set is accepted as an effect argument (`Db[Storage]`); `vo fmt` writes every effect
  argument with `uses` (`Db[uses D]`, `Db[uses Storage]`).
- `Shape.empty()` is E0411 with a fix removing `()`. A repeated `@allow` code or field annotation is
  E0119 with a fix removing the repeat (it was E0329 or W0706). An unreadable `vo build --base` is T0002
  (exit 66).
- Messages follow one style: backticks for code, names and paths, `` `test "NAME"` ``, "found" (not
  "got"), ranges "A to B".

- Operating a service. A new effect `log` covers writing log records and metrics. `std.log` writes one
  JSON record per line on stderr: `log_info("note created", [field("id", 7)])` gives time, level,
  message, the id of the request being answered and the fields; `vo run --log-level LEVEL` sets the
  lowest level; under `vo test`, `logged()` returns the test's records. Fields, nested members and
  headers whose names look like secrets (password, token, key, authorization, cookie, session, ...) are
  written `[redacted]`, and W0506 warns when a log field's value is a secret-named variable (its fix
  removes the field). `std.metrics` has counters, gauges and histograms, shared by `serve_workers`'
  worker processes (E0341 for bad literal names, R0016 for conflicting uses). `std.web` gains the steps
  `request_logs()` and `request_metrics()` (by route pattern, never by path), `metrics_route` (`GET
  /metrics`, Prometheus text format) and `health_routes` (`/health/live`, `/health/ready`). `vo run
  --drain SECONDS` (default 30) bounds the graceful stop: requests still running are answered 503 and
  the server ends with a `stopped` record; plain `serve` now also answers the requests it has read before
  stopping. A generic step carrying its own effects (`Step[C, uses log, clock, E]`) placed in an app now
  infers `E`. `@allow` also accepts W0506. `examples/notes-api` uses all of it.
- Recorded tests. `vo test --record DIR` runs the tests against the real outside world and saves, for
  each test that received anything (HTTP and HTTPS answers, TCP exchanges, files, environment variables,
  other programs), one readable file `DIR/FILE/NAME.jsonl` with the requests it sent and what it got.
  `vo test --replay DIR` runs each test on its file with no outside access, the same every time. A test
  that asks for something its recording lacks (another URL, method, body, file, variable, more requests,
  or no recording at all) fails with R0014 naming both, and the other tests run on; `--test` re-records
  one test. Credentials are written as `[redacted]`: `Authorization`, `Proxy-Authorization`, `Cookie`,
  `Set-Cookie`, and headers, query parameters and variables named with `--redact NAME`. Plain `vo test`
  is unchanged. `--coverage` and `--mutate` work on replayed tests. New example `examples/rates`.
- vo's target is written down: backend network services written by agents and reviewed by people. vo
  renders no HTML; pages belong to the frontend in front of a service. The catalog holds E0335 to E0340
  as retired codes (from HTML templates that were built and removed before any release): no version
  reports them.
- Sessions and sign-in for browsers. `std.security` signs people in through a frontend's form and a
  session cookie: `browser(b)` is a way of signing in listed in the policy beside `tokens` and `basic`,
  and `browser_routes(b, p)` adds sign-in and sign-out. The frontend serves the sign-in page and posts
  `name`, `password` and `next`; the answer is 303 to `next` with the cookie, or 303 back to the sign-in
  path with `failed=1`. The application keeps the sessions (the `Browser` record takes its functions)
  and stores only a hash of each cookie's value. The cookie is `HttpOnly`, `Secure` and `SameSite=Lax`;
  a cookie-signed request that changes something must come from the application's own origin, or it is
  refused with 403; a browser asking for a page that needs a user is sent to the sign-in path, while
  APIs still get 401. `std.web` gains cookies: `cookie`, `with_cookie`, `read_cookie`. `Way` has two new
  fields, `sign_in_page` and `origin` (`""` for the existing ways): a `Way` written with `new` needs them.
  `review` reports browser sign-in. The secure-notes example signs in programs with tokens (now at
  `POST /token`) and browsers with sessions. A recording of a signed-in application holds the passwords
  and cookies it received.
- Fixed: in a type's effect argument, an effect parameter or a named effect set can now follow the
  effects written out (`Job[uses clock, D]`, `Db[uses clock, Storage]`), as in a function header.
  Before, only the other order parsed, and `vo fmt`, which writes that order, made such a program fail
  to check (E0327). A type written after the effects is still E0327.
- HTML form bodies: `std.web` reads `application/x-www-form-urlencoded` bodies into input records like
  query parameters (a missing `bool` is `false`, `on` is `true`); a 415 now names both encodings.
- A PostgreSQL client, the `postgres` package (`packages/postgres` in the repository; add it with
  `vo package`). Its items have the names, parameters, results and error texts of `std.sqlite`
  (`sql`, `exec`, `query`, `transaction`, the getters), with `?` parameters on both, so a program moves
  between the two by changing its imports, the code that opens the database, its effects and the SQL
  the two spell differently. `connect(options)` needs `net` with the server in its scopes and
  `entropy`; the connection uses TLS unless `plain_text` is set, signs in with SCRAM-SHA-256, and has a
  time limit on every wait. `get_time` reads dates and timestamps as milliseconds since 1970 UTC.
- The notes API example adds a note with `insert ... returning id` (the form that works on both
  databases) instead of `last_id`.
- Scopes work through functions that are given their target. A function that declares `net`,
  `file.read`, `file.write`, `file.delete`, `env` or `serve` without scopes (a helper, a package's
  `connect(host, ...)`) can now be called from a function that declares the effect with scopes; before,
  that was E0503 and the fix was to drop the caller's scopes. Such a function has no limit of its own:
  when the program runs, a target is checked against every scoped declaration on the call path
  (R0010), so `main`'s scopes and those of every function in between still hold. In `main` and in
  tests an effect without scopes means every target, as before. Programs that checked before check
  the same way.
- Time zones in `std.time`. The IANA tz database (release 2026f) is built into `vo`, so
  `load_zone("Europe/Stockholm")` needs no effect and no file on the machine and answers the same
  everywhere. `in_zone`, `offset_at`, `abbreviation_at` and `format_in` show an instant in a zone;
  `from_local` turns a local calendar time into an instant and returns an error value, never a guess,
  for a time the zone's clocks skip or show twice; `fixed_zone(minutes)`; `zone_from_bytes` for a
  program that ships newer zone data; `local_zone()` (needs `clock`) is the machine's zone, from `TZ`
  or `/etc/localtime`, UTC with a fixed clock. `parse_time` also reads offsets with seconds
  (`+00:53:28`). `vo version` prints a second line, `tzdata 2026f`, and its JSON record has a `tzdata`
  field. The binary is 460 KB larger.
- `std.workers`: processes that run beside the program and exchange typed messages with it.
  `start_worker(f)` returns at once with a handle; `tell` and `receive` on the program's side,
  `next_message` and `emit` in the worker; `receive_first` waits on several workers; `stop_worker` ends
  one whatever it is doing; `with_deadline(ms, f)` gives one call a time limit. A worker's runtime error
  is a value (`failed`), not the program's end; one nobody received is reported when the program ends,
  with exit status 70. No worker outlives the program. What a worker prints is written by the program
  in order with the worker's messages, so the output is the same on every run; recordings hold what the
  program got from its workers, and a replay starts none. At most 64 workers, 16 MiB a message.
- `sleep` writes out what was printed before it waits.
- `for` with two variables: `for k, v in m` gives a map's keys with their values, `for i, x in xs` a list's
  (or deque's) indexes with their elements; `_` for either. Such a loop visits what was there when it
  began: entries added in the body are not visited, removed ones are skipped. New warning W0403 with a
  fix for the loops this replaces (`for k in keys(m)` then `let v = m[k];`, and `for i in 0..len(xs)`
  then `let x = xs[i];`).
- `std.lists`: `contains`, `index_of`, `reversed`, `sort_by_desc`, `min_by`, `max_by`, `sum`, `group_by`.
- `sort_by` accepts a key whose type is an `ordered` type parameter, so generic functions can sort.
- `std.security`: access control for `std.web` applications. A policy is one table of rules (who may call
  which method and path: anyone, signed-in users, users with a role, nobody), and `secure(policy)` enforces
  it: a request no rule matches is refused, 401 without credentials and 403 with. Ways of signing in:
  signed tokens (JWT, HMAC-SHA256) with a ready sign-in route, HTTP Basic, and keys checked by the
  application. Operations get the user with `require_user`, `require_role` and `current_user`. `decide` is
  the decision as a pure function; `describe` and `review` apply it to an application's routes.
  `safe_headers` adds the usual response headers. Also new: `std.web.problem_reply` and
  `std.crypto.password_outdated`.
- `std.decimal`: exact decimal numbers for money and other amounts. A `Decimal` is units and places (0 to 18);
  `parse_decimal`, `decimal_text`, `grouped_text`, exact `add`, `sub`, `mul` and `total`, `div` and `round_to`
  with a stated `Rounding`, `compare`, `equal`, `normalize`, `to_int`, `to_float`, and `split_evenly` and
  `allocate`, whose parts sum to the amount. A result that does not fit stops with R0001.
- `std.bits`: `bit_and`, `bit_or`, `bit_xor`, `bit_not`, `shift_left`, `shift_right`, `shift_right_logical`,
  `rotate_left`, `rotate_right`, `wrapping_add`, `wrapping_sub`, `wrapping_mul`, `parse_hex`, `parse_binary`,
  on the 64-bit form of an `int`. No new operators: `&`, `|`, `^`, `~`, `<<` and `>>` now name the module.
- Integer literals in hex and binary: `0xFF`, `0b1010`, each a 64-bit pattern (`0xFFFFFFFFFFFFFFFF` is -1).
  `vo fmt` keeps the base and writes hex digits in upper case.
- **Breaking:** `upper` and `lower` now map Latin, Greek and Cyrillic letters, not only ASCII: `upper("åäö")`
  is `"ÅÄÖ"`. A program that upper- or lower-cased such text prints something else. Letters whose mapping
  is several characters (`ß`) stay as they are.
- Strings: raw strings between backticks (`` `\d+` ``, any text, any lines); the escapes `\r` and `\u{HEX}`;
  `for c in s` over a string's characters; `std.text.char_count` and `equal_fold`. `vo fmt` writes a raw
  string that needs no backticks in quotes (W0102), and control characters in shown values as escapes.
- Float literals and `parse_float` accept an exponent: `1e9`, `1.5e-3`.
- An effect scope cannot hold a control character (E0506).
- `vo mcp`: the toolchain as a Model Context Protocol server for agent hosts (ten commands as tools, the
  reference as the resource `vo://reference`).
- `vo lsp`: the toolchain as a language server for editors (diagnostics on unsaved text, quick fixes, hover,
  definition, references, rename, formatting, outline).
- `std.tcp`: TCP connections (`connect`, `connect_tls`, `start_tls`, `send`, `read`, `read_exact`,
  `read_until`, `listen`, `accept`) under the `net` and `serve` effects, with typed errors and record and
  replay.
- `net` scopes can name a port: `net("db.internal:5432")`. A bare host still means any port. `std.http`
  obeys ported scopes too. `serve` scopes accept port `0` (a free port, for `std.tcp.listen`).
- Streaming: `std.fs.each_line` and `each_chunk`, `std.http.send_stream` and `std.process.run_lines` read
  files, response bodies and a program's output one piece at a time, in memory that does not grow.
- `vo package ENTRY NAME URL` fetches a package (a `.tar.gz` or `.tar` archive over HTTPS), pins it by content
  and prints the effects it declares; `vo package --restore ENTRY` fetches missing packages again at their
  pinned hashes. A manifest line may end with the URL: toolchains before this change reject such lines.
  The `package` JSON record gains `url`, `effects`, `gained`, `lost`, `note`, and two values of `change`,
  `restored` and `present`. New code E0706.
- Editor grammars in `editors/`: VS Code (TextMate), Neovim, Helix and Zed (tree-sitter), Vim.
- Fixed: `vo impact --diff -` and `vo test --diff -` read a pipe (`git diff | vo impact main.vo --diff -`);
  before, standard input had to be a regular file.

## 0.1.0

The first release: the toolchain as one static binary for Linux on x86-64, ARM64 and RISC-V 64.

**Language**

- Statically typed, with records, variants and exhaustive `match`, generics with `ordered`, `key`, `json`
  and effect parameters, functions as values, constants, and no implicit conversions.
- Checked effects with scopes (`uses file.read("data")`), an effects record (`vo.effects`) that makes
  every change in what a program may touch a reviewed change, and enforcement at run time.
- `result[T]` and typed errors `result[T, E]` with `try` and `map_err`; no exceptions.
- Lists, maps keyed by any value type without floats or collections, ordered maps and sets, priority
  queues, deques, `bytes`.
- Typed holes, property tests, contracts, `@spec` annotations.

**Toolchain**

- `vo check` with stable error codes and mechanical fixes, `vo run`, `vo test` (selection, coverage,
  mutation), `vo fmt`, `vo effects`, `vo doc`, `vo explain`, `vo reference`, `vo package`.
- `vo query`, `vo impact` and `vo edit` for questions and changes by structure, not by text.
- Deterministic runs: `--seed`, `--clock-ms`, `--record` and `vo replay`, `--trace`, time and memory
  limits.
- `vo build`: a program as one executable that prints what it may touch (`--vo-effects`).
- JSON output for every command (`--json`, schema 1).

**Standard library**

- `std.json`, `std.text`, `std.time`, `std.random`, `std.math`, `std.bytes`, `std.collections`,
  `std.option`, `std.regex`, `std.fs`, `std.process`, `std.http` (client with HTTPS, server with worker
  processes), `std.sqlite`, `std.web`, `std.crypto`.
