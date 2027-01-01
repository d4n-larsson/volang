# Files and processes

`read_file` and `write_file` read and replace whole files. For everything else on the file system,
`std.fs` lists directories, looks at paths, appends, creates directories, deletes, renames, replaces and sets
the executable bit, and `std.process` runs other programs. Each needs an effect with a scope, so a
reviewer reads in `main`'s `uses` clause where a program may change files and which programs it may
start.

## Directories and paths

`list_dir(path)` returns the entries of a directory, sorted by the bytes of their names, each with
what it is; `info(path)` says what is at one path. A missing path is a value (`Info.missing`), not an
error. Both need `file.read`, with a scope covering the path:

```vo
import std.fs;

fn describe(i: fs.Info) -> str {
    match i {
        case missing {
            return "missing";
        }
        case file(size) {
            return "file of " + str(size) + " bytes";
        }
        case directory {
            return "directory";
        }
        case other {
            return "something else";
        }
    }
}

fn main() -> result[void] uses console, file.read("notes/"), file.write("notes/") {
    try fs.make_dir("notes/old");
    try fs.append_file("notes/b.txt", "second\n");
    try fs.append_file("notes/a.txt", "first\n");
    for e in try fs.list_dir("notes") {
        print(e.name + ": " + describe(e.info));
    }
    print("notes/c.txt: " + describe(try fs.info("notes/c.txt")));
    return ok();
}
```

```output
a.txt: file of 6 bytes
b.txt: file of 7 bytes
old: directory
notes/c.txt: missing
```

`walk(dir)` returns every file below a directory, sorted, as paths you can pass to `read_file`; it
does not follow links into directories. An entry that is a symbolic link has `link: true` and the kind
of its target when the target is inside your `file.read` scopes (`other` otherwise), so a listing
never tells you about files outside the grant. Names that are not UTF-8 are left out.

`modified(path)` is when a file or directory last changed, in milliseconds since 1970 (as `std.time`
counts), `executable(path)` whether it is a file its owner may run, and `mode(path)` its permission bits
as three octal digits, such as `"644"`; all three are `err("not found")` for a missing path. Files vo
creates are 644: `set_mode(path, "600")` makes one private, and `mode` with `set_mode` copies a file's
permissions to another. A build tool, for example, compares a file's time and size with the last build's
before it hashes the content.

## Changing files

| Function | Effect | Fails with |
|---|---|---|
| `append_file(path, text)` | `file.write` | `"is a directory"`, `"permission denied"`, ... (creates a missing file) |
| `make_dir(path)` | `file.write` | `"not a directory"` (a file in the way), `"already exists"` (a file there) |
| `delete(path)` | `file.delete` | `"not found"`, `"not empty"` (only empty directories) |
| `rename(from, to)` | `file.delete` for `from`, `file.write` for `to` | `"already exists"` (nothing is overwritten), `"not found"` |
| `replace_file(from, to)` | `file.delete` for `from`, `file.write` for `to` | `"not found"`, `"is a directory"` (at `to`), `"not a regular file: FROM"`; moves the file over `to` in one step, with `from`'s permission bits |
| `set_executable(path, on)` | `file.write` | `"not found"`, `"not a regular file"`; `true` lets whoever may read the file run it, `false` no one |
| `set_mode(path, bits)` | `file.write` | `"not found"`, `"invalid mode: X"`; a file or a directory; bits are three octal digits as `chmod` takes them, such as `"600"` |
| `write_atomic(path, b)` | `file.write` | `"not found"` (no such directory), `"is a directory"`; a reader sees the old file or the new one whole |
| `copy(from, to)` | `file.read` for `from`, `file.write` for `to` | `"cannot read FROM"`; the bytes and permission bits, replacing `to` atomically |
| `copy_tree(from, to)` | `file.read` for `from`, `file.write` for `to` | `"a link in the tree: PATH"`, `"cannot copy a directory into itself: TO"` |
| `delete_tree(path)` | `file.read`, `file.delete` | a file, a link or a directory with everything under it; a missing path is ok |

Deleting is its own effect. `file.write("out/")` lets a function create and replace files but not delete
them, so "gains file.delete" stands out when you review a change (see [Effects](effects.md)). `delete`
removes a link, never what it points to, and neither `delete` nor `rename` removes a scope directory
itself. With `file.delete("tmp/")` everything inside `tmp/` can go, but `tmp/` stays. A scope that names a
file is different: `file.delete("app.lock")` exists to remove that file, so it can. `delete_tree` deletes
a whole tree the same way: never through a link, and a scope directory itself stops the program (R0010)
before anything is deleted.

`write_file` and `write_bytes` replace a file in place, so a program that stops halfway, or one reading at
the same time, can see half of it. `write_atomic` writes the bytes beside the file and renames them over
it: a state file or a cache entry written with it is always whole. A file too big to hold in memory is written beside its target (by appends, say) and moved over it with
`replace_file`, which syncs it first: a reader of the target never finds it missing or half written. To make a private directory, `make_dir`
then `set_mode(dir, "700")`. `real_path(p)` is `p` absolute with its links resolved (`real_path(".")` is the
directory the program runs in), and `walk_relative(dir, skip)` lists the files under `dir` relative to it,
not entering the directories `skip` names. Paths themselves (the directory, extension, joining, globs) are
`std.path`'s.

```vo
import std.fs;

fn main() -> result[void] uses console, file.write("tmp/"), file.delete("tmp/") {
    try fs.make_dir("tmp");
    try fs.append_file("tmp/draft.txt", "text\n");
    try fs.rename("tmp/draft.txt", "tmp/final.txt");
    match fs.rename("tmp/missing.txt", "tmp/final.txt") {
        case ok() {
            print("renamed");
        }
        case err(e) {
            print("rename: " + e);
        }
    }
    try fs.delete("tmp/final.txt");
    print("done");
    return ok();
}
```

```output
rename: not found
done
```

Every path is checked at run time against your scopes ([R0010](../errors/R0010.md) outside them), and the
operation then stays beneath the scope directory, so a symbolic link that another process swaps in cannot
redirect it. A path inside your scopes whose symbolic link points outside them, such as a link a user put
in the project, is `err("link outside the scope")` from every function, so a program that walks a tree
meets it as an error it can report; `delete` removes the link itself.

## Files in the program

`embed("PATH")` is the text of a file that belongs to the program, such as help text, a default
configuration or SQL, and `embed_bytes("PATH")` is a file's bytes. The checker reads the file once, so the
program needs no `file.read` to use it, and `vo build` puts the file into the executable. PATH is a
literal or a constant, relative to the file that names it. It may go up with `..` as long as the file
stays inside the git repository of the entry file. A repository at or above your home directory does not
count, and without a repository the file must be inside the entry file's directory.

```vo
# file: main.vo
const usage = embed("usage.txt");

fn main() uses console {
    write(usage);
}
```

```text
# file: usage.txt
usage: notes add TEXT | notes list
```

```output
usage: notes add TEXT | notes list
```

A missing file, a file over 16 MiB (or 64 MiB embedded in all) or one outside the repository is
[E0218](../errors/E0218.md), and so is `embed` of a file that is not UTF-8. `embed` may be a constant's value and may stand where a literal is
required, so `sql(embed("report.sql"))` checks the file's SQL as `sql("...")` would. A change to an
embedded file is a change to the program: a replay notes it, and `vo impact` reports the functions that
embed the file.

### A folder of files

`embed_dir("PATH", ENDINGS)` puts the files of a folder into the program, such as the scripts and pictures of its
web page. It gives a `map[str, bytes]` whose keys are the paths inside the folder, in sorted order:

```vo
# file: main.vo
fn main() uses console {
    let files = embed_dir("web", ["html", "js"]);
    for name in keys(files) {
        print(name + ": " + str(len(files[name])) + " bytes");
    }
}
```

```text
# file: web/index.html
<script src="/js/main.js"></script>
```

```text
# file: web/js/main.js
document.title = "Notes";
```

```output
index.html: 36 bytes
js/main.js: 26 bytes
```

Only files with one of the endings are taken, so a stray `notes.txt` or an editor's `main.js~` stays out, and so
does every file and folder whose name begins with `.`, such as `.env`. A new file with one of the endings needs no
change to the source. Folders inside the folder are included. A link in it is E0218, because it could
bring in a file from somewhere else. The rules above hold for each file, and a folder may give at most 1,000.

To serve the files over HTTP, use [`web.embedded`](apis.md#files-of-the-program).

## Running programs

`run(program, args)` starts a program, waits for it to end, and returns its exit code and output.
`run_with(program, args, input, env, dir)` also gives it text on standard input, environment variables
(`"NAME=value"`) and a working directory. `"./"` is the directory vo started in (where `run` starts
programs); any other directory must lie inside your `file.read` scopes, and is `err("directory not
found")`, `err("not a directory")` or `err("directory not accessible")` when the program cannot start
there. A program written with a `/` (`"tools/gen"`) is still found from the start directory. There is no
shell, so each argument reaches the program exactly as written, and spaces, quotes, `;` and `$(...)` mean
nothing special.

```vo
import std.process;

fn main() -> result[void] uses console, process("echo") {
    let out = try process.run("echo", ["one two", "$(not run)"]);
    write(out.stdout);
    print("exit " + str(out.code));
    return ok();
}
```

```output
one two $(not run)
exit 0
```

- The `process` scope names each program: `"git"` is looked up through `PATH`, `"tools/gen"` or
  `"/usr/bin/git"` is that file. A scope is required ([E0512](../errors/E0512.md)), and the program you
  run must match one exactly, so `process("git")` does not allow `run("/usr/bin/git", ...)`.
- A non-zero exit is an `ok` result with that `code`; a program killed by signal n has code 128 + n.
  `err` means it could not run (`"not found"`, `"permission denied"`) or its output could not be
  returned (over 16 MiB, or not UTF-8).
- The program runs in the directory your program started in, with only the environment you pass (none
  for `run`), no other open files, and no input after `input`. `--timeout` stops it and everything it
  started.
- **A started program is not confined.** It can do anything the user running `vo` can, outside your
  program's other scopes. Granting `process("git")` grants whatever `git` can do, so grant only programs
  you would run by hand.

### Starting a program and going on

`run` waits for the program and, when it ends, ends everything it started. A program that must keep
running, such as a browser opening a link, is started with `start_detached(program, arguments, vars)`.
The call returns as soon as the program runs, and the program outlives the call and your program, in a
session of its own with standard input, output and error on `/dev/null`. Its exit status is never
seen; `err` means it could not start, as for `run`. The grant is the same `process("NAME")`, and no
shell is involved, so a URL is passed as it is.

A desktop program needs a few of your program's environment variables; `inherited(names)` gives
`NAME=value` for each one that is set, under your `env` scope. Under `vo test` nothing is started.
The call returns `ok`, and `started()` lists what the test asked for.

```vo-test
import std.process;

effects Opening = env("DBUS_SESSION_BUS_ADDRESS", "DISPLAY", "WAYLAND_DISPLAY"), process("xdg-open");

fn open(url: str) -> result[void] uses Opening {
    let vars = process.inherited(["DISPLAY", "WAYLAND_DISPLAY", "DBUS_SESSION_BUS_ADDRESS"]);
    return process.start_detached("xdg-open", [url], vars);
}

test "opens the link" uses Opening {
    expect(open("https://example.com/a b") == ok());
    expect(process.started() == [["xdg-open", "https://example.com/a b"]]);
}
```

```output
PASS opens the link (0ms)
1 passed, 0 failed
```

## Large inputs

`read_file`, `std.http.get` and `run` return everything at once, so the whole file, body or output has
to fit in memory (and a body in 16 MiB). For anything larger, or anything you want to see while it
arrives, four functions hand you one piece at a time. You pass a function; it is called once per piece
and answers `ok(true)` to go on, `ok(false)` to stop early, or an error, which becomes the result.
Nothing is left open when the call returns, and memory does not grow with the size of the source.

`each_line(path, f)` reads a text file line by line, and `each_chunk(path, size, f)` reads any file in
pieces of `size` bytes. What the function wants to keep goes into a record or list it captures:

```vo
import std.fs;

record Count {
    lines: int;
    errors: int;
    size: int;
}

fn main() -> result[void] uses console, file.read("./"), file.write("./") {
    try write_file("app.log", "start\nerror: disk full\nretry\nerror: disk full\nstop\n");
    let count = new Count { lines: 0, errors: 0, size: 0 };
    try fs.each_line("app.log", fn(line) {
        set count.lines = count.lines + 1;
        if find(line, "error") == 0 {
            set count.errors = count.errors + 1;
        }
        return ok(count.errors < 2);
    });
    print(str(count.errors) + " errors in the first " + str(count.lines) + " lines");
    try fs.each_chunk("app.log", 16, fn(piece) {
        set count.size = count.size + len(piece);
        return ok(true);
    });
    print(str(count.size) + " bytes");
    return ok();
}
```

```output
2 errors in the first 4 lines
51 bytes
```

To read one piece from the middle of a large file, without the rest, `read_at(path, offset, n)` gives up
to `n` bytes from byte `offset`: fewer at the end of the file, none past it. A program that serves parts
of a file (a range of a download, a piece of a shared file) reads only what it sends.

`run_lines(program, args, input, env, dir, f)` runs a program like `run_with` and calls the function with
each line of its standard output as soon as the program has written it, so a long build shows its
progress and can be stopped at its first error:

```vo
import std.process;

fn main() -> result[void] uses console, file.read("./"), process("sh") {
    let script = "echo compiling; echo linking; sleep 5; echo done";
    let out = try process.run_lines("sh", ["-c", script], "", new list[str], "./", fn(line) {
        print("> " + line);
        return ok(line != "linking");
    });
    print("exit " + str(out.code));
    return ok();
}
```

```output
> compiling
> linking
exit 137
```

`std.http.send_stream` takes the arguments of `send` and a function that gets the response's status
and headers with each piece of the body, at most 64 KiB at a time, with no limit on the whole:

```vo
import std.fs;
import std.http;

fn main() -> result[void] uses console, file.write("downloads/"), net("example.com") {
    let head = try http.send_stream("GET", "https://example.com/big.tar", new list[http.Header], "", 30000, fn(head, piece) {
        if head.status != 200 {
            return ok(false);
        }
        try fs.append_bytes("downloads/big.tar", piece);
        return ok(true);
    });
    print("status " + str(head.status));
    return ok();
}
```

- You declare the function's effects yourself. The first example needs nothing more; the second needs
  `console` because its function prints.
- A line comes without its line end (`\n` or `\r\n`). A line that is not UTF-8, or is longer than
  16 MiB, ends the read with `err("line N: ...")`. `each_chunk` takes a size from 1 to 16 MiB.
- Only regular files can be read in pieces; a pipe is `err("not a regular file: read it whole with
  read_file")`.
- Stopping `run_lines` kills the program (its code is then 137, unless it had just ended by itself).
  When the output ends by itself, `run_lines` waits for the program and returns its code and standard
  error. There is no time limit per line, but `--timeout` bounds a silent program.
- `send_stream`'s time limit bounds sending the request and receiving the response's head together
  (with at most 8 interim `1xx` responses, and a head of at most 64 KiB), each wait for a piece of the
  body, and the trailers together. It does not bound the whole transfer, which your function can
  stop. Redirects are returned, not followed.
- A recording holds every piece that was delivered, so it is as large as what was read.
- Writing already works piece by piece, with `append_file` and `append_bytes`, and so does reading
  standard input, with `read_line`, or with `std.bytes.read_stdin_line(limit)` for lines of any bytes.

## A log that survives a power cut

A program that appends to a file and is stopped halfway leaves half an entry at the end. `fs.truncate_file(path, size)` cuts it
off: it keeps the first `size` bytes, whatever the size of the file. It never makes a file longer; a size past the end is an `err`.

What a program has written survives the program's end, but at first it is only in the system's memory. `fs.sync(path)` waits until it is
on the disk. That takes milliseconds, so call it once after many writes. The name of a new file is in its directory: sync that too.

```vo
import std.bytes;
import std.fs;

# Appends an entry, and takes it back when it could not be written whole.
fn append_entry(log: str, size: int, entry: bytes) -> result[int] uses file.write {
    match fs.append_bytes(log, entry) {
        case ok() {
            try fs.sync(log);
            return ok(size + len(entry));
        }
        case err(e) {
            try fs.truncate_file(log, size);
            return err(e);
        }
    }
}

fn main() -> result[void] uses console, file.write("data/") {
    try fs.make_dir("data");
    try write_file("data/log", "");
    print(str(try append_entry("data/log", 0, bytes.from_text("first\n"))));
    return ok();
}
```

## Replay and tests

Listings, file information, results of changes and program outputs count as inputs. `vo run --record`
saves them and `vo replay` feeds them back without touching a file or starting a program (see
[Determinism](determinism.md)). Tests declare the same effects, for example
`test "build" uses file.read("fixtures/"), process("tools/gen") { ... }`.
