# vo Security Model

What vo protects, against whom, and what it promises. Every security review and every spec that adds
an effect, an input format or a command is checked against this document.

## The boundary

**A vo program can do nothing outside its grant.** The grant of `vo run` is the `uses` clause of `main`;
the grant of `vo test` is each test's `uses` clause. A grant names effects and, for most, scopes:

| Effect | What it allows | Scope |
|---|---|---|
| console | write stdout and stderr | — |
| input | read stdin | — |
| file.read, file.write | read or write files; list directories, look at paths, append, create directories (`std.fs`) | directories, relative to where the program starts |
| file.delete | delete files, links and empty directories; rename (it removes the old name) | directories, like `file.write` |
| net | HTTP requests | host names |
| clock, random | the time and the machine's time zone setting (`std.time.local_zone` reads the `TZ` variable and `/etc/localtime`, and nothing else of the environment or the file system); random numbers | — |
| env | environment variables | variable names |
| serve | answer HTTP requests | an address (`"8000"`: this machine; `"0.0.0.0:8000"`: the network) |
| window | open one window on this machine's display, draw in it, and see the keys and the mouse while it has the focus (`std.window`) | — |
| process | start a named program and wait for it (`std.process`) | programs: a name found through `PATH`, or a path; required (E0512) |

The promise holds **whatever the rest of the program does**: every function, anonymous function,
imported file, standard-library function and package runs within the grant, however it was written and
by whom. This is what lets a person run code an agent wrote after reading one line: `main`'s `uses`
clause. `vo.effects` (per function) and `vo.packages` (pinned packages) make the rest reviewable, but
the enforcement does not depend on anyone reading them.

The trusted computing base is the `vo` binary (with its embedded standard library and, since spec
019, the vendored TLS library Mbed TLS, since spec 020 the vendored math library CORE-MATH, and since
spec 026 the vendored database engine SQLite, all under `third_party/`, pinned and updated under
constitution 1.5.0: Mbed TLS and SQLite to a release, CORE-MATH, which publishes none, to a commit, each
with the hash of every kept file, checked by `make lint`) and the Linux kernel. Nothing else is trusted: not the program's source, not its packages, not its inputs.

## Attackers

| ID | Attacker | Controls | Wants |
|---|---|---|---|
| A1 | **Hostile program author**: an agent or a person writing vo code that someone else runs; a package author | all vo source except the grant the runner reviewed | to act outside the grant: read secrets, write elsewhere, reach other hosts, run commands, persist; or to hide what the program does |
| A2 | **Remote peer**: an HTTP server the program talks to, a DNS responder, a client of a vo server | bytes on the network | to take over or crash the program or server, read data it should not, or exhaust it |
| A3 | **Hostile data**: files and stdin the program reads within its scopes, JSON, a recording given to `vo replay`, a `vo.packages` manifest or package directory, source given to `vo check`/`fmt`/`doc`/`query`/`edit` | the bytes of one input | to turn input into code execution, effects outside the grant, or writes the command does not document |
| A4 | **Local process** running beside the program as another user or the same user | the file system the program uses (renames, symlinks); what answers on a display's socket (an X server, or something in its place) | to redirect a scoped file access outside its scope; to crash or take over a program with a window |

Out of scope: an attacker who can change the `vo` binary or the runner's account, the kernel, physical
or side-channel access (timing, cache), the confidentiality and integrity of plain `http://` on the
network (anyone on the path can read and change it; `https://` is verified, see the known limits), and
the build
toolchain that produced `vo`.

## Security properties

Each property is a claim the review must try to break; each break is a finding.

- **S1 Static containment.** A program whose code needs an effect, or a scope, outside its grant does
  not check (E0501, E0503) and is not run. No construct (function values, generics with effect
  parameters, anonymous functions, imports, packages, contracts, properties) hides an effect from the
  checker. A function that declares a scoped effect without scopes (one that is given its target) may
  be called under a scoped declaration: the checker then knows the effect and not the target, which S2
  checks (spec 050).
- **S2 Run-time containment.** Every effectful operation checks its target at run time (R0010) against
  every declaration on the call path that has scopes for the effect, from the running function to the
  root grant (`main`'s, or the test's or property's clause): file paths after
  resolving `.`, `..`, absolute paths and symbolic links; host names; variable names; serve addresses.
  This holds inside library functions, anonymous functions and packages, which have no declaration of
  their own and are bound by their callers', and during replay (lexically: replay never looks at the
  file system). A function with an effect parameter is bound like any other for what its own code does
  (its body, its anonymous functions, what they call by name). It does not bind what it reached only
  through the parameter: a function value of type `fn() uses E`, also when a builtin or another generic
  function runs it on its behalf; that code is bound by the functions that supplied it and their
  callers (spec 062, `specs/062-generic-own-scope/contracts/call-path.md`). A scoped file is opened
  from its scope directory (itself opened from the directory the program started in) one path
  component at a time without following links, so a link swapped in after the check fails the open
  instead of escaping; links inside a scope that stay
  inside it work, absolute ones or ones leaving it do not (spec 013): a path inside the scopes as
  written that a link leads out of is `err("link outside the scope")`, not R0010, since the program
  cannot know what links the disk holds (spec 112); nothing outside is touched either way. A scope that
  names a file (spec 113) is reached as that name in its resolved directory, opened without following
  a link like the last component of any path; delete and rename may remove it, never a scope directory. Paths with a
  NUL byte are refused.
  Spec 017's directory operations (listing, information, append, create, delete, rename) reach their
  target the same way and then act through the `*at` system call on the parent directory, so a swapped
  link cannot redirect them either; deleting and renaming act on a link itself, never on its target,
  and never remove a scope directory itself. A listing reports a link's target kind only when the
  target is inside the grant. A program is allowed only when its text matches a `process` scope of
  both grants exactly. SQLite (spec 026) reaches files only through vo's own OS layer
  (`src/sqlite_vfs.c`), which checks every file SQLite opens (the database, its journal, files of
  `attach` and `vacuum into`) against both grants and opens it the same way; a database's effects are
  part of its type (`Database[uses file.read, file.write]`), and every statement on a file database
  checks them again at run time, so a handle built by hand (`new Database { id: 0 }`) is R0010.
  Temporary files stay in memory, and the pragmas that name directories are refused. In WAL mode (spec
  079) the log `NAME-wal` is opened like the journal and the index `NAME-shm` is checked against both
  grants (read and write) the same way, then mapped shared (`mmap`, already among the system calls) so
  that connections in other processes see one index; with `file.read` alone both are opened and
  mapped read-only. Nothing outside the database's directory is reached.
- **S3 No other capabilities.** The only things a program can do are the effects above. The binary
  reaches 64 system calls (`src/platform/*.h`). The latest is `mprotect` (spec 144), called once, at the
  start, to make generated code executable (S4). Processes are created only for tasks (spec 016: copies
  of the program, which share nothing), for server workers (spec 028: copies of the program that hold no
  connection and no listening socket, only pipes to their server) and for `process` (spec 017); signals
  are sent only to those children and their process groups; no native code
  loading (SQLite is built without extension loading), no raw sockets, no file descriptors a program
  can name. `vo run --port N` (spec 145) moves an HTTP server to another port for the person who starts it:
  never to another interface, and a program cannot read or set it. No environment variable, file or
  argument outside the grant changes what a program may do.
  The effect `window` (spec 167) reaches the display's socket in `/tmp/.X11-unix`, and to connect the runtime reads
  `DISPLAY`, `XAUTHORITY`, `HOME`, the authority file and the machine's name; the program is given none of them. X11 itself lets
  any client see every key and window, but the runtime asks only for its own window's events and sends only the
  requests of `specs/167-window/contracts/x11.md`, so a program cannot watch other windows or the screen. Workers, tasks
  and request workers do not hold the connection (R0007, E0511).
  Embedding (specs 111 and 147) reads files when a program is checked, without an effect, and only inside the
  entry file's repository. `embed_dir` takes only the endings the source names, never a name that begins with `.`,
  and refuses links, so a `.env`, an editor's copy or a file linked from elsewhere does not end up in an executable
  because it lay in the folder.
- **S4 Memory safety.** No program and no input (A1-A3) makes the toolchain read or write memory it
  does not own, or run code other than the program's: overflows, out-of-bounds access, division by zero,
  stack exhaustion and allocation failure are runtime errors with a code, not undefined behavior.
  SQLite's memory is its own fixed heap (64 MiB, outside the collected heap); a damaged database file is
  an `err("corrupt: ...")`, never a crash (tests/sqlite_fuzz.py).
  **Generated code (spec 144):** on x86-64 and ARM64, vo translates a program's functions to machine code when it
  starts. It comes only from bytecode that vo itself compiled from the checked program, and makes the same
  overflow, bounds and stack checks as the interpreter. The memory is written first and then made executable
  and read-only: none is ever both writable and executable, and nothing is generated later. Where the system
  refuses executable memory (systemd's `MemoryDenyWriteExecute=yes`, SELinux), the interpreter runs the
  whole program, with the same results; there is nothing to configure. A seccomp filter must let `mprotect`
  through or answer it with an error: one that kills the process on it kills vo. `tests/native.py` checks the
  memory maps and the refusal.
- **S5 Bounded resources.** Time (`--timeout`, default 10 s, per request for servers), live memory
  (`--max-memory`; for `serve_workers`, per worker, as `--timeout` is per handler call and per setup), stack depth, HTTP responses (16 MiB), server requests (head 64 KiB, 100 headers, body
  16 MiB, 10 s to arrive) are limited, and reaching a limit is a reported error. A request that
  the server has no memory left for (the program's own data counts too) is answered 503, and the server goes on. `--timeout 0` turns the
  time limit off on purpose. Regular expressions (spec 025) are safe on hostile patterns and texts:
  matching never backtracks, so one search takes time linear in the text for every pattern; an
  operation over every match (`all_matches`, `replace_matches`, `split_on`) makes one search per match, which for
  some patterns (`x+y|x`) is quadratic in the text, and stops at `--timeout`; and a pattern from data (`parse_regex`) is bounded (10,000 bytes, repetition counts up to
  1,000, 20,000 instructions after repetitions, groups nested 200 deep) or refused with an `err`; the
  compiled patterns are kept in a cache of 16. SQL statements stop at `--timeout` (a progress handler
  every 1,000 SQLite steps), waiting for another process's lock is bounded (5 s, never past the
  deadline), and SQLite's heap is fixed (64 MiB: a statement needing more is `err("nomem: ...")`).
- **S6 Commands that do not run programs are safe on hostile source.** `vo check`, `fmt`, `doc`, `query`,
  `explain`, `effects`, `package` and `edit` never execute program code, and write only what they
  document (`fmt` and `edit`: the program's files; `effects --update`: `vo.effects`; `package`:
  `vo.packages`; `--trace`/`--record FILE`: that file).
- **S7 Replay containment.** `vo replay` reads and writes nothing but the recording: no files, network,
  environment, clock or stdin. A hostile recording can only feed the program wrong inputs or be refused
  (T0008); it cannot widen the program's grant, which replay checks as in the recorded run.
- **S8 Package integrity.** A package runs only when its files hash to the pin in `vo.packages` (E0701),
  and the bytes that ran are the bytes that were hashed; a directory that cannot be read, or a link
  leading outside the package, refuses it (E0702). A package has no grant of its own and cannot be
  imported past its exports. An import never reaches a file outside the program's tree or a listed
  package through a link (E0211).
- **S9 Server robustness.** A vo server listens only on its declared address, reads up to 64 connections
  at once and answers them one handler call at a
  time (with `serve_workers`, one per worker, up to 64 workers, every worker with `main`'s grant), and
  keeps serving after malformed, oversized or failing requests; a worker that dies is replaced and only
  its request fails (500); no request makes it crash, grow without bound, or run outside its grant.

## Known limits (accepted, documented)

- **HTTPS, plain HTTP and DNS** (spec 019): `https://` requests are sent only after the server's
  certificate chain is verified against the machine's trust store (plus `--ca-file` authorities given
  by whoever runs the program), for validity now and for the host; TLS 1.3 and 1.2 with forward-secret
  authenticated ciphers only, and nothing turns verification off. This protects the confidentiality
  and integrity of the exchange and the server's identity. It does not cover: plain `http://` URLs
  (an A2 attacker on the path can change them), DNS (no DNSSEC; a spoofed address fails verification
  instead of connecting), certificate revocation (no OCSP or CRL: a revoked certificate is accepted until
  it expires), a compromised server or authority, and side channels. Programs must still treat network
  input as untrusted data, which S4 and S5 protect the toolchain from.
- **Serving HTTPS** (spec 083): a server on an address from `http.tls()` answers TLS 1.3 and 1.2 with the
  same algorithms as the client, so the traffic between clients and the service is confidential and
  cannot be changed on the way, and clients can verify the service. The handshakes run in terminator
  processes beside the server, which alone hold the parsed key once serving starts (unless std.tcp also
  uses the pair, in the program's own process); a slow or broken
  handshake never reaches the program (each terminator holds at most 128 connections, then stops
  accepting). It does not cover: the key file on disk (anyone who can read it can impersonate the
  service: vo warns when it has group or other permissions, and never prints, logs, traces or records
  its bytes), client certificates (no mutual TLS), several certificates per address (no SNI choice), or
  revocation of the server's own certificate. A std.tcp server on such an address handshakes in the
  program's own process.
- **64 connections**: a vo server reads up to 64 connections at once (spec 016), each with 10 s to send
  its request; 64 slow clients can still hold it (a denial of service that the limits bound but do not
  prevent), and a handler that waits delays the next one.
- **A granted program is not confined** (spec 017): `process("git")` allows starting `git`, which then
  runs with the rights of the user running `vo`, outside the program's file, network and environment
  scopes. Granting a program grants everything it can do; whoever can replace that program's file (A4)
  decides what runs. Confining children to the grant is planned (roadmap).
- **Escaped grandchildren** (spec 017): a run kills the child's process group when the child ends or
  the time is up, and the child dies with `vo`; a grandchild that leaves the group (`setsid`), or any
  grandchild when `vo` itself is killed with SIGKILL, survives.
- **Console output is not filtered**: a program (or data it prints) can send terminal escape sequences
  to the runner's terminal.
- **Recordings contain the inputs**: file contents, variables and HTTP traffic a program read are in its
  recording, and so are the bytes `std.crypto.random_bytes` returned (tokens, keys, salts); recordings
  are as sensitive as those inputs. A server's recording keeps each request as it arrived: the
  passwords of sign-in forms and `Authorization` headers, and the session cookies of signed-in
  browsers (spec 052, decided to keep replay exact). Keep it like the application's database. Test recordings (`vo test --record`, spec 054) are meant to be committed: they write the values of `Authorization`, `Proxy-Authorization`, `Cookie`, `Set-Cookie` and of headers, query parameters and variables named with `--redact` as `[redacted]`; a secret in a body or a URL path is kept, so recording uses test credentials. Log records (`std.log`, spec 055) are written `[redacted]` where a field, a nested member or a header's name looks like a secret (password, passwd, secret, token, key, authorization, cookie, session, and words given to `redact_logs`); a secret under another name is written as it is, and W0506 points at a field whose value is a secret-named variable. The request steps log route patterns, never paths or bodies.
- **Sealed data** (spec 150): `std.crypto.seal` is XChaCha20-Poly1305 (Monocypher) with a random 24-byte nonce for
  each value and the context as additional data. A change to any byte, another key or another context gives one error,
  and nothing is decrypted before the tag is checked. It does not hide the data's length, nor that a value was replaced
  by an older one with the same context. The key and the data are ordinary values of the program, as `std.crypto`'s other
  secrets are: they stay in its memory until it is reused, and a value of type `bytes` shows its first 32 bytes, which is a
  whole key, in a runtime error's trace, in `--trace` output and in a failed `expect_eq`. A recording holds the nonces, and the key
  if it came from a variable or a file. Not covered: getting, changing or storing the key.
- **Forms with files** (spec 152): `web.form_parts` reads a multipart body strictly. A missing boundary, a body cut short, a
  parameter or header given twice, nested parts and transfer encodings are refused, not guessed at, since a proxy that reads
  a form another way could let something past. `web.part` refuses a field that comes twice for the same reason. A
  part's filename and content type are the client's claims and are given as sent: the documentation says never to use the
  filename as a path. When sending, a name with a line break or quote is encoded, so it cannot add a header.
- **Compressed answers** (spec 151): the size of a compressed answer shows how much of it repeats. When an answer holds a
  secret and also text an attacker chooses, and the attacker can make a browser ask for it and see the size, the secret can
  be found byte by byte (BREACH), over TLS too. So `std.web` compresses only where the program adds the step `compressed`,
  for the paths it names, and the documentation opens with when not to. vo cannot tell which answers hold a secret.
- **A target that is a value is checked when it is used** (spec 050): a function with scopes may call
  a helper or a package function that is given its target; a target outside the scopes stops the
  program at that operation (R0010), not at `vo check`. Literal targets passed to the file, `env` and
  `process` functions are checked before the program runs; literal hosts are not.
- **Browser sessions** (spec 052): `std.security`'s browser way signs a browser in with a session
  cookie. What it answers for each threat, and what it leaves to the application:
  - *a stolen cookie*: `HttpOnly` keeps it from scripts, `Secure` and the `__Host-` name keep it off
    plain HTTP and sibling subdomains, a session lasts a fixed lifetime, and sign-out ends it in the
    application's storage, so a copy stops working at once; a session is not bound to an address or a
    device;
  - *session fixation*: a session value is made only by a successful sign-in, from 16 random bytes,
    and an older session of the same browser is ended;
  - *cross-site request forgery*: a request signed in by the cookie with a method other than `GET`,
    `HEAD`, `OPTIONS`, and every post of the sign-in form, must say it comes from the application's own
    origin (`Sec-Fetch-Site`, else `Origin`), or it is refused with 403 before the operation runs;
    `SameSite=Lax` is a second layer. A `GET` route that changes something is not protected: changes
    are posts;
  - *scripts reading the cookie*: `HttpOnly` (keeping scripts off the frontend's pages is the
    frontend's part);
  - *open redirect*: the page to return to after signing in is followed only when it is a path of the
    application (`local_path`);
  - *the timing of the name lookup*: an unknown name costs the same password check as a wrong
    password;
  - *a copy of the session storage*: it holds the SHA-256 of each session value, never the value;
  - *guessing*: 128 random bits per session; *brute force* is not limited: every refusal is a security
    event with the name, which an application can count to slow or lock an account.
- **Parquet files from outside** (`std.parquet`, spec 155): a few kilobytes can stand for gigabytes, so `open_table` and
  `open_table_bytes` take the most memory that reading may use at one time, `max_bytes`, and there is no default. The footer,
  pages, dictionaries and values are counted before they are made, roughly, and what goes past it is an `err`. Every length,
  offset, count and index in the file is checked, and page checksums where the file has them. It does not limit time, which
  `--timeout` and a job's own deadline do, nor what `visit` keeps.
- **Event streams and WebSockets** (spec 063): a conversation is a connection, so it is covered by the
  effects that already exist: reading a stream or opening a WebSocket needs `net` with the host and
  port in its scope (R0010 otherwise, before anything is sent), answering one needs `serve`. A
  WebSocket route names the origins whose browser pages may connect; any other `Origin` is refused
  with 403 before the handler runs, `[]` admits only clients that send no `Origin` (other programs),
  and admitting every site takes the word `"*"` in the source. A handler that holds a conversation
  holds one of the server's worker processes: each route bounds how many it holds (`max_open`), the
  server never gives away its last free worker, and a request beyond the bound is answered 503, so
  idle clients cannot stop the API (S9). An event stream handed to the server (`subscribe`, spec 070)
  holds no worker: the server holds at most `max_held` of them (1,000 by default, 4,096 at most; 503
  beyond), drops a client that has gone, takes nothing for 30 seconds or has more than 1 MiB waiting,
  and closes them all when it stops. A client cannot name a topic: the handler chooses the topics from
  the request it checked, and that choice is the only authorization of what a stream receives.
  `publish` is open to every handler of the server and to its background function. A WebSocket
  conversation handed to the server (`ws_hold`, spec 071) holds no worker either: at most `max_held`
  (1,000 by default; held streams and conversations together at most 4,096), each message at most the
  route's limit, at most 64 messages or 1 MiB waiting to be handled before the server stops reading that
  client (and for all clients together a quarter of `--max-memory`), 1 MiB waiting to be sent before it is dropped, a ping after 25 seconds without a word from the
  client and a drop after 60 seconds of it. Its topics are the accepting handler's choice and its `HeldId` the
  program's to hand out: those are the only authorization of what a conversation receives and who may
  move or close it. A failing message function closes only its own conversation (1011). A room's state
  (spec 073) is the program's data kept by the server between calls, at most 64 KiB per room and 1,024
  rooms unless the program sets other limits (1 MiB and 4,096 at most); a call that fails or returns more
  leaves it as it was, and a room's name, like a topic, is the program's to hand out. A rate limit
  (`std.shared`, spec 149) counts in 16 MiB that the server's workers share, 524,288 keys of all the
  program's limits together. When it is full, a new key is refused and none is dropped, so a caller with
  many keys cannot reset its count; it can keep new callers out until a window has passed, so a limit's key
  should be something a caller cannot choose freely, such as its address or its account. The table holds salted
  hashes, never the keys, and a recording has a limit's name only. It is lost at a restart and is one server's: a
  count that must survive, such as wrong passwords, belongs in the database. Every frame and event is checked (masking, reserved bits,
  lengths, UTF-8, close codes, sizes up to the message limit, 1 MiB by default); a peer that breaks the
  protocol gets the matching close code and the program an error value. Not covered: compression
  (none is offered; it would let an attacker who controls part of a message guess a secret beside it),
  and rate limiting of conversations (its own roadmap row). The 4 key bytes that mask each frame a
  client sends, and the handshake's key, come from the system's random source without the `entropy`
  effect: they never reach the program and change nothing it sees, prints or replays (as TLS's own
  randomness), and a recording holds them so a replay sends the same bytes. In recorded tests the
  handshake's `Authorization` and `Cookie` values, and headers named by `--redact`, are kept as
  `[redacted]`.
- **URLs that others choose** (spec 153): `http.fetch` connects only to public addresses. The name is looked up once for each
  connection, the address found is compared with IANA's special-purpose ranges and multicast, and that address is the one
  connected to, so a changing DNS answer gains nothing. Every redirect is checked in the same way, and by the `net` scope,
  where a host outside is an `err`, since an outsider must not be able to stop the program. Only https on port 443 unless the
  program says more; secret-like headers do not follow a redirect to another host, scheme or port; the time and size are bounded.
  The `err` says that the address is not public, never which it was. Not covered: a public host that itself forwards
  requests; a service on a public address that trusts the program's own; `get`, `post` and `send`, which are for hosts the
  program chose, so a webhook sent to a user's URL is not checked.
- **The grant is only as good as its review**: a broad grant (`file.read("./")`, an unscoped `net`) is
  honored as written.

## Open questions for the first review

Answered by [review 1](reports/security-review-1.md) (both confirmed: H4, and H7-H9/C5/L6 among the parsers) and
fixed by spec 013. Recorded here so the review started from what was already known, not as accepted
limits:

- **Check-then-open (A4)**: `rt_check_path` resolves the path (following links) and the file is then
  opened by its original path, which follows links again. A local process that swaps a symbolic link
  between the two steps may redirect the access outside the scope. A vo program cannot create links
  itself (no such system call is reachable), so this needs A4.
- **New C parsers** reachable by A2/A3: the server's request framing (`src/serve.c`), the recording
  reader (`src/replay.c`), the manifest reader (`src/packages.c`), DNS answers (`src/net.c`).

## Review method

Each area is reviewed against the properties above, by reading the code and by trying to break it with
a proof of concept (a vo program, an input file, a request). A finding records the property it breaks,
the attacker, a reproduction, the impact and a severity:

| Severity | Meaning |
|---|---|
| Critical | breaks S1-S4 or S7 for A1-A3: effects outside the grant, or code execution |
| High | breaks S4/S6/S8/S9 with a narrower precondition (A4, unusual flags), or a crash of a server |
| Medium | a resource limit that can be exceeded (S5), a documented write that goes elsewhere, a misleading grant |
| Low | hardening: a defense-in-depth gap with no known exploit |

Fixes are specified (Spec Kit) with each finding as a requirement and its reproduction as the first
failing golden case.
