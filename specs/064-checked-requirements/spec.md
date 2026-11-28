# Feature Specification: Checked Requirements

**Feature Branch**: `064-checked-requirements`

**Created**: 2026-11-28

**Status**: Implemented (2026-11-28; not released)

**Input**: User description: "Checked requirements: planning as part of the vo toolchain. A `vo.spec`
file next to `vo.effects` and `vo.packages`, in a small strict format, holds each requirement and
acceptance criterion with a stable ID and one sentence; reviewers read its diff like `vo.effects`.
(1) Checked links: an `@spec` naming an ID that `vo.spec` does not define is a check error with a
closest-ID fix; `@spec` is also allowed on functions (not only `test`/`prop`), so `vo impact --diff`
reports which requirements a diff touches. (2) Holes name requirements: `todo("...")` can carry a
requirement ID. (3) `vo spec status` (with `--json`): each requirement is open (holes remain), unproven
(no test names it), failing, or proven; this replaces a hand-kept tasks list and cannot drift from the
code. (4) Effect budgets: a requirement may state the effects its code may use (for example
`net("api.stripe.com")`), checked against the effects of the functions annotated with it. Out of scope:
constitution, research, plan prose, checklists, any planning DSL beyond requirements; a program without
`vo.spec` behaves exactly as today. Open questions to settle in the spec: sidecar `vo.spec` file versus
declarations in `.vo` files (recommend the sidecar), and whether user stories get IDs or only
requirements and acceptance criteria do. Existing pieces to build on: `@spec` annotations (spec 012),
`vo test --spec`, `vo query specs`, `todo` typed holes, `vo.effects`, `vo impact`."

Background: an agent building a vo service plans in Markdown (a spec with `FR-001`, `US1/AC2`, a tasks
list with checkboxes) and then writes code. Spec 012 gave tests a way to name the requirements they
prove, and deliberately stopped there: "the toolchain MUST NOT read specification documents" (012,
FR-007). So today:

- `@spec("FR-099")` is accepted when no requirement FR-099 exists; a typo in an ID is silent.
- A requirement no test names is invisible to the toolchain; finding it takes another tool that reads
  the Markdown.
- The tasks list is kept by hand. A checked box says an agent believed the work was done.
- A requirement such as "payments talk only to the payment provider" is prose. The effects that would
  prove it are already in every function's type and in `vo.effects`, but nothing connects the two.

This spec gives the requirements themselves a checked home, and derives the state of the work from the
program. It replaces 012's FR-007 for programs that have a `vo.spec`; for programs without one, 012
stands as written.

A sketch of the file (the exact format is the plan's to fix; the content is this spec's):

```text
# vo requirements: one per line, `ID sentence`; `uses` on the next line is its effect budget
FR-001 A note is saved and gets a new id.
    uses file.read("data/"), file.write("data/")
FR-002 Notes are listed newest first.
    pure
US1 A visitor keeps notes.
US1/AC1 Saving a note and listing notes shows it first.
```

and of a program in the middle of the work:

```vo
@spec("FR-001")
fn save(text: str) -> result[int] uses file.read("data/"), file.write("data/") {
    return todo("FR-001", "append the note, return its id");
}

@spec("FR-002", "US1/AC1")
test "newest first" { ... }
```

for which the status reads: FR-001 open (one hole, in `save`), FR-002 proven, US1/AC1 proven, US1
proven (its one criterion is).

What this spec must keep:
- **Principle I:** one way to write each thing. Requirements are written in `vo.spec` and nowhere else;
  code names them with the existing `@spec`.
- **Principle II:** every new report has a JSON form with stable codes and fixes where one correction is
  unambiguous.
- **Principle V:** the reference stays within its budget; nothing is built that no requirement here
  needs. No planning language: no tasks, phases, priorities, owners or dependencies in the file.
- **Spec 012:** annotations change nothing about how a program checks or runs, except their own
  diagnostics.

## User Scenarios & Testing *(mandatory)*

The users are AI coding agents that plan and build a vo service, the people who review what the agent
was asked to build and whether it is built, and tooling (CI, planning skills) that reads machine output.

### User Story 1 - Requirements have a checked home (Priority: P1)

An agent starting a feature writes its requirements into `vo.spec`: an ID and one sentence each. From
then on `vo check` knows every ID. `@spec("FR-020")` where only FR-002 exists is an error that offers
FR-002. Removing a requirement that code still names is an error at each place that names it. A reviewer
reads the diff of `vo.spec` to see what was asked for, as they read the diff of `vo.effects` to see what
was granted.

**Why this priority**: everything else reads the file. Alone it already ends silent typos and dangling
references.

**Independent Test**: golden cases with a `vo.spec` and a program: every ID known (checks clean), an
unknown ID (error with the closest ID as a fix), each way the file can be malformed, and the same
program with no `vo.spec` (output identical to the previous release).

**Acceptance Scenarios**:

1. **Given** a `vo.spec` defining FR-001 and FR-002 and tests naming both, **When** checked, **Then**
   there is no diagnostic.
2. **Given** the same file and `@spec("FR-020")`, **When** checked, **Then** it is an error at that ID
   saying `vo.spec` defines no FR-020, with a fix replacing it by FR-002 when that is the one closest ID.
3. **Given** an ID with no close match, **When** checked, **Then** the error has no fix and its message
   says to add the requirement to `vo.spec` or correct the ID.
4. **Given** a `vo.spec` with a repeated ID, a line that is not `ID sentence`, an ID of the wrong shape,
   an empty sentence, or a budget that is not a valid effect list, **When** checked, **Then** each is an
   error at that line of `vo.spec`, all reported in one pass.
5. **Given** a program with no `vo.spec`, **When** checked, tested and queried, **Then** every output is
   byte-identical to the previous release: IDs are validated by shape only, as in spec 012.
6. **Given** a requirement in `vo.spec` that nothing names yet, **When** checked, **Then** there is no
   diagnostic: requirements are written before the code.

---

### User Story 2 - The state of the work comes from the program (Priority: P1)

An agent, or a person, asks where the feature stands and gets one line per requirement with one of four
states, worked out from the code and a test run:

- **open**: a hole naming it remains;
- **unproven**: no hole, and no test or property names it;
- **failing**: tests name it and at least one does not pass;
- **proven**: tests name it and all pass.

An agent resuming work reads the open and unproven lines as its task list. Nobody ticks a box, so no box
can be wrong.

**Why this priority**: it is the reason for the feature. A list derived from the program cannot drift
from it.

**Independent Test**: golden outputs of the status command, in text and JSON, on a program with one
requirement in each state; then the same program after a hole is filled, after a test is added and after
a test is fixed, each moving exactly one requirement to its next state.

**Acceptance Scenarios**:

1. **Given** `todo("FR-001", "append the note")` in a function, **When** status runs, **Then** FR-001 is
   open and its line shows where the hole is and its description, whatever tests name FR-001.
2. **Given** FR-003 with no hole and no test naming it, **When** status runs, **Then** FR-003 is
   unproven.
3. **Given** FR-004 named by two tests of which one fails, **When** status runs, **Then** FR-004 is
   failing and the failing test's identifier is shown, ready for `vo test --test`.
4. **Given** FR-002 named by tests that all pass, **When** status runs, **Then** FR-002 is proven.
5. **Given** `--json`, **When** status runs, **Then** each requirement is one record with its ID,
   sentence, state, holes (location, description, expected type), tests (identifier and result),
   annotated functions, budget and the effects used, followed by a summary counting each state.
6. **Given** every requirement proven, **When** status runs, **Then** it exits 0; otherwise it exits
   with the status a failing test run gives, so CI can require "everything asked for is proven".
7. **Given** US1 with criteria US1/AC1 and US1/AC2 defined, **When** status runs, **Then** US1's state
   is the least advanced of its criteria's states and of what names US1 directly; `vo spec status US1`
   shows US1 and its criteria only.
8. **Given** a hole with no ID (`todo("...")`), **When** status runs, **Then** the summary counts it as
   a hole that names no requirement; it changes no requirement's state.

---

### User Story 3 - A requirement can bound what its code may reach (Priority: P2)

A requirement says "payment calls reach only the payment provider" and carries the budget
`uses net("api.stripe.com")`. Every function annotated with that requirement must stay inside it. When an
agent's change makes `charge` also write a file, `vo check` fails at `charge`, naming the requirement,
its budget, the effect outside it and the call that brought it in. A requirement budgeted `pure` holds
its functions to no effects at all.

**Why this priority**: it is what only vo can do, since effects are in every function's type; but
stories 1 and 2 are useful without it.

**Independent Test**: golden cases: functions inside their requirement's budget (clean), one with an
effect the budget does not list, one with a wider scope than the budget's, a `pure` budget broken, and a
function annotated with two budgeted requirements.

**Acceptance Scenarios**:

1. **Given** FR-010 with budget `net("api.stripe.com")` and `@spec("FR-010") fn charge(...) uses
   net("api.stripe.com")`, **When** checked, **Then** there is no diagnostic.
2. **Given** the same requirement and `charge` gaining `file.write("log/")`, **When** checked, **Then**
   it is an error at `charge` naming FR-010, its budget, the effect outside it, and the calls that
   brought the effect in, as E0504 notes them.
3. **Given** `charge` declaring `net` without a scope, or `net("example.com")`, **When** checked,
   **Then** it is the same error: the scope is wider than, or outside, the budget's.
4. **Given** a requirement with no budget line, **When** checked, **Then** its functions may use any
   effects, as today.
5. **Given** a function annotated with two requirements that both have budgets, **When** checked,
   **Then** it must fit each of them.
6. **Given** a function with an effect parameter (`uses E, net("api.stripe.com")`), **When** checked
   against a budget, **Then** only its own effects are compared; what the caller passes in under `E` is
   the caller's.
7. **Given** a budget, **When** a test or property is annotated with that requirement, **Then** the
   budget does not apply to it: a test proves a requirement, it is not the requirement's code.

---

### User Story 4 - A change says which requirements it touches (Priority: P2)

A reviewer, or an agent before it commits, runs `vo impact --diff` and sees, beside the functions and
tests the diff affects, the requirements they are annotated with. "This diff touches FR-001 and
US1/AC1" tells the reviewer which sentences of `vo.spec` to hold the change against, and tells the agent
which requirements to prove again (`vo test --spec`).

**Why this priority**: it makes the annotations on functions pay; it needs story 1 only.

**Independent Test**: golden `vo impact` outputs for diffs that change an annotated function, a function
called by an annotated function, an annotated test, and `vo.spec` itself.

**Acceptance Scenarios**:

1. **Given** `@spec("FR-001")` on `fn save`, **When** checked, **Then** it is accepted (today E0117), and
   `vo query specs` lists `save` under FR-001 beside the tests that name it.
2. **Given** a diff that changes `save`, or a function `save` calls, **When** `vo impact --diff` runs,
   **Then** the report lists FR-001 among the requirements affected, in text and in JSON.
3. **Given** a diff that affects only unannotated functions and tests, **When** impact runs, **Then** it
   lists no requirements and the rest of its output is as today.
4. **Given** a diff that changes the sentence or the budget of FR-002 in `vo.spec`, **When** impact
   runs, **Then** FR-002 is listed, with the functions and tests that name it.
5. **Given** `@spec` on a `record`, `variant`, `const` or `import`, **When** checked, **Then** it is
   still an error saying where `@spec` belongs: on a `fn`, `test` or `prop`.

### Edge Cases

- **Where the file is**: `vo.spec` is found as `vo.effects` and `vo.packages` are (next to the entry
  file, or in an ancestor directory). One file per program.
- **Packages and the standard library**: a package's own `vo.spec` is not read when the package is
  imported; `@spec` and holes inside packages and the library are not matched against the program's
  file and do not appear in status.
- **Several files**: annotations and holes in every file the entry program loads count.
- **A hole naming an unknown ID** is the same error as an `@spec` naming one, with the same fix.
- **A hole's ID and its function's `@spec`** are independent: a hole may name a requirement its
  function is not annotated with.
- **A parent ID that is not defined** (`US1/AC1` defined, `US1` not): allowed; only defined IDs appear
  in status. `vo test --spec US1` keeps selecting by prefix as today.
- **A requirement named only by functions**, with no hole and no test: unproven.
- **A test that errors or times out** counts as not passing, as in `vo test`.
- **Status with an empty `vo.spec`** (comments only): no lines, exit 0. **Status with no `vo.spec`**: a
  toolchain error saying there is no `vo.spec`, and how to start one.
- **Status when the program does not check**: the check's diagnostics are reported and nothing runs, as
  with `vo test`.
- **Budget scopes use constants** as effect scopes in the program do; a budget naming an unknown effect
  or constant is an error at that line of `vo.spec`.
- **`vo edit rename`** of an annotated function changes nothing in `vo.spec`: the file names
  requirements, not functions.
- **Record and replay, tasks, workers, serve handlers**: unaffected. Nothing in this spec exists at run
  time except that a hole with an ID reports the ID in R0011.
- **Formatting**: `vo fmt` prints `@spec` above a `fn` as it does above a `test`. `vo.spec` is not
  rewritten by any command.
- **Hostile input**: reading `vo.spec` is as safe on a hostile source tree as reading `vo.effects`;
  oversized lines and files are refused with a diagnostic, never a crash or a hang.

## Requirements *(mandatory)*

### Functional Requirements

**The requirements file**

- **FR-001**: A program MAY have one `vo.spec`, located as `vo.effects` is. It MUST hold one requirement
  per entry: an ID (the shape spec 012 defines), one sentence on the same line, and optionally an effect
  budget. Comments and blank lines are allowed. The format MUST have exactly one way to write each
  entry.
- **FR-002**: A malformed `vo.spec` (repeated ID, bad ID, missing sentence, invalid budget, unknown
  content) MUST be a check error at the line and column in `vo.spec`, with a stable code; all such
  errors MUST be reported in one pass together with the program's own.
- **FR-003**: IDs MUST be opaque: the toolchain gives no meaning to `FR`, `SC` or `US`. The only
  structure is `/`: a defined ID is the parent of the defined IDs that extend it by `/` parts.
- **FR-004**: A program without `vo.spec` MUST check, run, test, query and report byte-identically to
  the previous release, except for what FR-006 and FR-008 newly accept.

**Checked links**

- **FR-005**: When `vo.spec` exists, an ID named by `@spec` or by a hole that it does not define MUST be
  a check error at that ID, with a fix to the closest defined ID whenever exactly one is closest.
- **FR-006**: `@spec` MUST be allowed on `fn` items as well as `test` and `prop`. On a function it
  records that the function is part of the requirement's code; it MUST NOT change how the function
  checks or runs, apart from FR-011.
- **FR-007**: `vo query specs` MUST list, per ID, the annotated functions and the holes beside the
  tests; with a `vo.spec` it MUST list every defined ID, including those nothing names, with its
  sentence. It stays static: it runs nothing.

**Holes**

- **FR-008**: A hole MUST be able to name one requirement ID beside its description, in exactly one
  written form. The ID MUST appear in W0601 and R0011, in text and JSON. A hole without an ID stays
  valid and unchanged.

**Status**

- **FR-009**: A status command MUST report every defined requirement with its sentence and exactly one
  state, decided in this order: open (a hole names it), failing (a test or property naming it does not
  pass), unproven (no test or property names it), proven. A parent's state MUST be the least advanced
  (in the order open, failing, unproven, proven) of its own and its children's. The command MUST accept
  an ID to show that ID and its children only.
- **FR-010**: The status command MUST run the tests that name requirements under the same rules as
  `vo test` (fixed clock and seed, timeout, effects), report in text and in JSON under the versioned
  schema (per requirement: ID, sentence, state, holes, tests with results, functions, budget, effects
  used; then a summary per state and the count of holes naming no requirement), and exit 0 only when
  every shown requirement is proven.

**Effect budgets**

- **FR-011**: A requirement MAY carry an effect budget: `pure`, or an effect list written as after
  `uses` in a program, scopes included. Every function annotated with the requirement MUST use only
  effects the budget covers, by the rule that decides whether a callee fits its caller's declaration.
  A function outside the budget MUST be a check error at the function naming the requirement, the
  budget, each effect outside it and the calls that introduce it. Effect parameters, tests and
  properties are exempt as stories 3.6 and 3.7 state.
- **FR-012**: A function annotated with several budgeted requirements MUST fit every one.

**Impact**

- **FR-013**: `vo impact --diff` MUST list the requirements named by the functions and tests it reports
  as affected, and the requirements whose entries in `vo.spec` the diff changes, in text and JSON. A
  diff touching no annotated item MUST give today's output.

**Documentation and limits**

- **FR-014**: The reference MUST document `vo.spec`, annotations on functions, holes with IDs, status
  and budgets in at most 350 added tokens and stay under 15,000. Every new code MUST have a catalog
  entry with a broken and a fixed example and a golden case that triggers it. Spec 012's statement that
  the toolchain reads no requirement documents MUST be corrected wherever the documentation repeats it.
- **FR-015**: Every new behavior MUST give byte-identical results on x86-64, ARM64 and RISC-V, and the
  toolchain MUST keep passing its full quality gate.
- **FR-016**: `vo check` on a program with a `vo.spec` of 1,000 requirements MUST stay within the
  project's existing speed limits for checking.

### Key Entities

- **Requirement**: an ID, one sentence and an optional effect budget, defined once in `vo.spec`.
  Acceptance criteria and user stories are requirements too; `/` in the ID makes one the child of
  another.
- **Link**: an `@spec` on a function (its code), on a test or property (its proof), or an ID in a hole
  (its unwritten part).
- **State**: open, failing, unproven or proven; derived, never written.
- **Effect budget**: the most a requirement's functions may use, in the notation of `uses`.
- **Status report**: every requirement with its state and the links that decide it.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: On a program with at least 10 requirements, of which 2 have a hole, 2 no test and 1 a
  failing test, one status run names exactly those five with the right states, and 0 others.
- **SC-002**: 100% of the mistake cases (unknown ID in an annotation and in a hole, each malformed line
  of `vo.spec`, each kind of budget breach) are reported in one check, each with a fix where exactly one
  correction is unambiguous.
- **SC-003**: An agent given only the reference and a list of ten requirements in prose writes a valid
  `vo.spec`, annotates its code and tests, and reaches "all proven" without a hand-kept task list
  (isolated runs, at least 3; all 3 succeed).
- **SC-004**: In the voledger experiment, one feature is built with `vo.spec` and the status command in
  place of a tasks file, and the agent's problem report lists no case where the status disagreed with
  the code.
- **SC-005**: One example service in `examples/` carries a `vo.spec` with at least one budgeted
  requirement; a change that makes a budgeted function reach outside its budget fails the check with the
  requirement named.
- **SC-006**: Every program in the test suite and `examples/` that has no `vo.spec` gives byte-identical
  output: 0 changed golden cases other than those this spec lists (annotation placement, the module and
  command listings).
- **SC-007**: The reference grows by at most 350 tokens and the full gate passes on all three
  platforms.

## Assumptions

- **A sidecar file, not declarations in `.vo` files** (the first open question). Reasons: a reviewer
  reads one diff for "what was asked", as `vo.effects` is one diff for "what was granted"; requirements
  exist before any code does; the language gains no new item kind, and a sentence of prose is not
  program text. The file is hand-written (by the agent), unlike `vo.effects`; no command rewrites it.
- **Every ID is a requirement** (the second open question). User stories, requirements and acceptance
  criteria are all entries of one kind; a story gets an ID if the author gives it one, and its state
  rolls up from its criteria. The toolchain does not know the three words. This keeps the format to one
  rule and matches spec 012's opaque IDs.
- **Requirements nothing names are not check errors.** They are the unproven lines of the status
  report. Making them errors would forbid writing the requirements first.
- **`vo check` never runs tests**; states that need a run (failing, proven) come only from the status
  command. `vo query specs` stays the static view, as spec 012 decided for queries. `vo test` keeps its
  per-ID summary as it is.
- **One ID per hole.** A hole that serves two requirements is two holes, or names their parent.
- **Budgets bind annotated functions only**, and through them everything they call, because a function's
  effects already include its callees'. An unannotated function is not bound by any budget; a
  requirement whose budget no function is annotated with is reported in status with no effects used.
- **No ordering, priorities, phases, dependencies or owners** in `vo.spec`. The order of work is the
  agent's; the file says what must be true at the end. If voledger shows a need, that is a later spec.
- **Prose planning stays outside the toolchain.** Constitution, research, plan and checklists remain
  documents, written with whatever skills the project uses. Generating `vo.spec` from a Markdown spec is
  a job for such a skill, not for `vo`.
- **Spec 012's FR-007 is superseded** for programs with a `vo.spec`, deliberately: 012 left matching IDs
  against a spec "to other tools", and the hand-kept tasks lists since are the cost of that.
- **The written forms** (the layout of `vo.spec`, how a hole carries its ID, the name and arguments of
  the status command, the new codes) are fixed in the plan and its contracts; the sketches in the
  Background show intent only.
- **The previous release is the oracle** for "behaves exactly as today".
