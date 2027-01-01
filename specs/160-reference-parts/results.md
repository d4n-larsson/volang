# Results: the parts of vo reference that are needed (2027-01-01)

| | Result | How it was checked |
|---|---|---|
| FR-001 to FR-004 | met | `tests/reference_parts.py`, which reads the sections from `docs/reference.md` by itself |
| FR-005 | met | `tests/reference_parts.py`; `tests/mcp.py` |
| FR-006 | met | `tests/init_templates.py` |
| SC-001 | met | the list has about 260 words; the document has 11,689 (11,691 before) |
| SC-002 | just met, in one run | below |

The same request as in spec 158's first trial, a new program for plants that need water, each time in an empty directory with the skill of the
day. Words that came from `vo reference`, of 11,691:

| | Words | Turns | Cost | Requirements proven |
|---|---|---|---|---|
| Before: `head`, `grep` and `sed` on the whole document | 7,575 (65%) | 44 | $0.63 | 14 of 14 |
| Sections, the list without sizes | 7,364 (63%) | 57 | $0.83 | 12 of 12 |
| Sections, the list with sizes, and "for a start, these three are enough" | 5,842 (50%) | 29 | $0.49 | 10 of 10 |

Being able to ask for sections changed nothing by itself: the agent asked for ten at once. What helped was to say what is enough and what each
costs. One run each, and turns and cost vary between runs, so only the words say much.

The gain is for new programs. In the three other kinds of job in those trials (a change, two bug fixes) the agents never opened the reference: the
program's own code, `vo doc` and the diagnostics were enough.
