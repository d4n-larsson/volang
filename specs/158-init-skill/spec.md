# Feature Specification: vo init skill

**Created**: 2027-01-01

**Status**: Implemented

**Input**: the roadmap's entry 158. `vo.spec`, holes and `vo spec status` are of use to an agent that knows to work with them, and an agent that
starts in a project with nothing but `vo` does not.

## What it is

```console
$ vo init skill
wrote .claude/skills/vo-spec/SKILL.md
```

An agent skill: instructions that Claude Code loads when it is asked to build or change something in the project. They tell it to write the
requirements first, get them approved, fill the holes one requirement at a time, and read what is done from `vo spec status`.

## Decisions

- **D1. A template, not a new command.** `vo init` already writes embedded files, refuses to overwrite, rolls back and matches the
  toolchain. The name `skill` in `templates/list` and a directory are all that is added.
- **D2. Asked for by name.** `vo init` and `vo init web` do not write it: not everybody uses an agent, or this one.
- **D3. Works in an existing project**, because only its own files must be absent.
- **D4. One copy.** The file moves from `skills/` to `templates/skill/`.
- **D5. Tried before it is released.** A copy in somebody's project cannot be fixed from here. Agents that were not told about the skill build a
  new program and change an existing one with it; what goes wrong is corrected first.
- **D6. A second skill, `vo`, only if it is needed**: if an agent without any skill, given a small bug in a vo project, does not find
  `vo reference` and `vo check` by itself.

## Requirements

- **FR-001**: `vo init skill` writes `.claude/skills/vo-spec/SKILL.md` in the current directory, in an empty one and in one that holds a project, and
  changes nothing else.
- **FR-002**: when the file is there already it is T0016, and nothing is written.
- **FR-003**: `vo init --list` names it, and `--json` reports it as it does the other templates.
- **FR-004**: the code examples in the skill check with the vo that writes it, and every command and option it names is in the reference.

## Out of scope

Other agents' skill directories, and updating a copy that is already there.
