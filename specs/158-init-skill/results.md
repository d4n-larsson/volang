# Results: vo init skill (2027-01-01)

No code in `vo` changed: a template is a directory and a line in `templates/list`.

| | Result | How it was checked |
|---|---|---|
| FR-001, FR-002 | met | `tests/cases/init/skill`, `tests/init_templates.py` |
| FR-003 | met | `tests/cases/init/list` |
| FR-004 | met | `tests/init_templates.py`: the examples check as one program; a wrong option and a wrong command in the skill were caught |

## The trials

Headless Claude Code (Sonnet 5.5) in a directory of its own, without the user's settings, with `vo` on the PATH. The requests did not mention
the skill, and said that nobody was there to answer. One run each, so this shows that it works and not how often.

| Trial | Skill used | Outcome |
|---|---|---|
| A new program (plants that need water) | by itself | 14 of 14 requirements proven, mutation tests, run by hand; 44 turns, $0.63 |
| A change (archiving in `examples/notes-api`) | by itself | 13 of 13 proven; 42 turns, $0.38 |
| The same change, with the skill corrected | by itself | 12 of 12 proven; 27 turns, $0.26 |
| A small bug, no skill there | - | right; 9 turns, $0.07 |
| A bug that needed new code, no skill there | - | right, with a test; 16 turns, $0.14 |

What the first two did wrong, and what the skill says now:

- It left "GET /notes lists the notes" when that was no longer true: read every line that was there before.
- One test named four requirements: a test for each.
- It formatted the entry file only: `vo fmt DIR`.
- It looked for parts of `vo reference` by line number: read the parts that are needed, and how to find them.
- Neither used holes. In a small change they are now optional; the new program did well without them too.

The corrected skill cured the first three. That run edited a file after formatting it, and had not tried its new column on an old database, so the
skill now says to format last and to run on old data. Those two lines have not been tried.

**No second skill (D6).** Both agents without a skill found the commands from vo's own error message and `vo doc`, and fixed the bug.

**Seen on the way**: three of the five agents tried `vo --help` or `vo --version`, which are T0001. The message lists the commands, and they went on from there.
