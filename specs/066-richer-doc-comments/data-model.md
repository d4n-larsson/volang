# Data Model: Richer doc comments without new syntax

Nothing is stored. These are the things the toolchain derives from a file's comments.

## Doc comment

The comment lines directly above an item, or above its annotations (unchanged: `doc_comments`). Each
line is one of:

| Line | Recognised by | Meaning |
|---|---|---|
| example line | `#` and five spaces, then text | one example |
| empty comment line | `#` and nothing else | ends a paragraph |
| description line | anything else | text of the current paragraph |

A blank line (no `#`) ends the doc comment, as today.

## Description

| Field | Value |
|---|---|
| `description` | the description lines; lines of one paragraph joined by a space, paragraphs separated by an empty line (`\n\n`). No leading, trailing or doubled separator. |
| `summary` | `description` up to its first separator; equal to `description` when there is none |

An item with no description line has neither.

## Example

| Field | Value |
|---|---|
| text | the line after `#` and five spaces, `EXPR is VALUE` |
| item | the function, record, variant, field or case it documents |
| place | 1, 2, ... among the item's examples, in the order written |
| location | the file, line and column of the text |

In documentation: `examples` is the list of texts in order; `example` is the first.

As a test (under `vo test`, for the program's own files only):

| Property | Value |
|---|---|
| node | `N_TEST` with `NF_EXAMPLE`, appended to its file's items |
| name | `ITEM#PLACE`, or `OWNER.MEMBER#PLACE` for a field or a case |
| identifier | `FILE::` and the name |
| body | `expect_eq(EXPR, VALUE);`, its nodes positioned in the comment line |
| `uses` | the documented function's clause; none for other items |
| kind in `--list` | `example` |

Validation: the text must parse as an expression, the word `is`, an expression, and nothing more
(otherwise E0605); the two expressions must check as the arguments of `expect_eq`.

States of a run are those of a test: pass, fail (the values differ), error (a runtime error), timeout.

## Doc record (added fields)

The record of `vo doc --json` and the `doc` object of `vo query type-at --json`
([contracts/cli.md](contracts/cli.md)):

| Field | Since | Value |
|---|---|---|
| `description` | spec 007 | now with paragraph separators when the comment has empty comment lines |
| `summary` | this spec | present whenever `description` is |
| `example` | spec 007 | the first example |
| `examples` | this spec | present whenever `example` is |
