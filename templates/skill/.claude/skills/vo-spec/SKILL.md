---
name: vo-spec
description: Builds a feature or a new program in vo from requirements the toolchain checks. Use when asked to plan, specify or build something in vo that needs more than one or two functions, to change what an existing vo program must do, or to continue work in a program that has a `vo.spec`. Not for a bug fix, rename or refactoring that leaves the requirements as they are.
---

# Building from requirements in vo

What the program must do is written in `vo.spec`. How far the work has come is computed from the code and
its tests by `vo spec status`. Keep no task list, checklist or progress file beside them.

`ENTRY` below is the program's entry file, such as `src/main.vo`. If you do not know vo, run
`vo reference --list` before step 3: it says how to begin and names the sections of the reference. For a start,
`vo reference types statements "results and errors"` is enough. Read another section when you come to what it is about,
such as `vo reference builtins` or `vo reference "property tests"`: `vo check` names most mistakes, with the fix. `vo doc`
lists the modules of the standard library and `vo doc std.text` documents one.

## 1. Find out what is wanted

Read the request, `vo.spec` if there is one, and the code it concerns. Run `vo spec status ENTRY` in an
existing program: requirements that are not `proven` may be unfinished work, or what you were asked for.

Ask the user only when two reasonable answers give programs that behave differently and the request does
not settle it. Ask everything at once, at most five questions, each with the answer you recommend. Decide
the rest yourself and say what you decided in step 2.

## 2. Write the requirements

Add them to `vo.spec`, beside `ENTRY` or in a directory above it. One line each: an ID, a space and a
sentence. An indented line under it bounds what its functions may reach.

```text
# What the notes program must do.
save A note is stripped of outer spaces, saved at the end of data/notes.txt and answered with its number, from 1.
    uses file.read("data/"), file.write("data/")
save/empty A note that is empty after stripping is refused with `err("a note needs a text")`, and nothing is written.
    pure
```

- **Write behaviour that a test can decide.** Give the exact message, limit, order, status or format.
  "Handles bad input well" is not a requirement. "A text over 200 characters is refused with 400" is.
- **Include what goes wrong**: empty, missing, too large, unknown, repeated, already done.
- **Put parts under their whole** with `/`: `save/empty` belongs to `save`, which is never ahead of it.
- **Name a requirement after its area and what it is about**: `accounts/passwords`, not `FR-012`. Keep IDs
  that come from outside, such as a customer's list, and the style a file already has. An ID in use is never
  given another meaning.
- **If the work comes from an issue, put its number in a comment above the requirement**: `# PROJ-123`. Add to
  the comment when a later issue changes the requirement.
- **Add a budget where reach matters**: `pure` for rules and calculations, `uses ...` for what may touch
  files, the network, a database or money. Leave it out when it would say nothing.
- **Leave out how it is built.** Modules, types and function names belong in the code.

When the behaviour changes, change the sentence. Read every line that was there before: a new feature often makes
an old one untrue ("GET /notes lists the notes", once some are archived). When behaviour goes away, delete the line,
and its code and tests.

**Then show the user the new and changed lines, with what you decided yourself, and wait for their answer
before you write code.** If they asked you to go ahead without stopping, or nobody is there to answer, list
your decisions and continue.

A decision whose reason the next reader would need (why this storage, why not the obvious way) goes in the
project's design document or README, in a few lines. Most features need none.

## 3. Write the shape, with holes

Write the types and the signatures, effects included. Give each unwritten body a hole that names its
requirement:

```vo
@spec("save/empty")
fn clean(text: str) -> result[str] {
    return todo("save/empty", "strip it, refuse an empty text");
}

@spec("save")
fn save(text: str) -> result[int] uses file.read("data/"), file.write("data/") {
    return todo("save", "clean the text, append it, count the lines");
}
```

Run `vo check ENTRY`. It checks types, effects, IDs and budgets while the bodies are missing, so this is
the cheap moment to change the design. Keep rules in `pure` functions, and effects in a thin layer that
calls them: pure functions are tested without files or a network.

In a small change that leaves the design as it is, skip the holes and write the bodies in step 4.

If a budget is exceeded (E0514), the design is wrong or the requirement is. Fix the code if it is the
design. Widening a budget changes what the user agreed to, so ask first.

## 4. Fill the holes

`vo spec status ENTRY` is the list of what is left. Take one requirement at a time:

1. Read its sentence in `vo.spec`; the name alone does not say enough. Write its test, with `@spec("ID")`
   above it. Test the sentence, its exact values included, and not what the code happens to do. Give each
   requirement a test of its own: when one test names four, its failure does not say which of them is broken.
2. Fill its holes.
3. Run `vo check ENTRY` and `vo test --spec ID ENTRY`.

```vo
@spec("save/empty")
test "an empty note is refused" {
    expect_eq(clean("  "), err("a note needs a text"));
}
```

Use `prop` for a rule that holds for all inputs, such as a round trip or a sum that is kept. For an error
code you do not know, run `vo explain CODE` before you change anything.

If a requirement turns out to be wrong or impossible, stop and say so. Never weaken a sentence, widen a
budget or move an `@spec` to get a better state.

## 5. Check that it is done

1. `vo spec status ENTRY` exits 0: every requirement is `proven`, and the last line has no holes that name
   no requirement.
2. `vo test ENTRY` passes, including tests that name no requirement.
3. Read each new requirement beside its tests. `proven` means that the tests naming it pass, not that they
   test the whole sentence. This is the check the toolchain cannot do for you.
4. `vo test --mutate ENTRY` in a new program, or with `--diff FILE` for the changed functions. Each
   `SURVIVED` is a change no test noticed: add the missing check, or know why it does not matter.
5. Run the program once as its user would. Start a server too, and send it a request. If what it stores has
   changed, run it on data that the program wrote before the change.
6. Last, after every other edit: `vo fmt DIR`, with the directory that holds the program (with `ENTRY` it formats that
   one file), and `vo effects --update ENTRY` if the effects changed.

In a git repository, `git diff | vo impact ENTRY --diff -` lists the requirements the change touches. One
that you did not mean to touch deserves a look.

Tell the user which requirements are proven, which are not and why, what effects the program gained, and
what you decided without them.
