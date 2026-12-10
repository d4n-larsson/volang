---

description: "Task list for vo-lang spec 095: vo fmt breaks groups that hold a block function literal"
---

# Tasks: `vo fmt` breaks groups that hold a block function literal

## Phase 1: User Story 1 - Formatting a record of handlers (Priority: P1) 🎯 MVP

- [X] T001 [US1] `tests/cases/fmt/block_lambda_items.vo` (packed input) and `.expected.vo`: the spec's
  reproduction; a list of two block literals; a call with a block literal before its last argument; one
  nested in a call that is not the last argument; a block literal as the last item of a call and of a
  record (unchanged); arrow literals before the last item (unchanged); `.code` 0.
- [X] T002 [US1] Run it; confirm it fails.
- [X] T003 [US1] `src/fmt.c`: `fm_spans(Node *e)` and `fm_wrapped` answering 1 for a group whose item
  before the last spans lines.
- [X] T004 [US1] T001 passes, and formatting its expected output again changes nothing; all
  `tests/cases/fmt`; `vo fmt --check` over `std/` and every example file that passed it before.

## Phase 2: Polish

- [X] T005 [P] Format `examples/secure-notes/src/store.vo`; its checks and tests pass.
- [X] T006 [P] `CHANGELOG.md`.
- [X] T007 `make quick AREA=fmt`, `tests/run.sh tests/cases`, `tests/build_examples.py`; results.md;
  status; commit.
