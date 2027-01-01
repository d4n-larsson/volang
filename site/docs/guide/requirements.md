# Requirements

A program can carry the list of what it must do, in a file `vo.spec` next to its code. The toolchain reads it. Every requirement the code names must exist, each requirement has a state that comes from the code and its tests, and a requirement can bound what its code may reach.

## Why a checked list

Work on a program usually starts from a list: these ten things must hold. The list lives in a document,
and the program refers to it by convention, an ID in a comment or in a test's name. Nothing checks the
convention. An ID with a typo points nowhere, a requirement that was dropped is still "tested", and
whether the work is done is a second list that someone keeps by hand and that is wrong by the afternoon.

In vo the list is a file the checker reads, and the state of the work is computed, never written down:

- a requirement is **open** while a hole names it,
- **failing** while a test that names it does not pass,
- **unproven** while no test names it,
- **proven** otherwise.

A requirement with others under it (`US1` with `US1/AC1`) is never ahead of them; the report names the one that holds it back.

There is nothing to tick off. Filling the hole, writing the test and making it pass are the only ways
to move a requirement, and `vo spec status` says where each one stands.

## The file

`vo.spec` sits beside the program's entry file, or in a directory above it. One requirement per line:
an ID, one space and a sentence. A line starting with `#` is a comment.

```text
# What the notes program must do.
FR-001 A note is saved and gets a new id.
FR-002 Notes are listed newest first.
    pure
US1 A visitor keeps notes.
US1/AC1 Saving a note and listing notes shows it first.
```

An ID is letters, digits, `-` and `_`, in parts separated by `/`. The toolchain gives the letters no
meaning, so `FR`, `US` and `SC` are your own conventions. A `/` makes a requirement the child of the ID before it, so
`US1/AC1` is a criterion of the story `US1`. The indented line under `FR-002` is its budget (below).

A line the toolchain cannot read is [E0123](../errors/E0123.md), with a fix when only the spacing is
wrong, and an ID defined twice is [E0124](../errors/E0124.md). Nothing rewrites the file. It is written
by hand, and its diff is what a reviewer reads to see what was asked for.

## Naming a requirement

Three things in a program name a requirement:

| Written as | Means |
|---|---|
| `@spec("FR-001")` above a `fn` | this function is part of the requirement's code |
| `@spec("FR-001")` above a `test` or `prop` | this test proves it |
| `todo("FR-001", "what is missing")` | part of it is not written yet |

One `@spec` can list several IDs. With a `vo.spec`, every ID must be defined in it:

```vo
# file: main.vo
@spec("FR-001")
fn save(ids: list[int], text: str) -> result[int] {
    push(ids, len(ids) + 1);
    return ok(len(ids));
}

@spec("FR-002")
fn newest_first(ids: list[int]) -> list[int] {
    let sorted = slice(ids, 0, len(ids));
    sort_by(sorted, fn(id) => 0 - id);
    return sorted;
}

@spec("FR-002", "US1/AC1")
test "newest first" {
    expect_eq(newest_first([1, 3, 2]), [3, 2, 1]);
}

@spec("FR_001")
test "saves" {
    expect_eq(save([1, 2], "milk"), ok(3));
}
```

```vo
# file: vo.spec
FR-001 A note is saved and gets a new id.
FR-002 Notes are listed newest first.
    pure
US1 A visitor keeps notes.
US1/AC1 Saving a note and listing notes shows it first.
```

```console
$ vo check main.vo
main.vo:20:7: error[E0125]: `vo.spec` defines no `FR_001`.
  20 | @spec("FR_001")
     |       ^^^^^^^^
  fix: replace with `FR-001`
1 error, 0 warnings
```

[E0125](../errors/E0125.md) offers a fix only when exactly one defined ID is within two edits and has the
same digits. `FR-003` where only `FR-001` exists is another requirement, not a typo, so there the message
says to add it to `vo.spec` or correct the ID. In a program without a `vo.spec`, IDs only
need the right shape.

## The state of the work

Here `save` is not written yet, and nothing tests it:

```vo
# file: main.vo
@spec("FR-001")
fn save(ids: list[int], text: str) -> result[int] {
    return todo("FR-001", "append the note, return its id");
}

@spec("FR-002")
fn newest_first(ids: list[int]) -> list[int] {
    let sorted = slice(ids, 0, len(ids));
    sort_by(sorted, fn(id) => 0 - id);
    return sorted;
}

@spec("FR-002", "US1/AC1")
test "newest first" {
    expect_eq(newest_first([1, 3, 2]), [3, 2, 1]);
}
```

```vo
# file: vo.spec
FR-001 A note is saved and gets a new id.
FR-002 Notes are listed newest first.
    pure
US1 A visitor keeps notes.
US1/AC1 Saving a note and listing notes shows it first.
```

```console
$ vo spec status main.vo
open     FR-001 A note is saved and gets a new id.
    hole main.vo:4:12 in save: append the note, return its id (result[int])
proven   FR-002 Notes are listed newest first.
proven   US1 A visitor keeps notes.
proven   US1/AC1 Saving a note and listing notes shows it first.
4 requirements: 1 open, 0 failing, 0 unproven, 3 proven; 0 holes name no requirement
```

`vo spec status` checks the program, runs the tests and properties that name a requirement, and prints
one line per requirement in the order of `vo.spec`. Under an open requirement come its holes, with the
type each needs; under a failing one, the tests that did not pass, by the identifier
`vo test --test` takes. `US1` has no test of its own, so it takes the least advanced state of its
criteria. The command exits 0 only when every requirement shown is proven, which makes it a check for
CI.

Fill the hole and add a test, and the same command says so:

```vo
# file: main.vo
@spec("FR-001")
fn save(ids: list[int], text: str) -> result[int] {
    push(ids, len(ids) + 1);
    return ok(len(ids));
}

@spec("FR-002")
fn newest_first(ids: list[int]) -> list[int] {
    let sorted = slice(ids, 0, len(ids));
    sort_by(sorted, fn(id) => 0 - id);
    return sorted;
}

@spec("FR-002", "US1/AC1")
test "newest first" {
    expect_eq(newest_first([1, 3, 2]), [3, 2, 1]);
}

@spec("FR-001")
test "saves" {
    expect_eq(save([1, 2], "milk"), ok(3));
}
```

```vo
# file: vo.spec
FR-001 A note is saved and gets a new id.
FR-002 Notes are listed newest first.
    pure
US1 A visitor keeps notes.
US1/AC1 Saving a note and listing notes shows it first.
```

```console
$ vo spec status main.vo
proven   FR-001 A note is saved and gets a new id.
proven   FR-002 Notes are listed newest first.
proven   US1 A visitor keeps notes.
proven   US1/AC1 Saving a note and listing notes shows it first.
4 requirements: 0 open, 0 failing, 0 unproven, 4 proven; 0 holes name no requirement
$ vo spec status main.vo US1
proven   US1 A visitor keeps notes.
proven   US1/AC1 Saving a note and listing notes shows it first.
2 requirements: 0 open, 0 failing, 0 unproven, 2 proven; 0 holes name no requirement
$ vo query specs main.vo
FR-001  vo.spec:2:1 requirement "A note is saved and gets a new id."
FR-001  main.vo:3:1 fn save
FR-001  main.vo:21:1 test "saves"
FR-002  vo.spec:3:1 requirement "Notes are listed newest first."
FR-002  main.vo:9:1 fn newest_first
FR-002  main.vo:16:1 test "newest first"
US1  vo.spec:5:1 requirement "A visitor keeps notes."
US1/AC1  vo.spec:6:1 requirement "Saving a note and listing notes shows it first."
US1/AC1  main.vo:16:1 test "newest first"
4 requirement IDs
```

An ID after the entry file shows that requirement and the ones under it. [vo query specs](../tools/query.md)
answers the static question, what names each requirement, without running anything.

## Budgets

The line under a requirement can say what its code may reach: `pure`, or `uses` and effects written
as after a function's `)` in the entry file (its constants and effect sets work there). Every function
annotated with that requirement must stay inside it:

```vo
# file: main.vo
@spec("FR-002")
fn newest_first(ids: list[int]) -> list[int] uses console {
    let sorted = slice(ids, 0, len(ids));
    sort_by(sorted, fn(id) => 0 - id);
    print("sorted " + str(len(sorted)));
    return sorted;
}

fn main() uses console {
    print(str(len(newest_first([2, 1]))));
}
```

```vo
# file: vo.spec
FR-001 A note is saved and gets a new id.
FR-002 Notes are listed newest first.
    pure
US1 A visitor keeps notes.
US1/AC1 Saving a note and listing notes shows it first.
```

```console
$ vo check main.vo
main.vo:3:4: error[E0514]: `newest_first` is outside the budget of FR-002 (`pure`): it also uses console.
   3 | fn newest_first(ids: list[int]) -> list[int] uses console {
     |    ^^^^^^^^^^^^
1 error, 0 warnings
```

A requirement such as "payments reach the payment provider and nothing else" becomes
`uses net("api.stripe.com")`, and a change that lets `charge` write a file is
[E0514](../errors/E0514.md) in `vo check`, `vo build` and `vo spec status`, with a note at the call
that brought the effect in. Widening the budget is a change to `vo.spec` that a reviewer sees. Tests
are not held to a budget, and a function's effect parameters are left out of the comparison.

## Changes

[vo impact](../tools/impact.md) lists the requirements a diff touches: each one named by a changed or
affected function or by a test to run again, and each one whose line in `vo.spec` the diff changes,
together with the functions and tests that name it.

The rules are in the reference's [Tests](../reference/tests.md) section; the command is described on
[vo spec](../tools/spec.md).
