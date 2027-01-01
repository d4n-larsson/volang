# Feature Specification: the parts of vo reference that are needed

**Created**: 2027-01-01

**Status**: Implemented

**Input**: the user: "is it really necessary to hold the whole vo reference in the context? isn't it better to hold only relevant parts?" And the
trials of spec 158: none of five agents read the whole reference; the one that wrote a new program printed the first 400 lines, searched for
headings and cut out line ranges with `sed`. Three of the five tried `vo --help` or `vo --version`, which were T0001.

## What it is

```console
$ vo reference --list
...the introduction: the working loop, the two rules of the syntax, one program...
Sections, with their words. `vo reference NAME...` prints those you name; ...
  Lexical rules (334)
  Types (500)
  Declarations (945): Functions, Contracts, Records, Variants, Constants, Tests and imports
  ...
$ vo reference types "results and errors"
## Types
...
```

## Decisions

- **D1. `vo reference` alone prints everything, as before.** It is what people put in a context on purpose, and what scripts have.
- **D2. The introduction comes with the list.** It is 24 lines, and everybody who writes vo needs it. One call then gives the start and the map.
- **D3. A name is a heading, or a part of one**, in any case. When a heading is exactly the name, only that one is meant (`types`); otherwise every
  heading that contains it (`json`, `test`). Sections come in the document's order and once each, with their subsections. A name that
  fits nothing is T0001 with the sections, and nothing is printed.
- **D4. The MCP server gets a tool, `reference`**, with the same two arguments. The resource stays. The server's instructions say to list first.
- **D5. `vo --help`, `-h` and `help` print the commands; `vo COMMAND --help` that command's line; `vo --version` what `vo version` prints.** They are
  what everybody tries. The text is the command block of the reference, so there is no second copy. They end with status 0.
- **D6. No search in the text and no summaries.** `grep` does the first, and a summary would be a second document to keep true.

## Requirements

- **FR-001**: `vo reference --list` prints the introduction and the names of all sections and subsections, with the words of each section.
- **FR-002**: `vo reference NAME...` prints the sections meant by D3, byte for byte as they are in the document.
- **FR-003**: with `--json`, both are one `reference` record: `text` is what is printed (for `--list` the introduction), and `--list` adds `sections`, each
  with `name`, `words` and, for a subsection, `in`.
- **FR-004**: `--list` with a name is T0001. So is a name that fits nothing.
- **FR-005**: D4 and D5.
- **FR-006**: the skill of spec 158 uses it.

## Success Criteria

- **SC-001**: the list is under 600 words, and the document's 11,700 stay as they are.
- **SC-002**: an agent with the skill that writes the program of spec 158's first trial reads at most half of the reference, and its program does
  what it should.
