---

description: "Task list for vo-lang spec 092: A worker that follows changing settings (guide)"
---

# Tasks: A worker that follows changing settings (guide)

## Phase 1: User Story 1 - Following new values in a busy worker (Priority: P1) 🎯 MVP

- [X] T001 [US1] Write the section and its example in `site/docs/guide/workers.md` (before "Input and
  workers together"): `Msg { settings(str); done; }`, `take_news` draining with `Wait.at_most(0)` until
  `timed_out`, a worker that reports the last token after `done`, output `last token: t3`.
- [X] T002 [US1] Add the three notes (delay bound, `timed_out`, restart instead) under the example.
- [X] T003 [US1] `python3 tests/site_examples.py site/docs/guide/workers.md`, five runs, all pass.

## Phase 2: Polish

- [X] T004 Record the finding done in `docs/reports/feedback-veamo-2026-12-09.md` (row 11, and veamo's
  one-message `take_news` noted); write `specs/092-worker-settings-guide/results.md`; spec.md
  Implemented; commit.
