# Feature Specification: Package versions that fit the toolchain

**Feature Branch**: `098-toolchain-aware-packages`

**Created**: 2026-12-10

**Status**: Draft

**Input**: "Now the packages always need an exact version of vo, then we always need packages for all
versions? How can we handle this better?"

Review (2026-12-10):
- **The premise doesn't hold, and the reasons why should be in the docs.** A package's
  `vo MAJOR.MINOR.PATCH` line (in the `vo.packages` of its directory) is a minimum: an older toolchain
  refuses the package (E0712), and every newer one uses it. Checked on 0.20.1 with vo-e2e 0.1.0
  (`vo 0.20.0`): `vo 0.19.0` or `vo 0.20.0` in the package works, and `vo 0.21.0` or `vo 1.0.0` gives
  E0712. A package needs a new release only when it wants something newer, or when a vo release
  breaks what it uses. Under `docs/stability.md`, patch releases never do, and before 1.0 only minor
  releases may.
- **First real gap: the choice ignores the toolchain.** Without `@VERSION`, `vo package ENTRY NAME URL`
  takes the repository's highest tag, and `--update` takes the highest compatible one (`pkg_newer`).
  A package's `vo` line is read only afterwards (`pkg_requirements`). If a package's newest release
  needs vo 0.21, someone on 0.20 gets E0712, even though an earlier release of the same package
  works for them. So users on older toolchains are served only if every package keeps releasing for
  them, which is the worry in the question. Cargo has the same problem and solved it with its
  MSRV-aware resolver (Rust 1.84): among compatible versions, prefer one whose declared minimum the
  toolchain meets. Go's `toolchain` directive does the opposite, fetching a newer toolchain, which
  vo has no means to do.
- **Second real gap: a breaking toolchain fails inside the package with no hint.** When a vo release
  removes or renames something a package uses, the user sees errors in
  `packages/NAME/...vo`, code they did not write, and nothing says why. The package's own `vo` line
  says which toolchain it was written for. A note on those errors, only when the package was written
  for a toolchain at least one possibly-breaking step older, tells the user where to look. A warning on
  every check would nag users who can't change the package, and W0707 already covers the program's
  own line.
- **What does not change:**
  - the selection rule (one version per package, the highest any manifest requires)
  - a version the user names with `@VERSION`, or one that a package's manifest requires: these are
    choices, and they stay as made. If one needs a newer toolchain, the error says so and names who
    required it.
- **Rejected:**
  - An upper bound (`vo <0.22`) in package manifests: it fails programs that would have worked, and
    nobody knows the bound when releasing.
  - Fetching or switching toolchains: vo is one static binary the user installed, and replacing it
    is the user's decision.
  - Stepping back a requiring package because one of its requirements needs a newer toolchain: a
    search over the whole graph, for a case the error explains. Left for when it happens.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Adding a package picks a release that works here (Priority: P1)

A developer on vo 0.20.1 adds a package whose newest release needs vo 0.21.0, while the release
before it needs 0.20.0.

**Independent Test**: a local git repository (the step-case fixtures already serve these) with tags
`v0.1.0` (`vo 0.20.0`) and `v0.2.0` (`vo 0.21.0`). `vo package main.vo p URL` on a 0.20.x toolchain
adds 0.1.0 and says why not 0.2.0. `vo check main.vo` passes.

**Acceptance Scenarios**:

1. **Given** that repository, **When** `vo package main.vo p URL` runs, **Then** it adds `p` at 0.1.0,
   and the report says
   `added p 0.1.0 packages/p sha256:... (0.2.0 needs vo 0.21.0)`, with the newest version passed over
   and the toolchain it needs. JSON: the `package` record gains `"passed_over":{"version":"0.2.0",
   "needs":"0.21.0"}`.
2. **Given** every release of the repository needs a newer toolchain, **Then** nothing is written, and
   E0712 says: ``No version of `p` works with vo 0.20.1: the oldest, 0.1.0, needs vo 0.21.0. Install a
   newer vo (`vo version` shows this one).``
3. **Given** a release with no `vo` line, **Then** it counts as fitting every toolchain, as now.
4. **Given** `URL@0.2.0`, a version the user named, **Then** nothing is written, and E0712 names the
   version, what it needs, and the newest that fits: ``p 0.2.0 needs vo 0.21.0 or newer, and this is vo
   0.20.1; 0.1.0 is the newest that works with it.``

### User Story 2 - Updating stays within the toolchain (Priority: P1)

**Acceptance Scenarios**:

1. **Given** a program with `p` at 0.1.0 and the repository's compatible releases 0.1.1 (`vo 0.20.0`)
   and 0.1.2 (`vo 0.21.0`), **When** `vo package --update main.vo` runs on 0.20.1, **Then** `p` goes to
   0.1.1, and the report says that 0.1.2 needs vo 0.21.0.
2. **Given** no compatible newer release fits, **Then** `p` stays, and the report says
   `unchanged p (0.1.2 needs vo 0.21.0)`, not `all packages are at their newest version`.
3. **Given** `vo package --outdated main.vo`, **Then** a version that needs a newer toolchain is listed
   with what it needs: `p 0.1.0: 0.1.1 available; 0.1.2 needs vo 0.21.0`. JSON: `"needs"` beside the
   versions it concerns.

### User Story 3 - A requirement that needs a newer toolchain (Priority: P2)

**Acceptance Scenarios**:

1. **Given** a package `a` (chosen as the newest that fits) whose manifest requires `b` 1.2.0, and
   `b` 1.2.0 needs vo 0.21.0, **When** `vo package` selects them on 0.20.1, **Then** nothing is
   written, and E0712 names the chain: ``b 1.2.0 (required by a 0.3.0) needs vo 0.21.0 or newer, and
   this is vo 0.20.1. A version of `a` that requires less may work: `vo package ENTRY a URL@VERSION`.``
   Selection does not step `a` back by itself (Review).

### User Story 4 - A note when a package breaks on a newer toolchain (Priority: P1)

A developer upgrades vo, and a package they use no longer checks.

**Acceptance Scenarios**:

1. **Given** a package whose manifest says `vo 0.20.0`, **When** a toolchain whose version is a
   possibly-breaking step newer (another minor before 1.0, another major after) reports an error in
   one of the package's files, **Then** the first such error per package carries a note:
   ``note: package `p` 0.1.0 was written for vo 0.20.0, and this is vo 0.21.0: see what the changelog
   says may stop or change a program, and look for a newer version with `vo package --outdated
   ENTRY`.`` In JSON it is a `notes` entry of that diagnostic, as other notes are.
2. **Given** the same package checking clean on the newer toolchain, **Then** nothing is reported:
   no warning, no note.
3. **Given** a newer patch version (0.20.0 to 0.20.9), or a package with no `vo` line, **Then** no
   note.
4. **Given** errors in the program's own files, **Then** no note: the program's own line has W0707.

### Edge Cases

- **Choosing a version costs requests.** To read a release's `vo` line, the release must be fetched.
  Versions are tried from the newest down, within the compatible range, and the first that fits is
  kept. In the common case, where the newest fits, nothing changes and the cost is unchanged. The plan
  decides whether a release's manifest can be read without fetching the whole release.
- A local directory package (no URL) has no versions to choose from: it is checked as now (E0712 at
  check).
- `--restore` and `--repair` fetch exactly the pinned versions: unchanged.
- A program whose own line pins a toolchain (`vo 0.20.0` in its manifest) is unaffected: the choice
  uses the running toolchain, which E0712 already keeps at or above the program's line.
- A `vo` line with a version this toolchain cannot read is E0703, as now.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: When `vo package` chooses a version itself (a URL without `@VERSION`, or `--update`), it
  takes the newest version in the allowed range whose own `vo` line the running toolchain meets.
  Versions without a `vo` line fit every toolchain.
- **FR-002**: The report of an add or update names the newest version passed over and what it needs,
  in text and as `passed_over` in JSON.
- **FR-003**: When no version fits, or a version the user named or a requirement fixed does not fit,
  `vo package` writes nothing and reports E0712 with the version, what it needs, the running toolchain,
  and, where one exists, the newest version that fits or the requirement chain.
- **FR-004**: `--outdated` shows what each newer version needs when the running toolchain does not
  meet it (`needs` in JSON).
- **FR-005**: An error in a package's file, when the package's `vo` line is a possibly-breaking step
  older than the running toolchain, gets one note per package and run, as User Story 4 says. Nothing
  is reported otherwise.
- **FR-006**: Documentation:
  - the reference's packages bullet: the `vo` line of a package is a minimum, and the choice respects
    it
  - the E0712 catalog entry: the new message forms
  - the site's modules-and-packages guide gets a short "Which vo a package needs" section, for
    authors: write the oldest toolchain the package works with, raise it only to use something newer,
    and test against that minimum and the latest release
- **FR-007**: Golden and step cases for every scenario, on local git fixtures, with no network.

## Success Criteria *(mandatory)*

- **SC-001**: A user on an older toolchain can add any package that has at least one release
  declaring that toolchain or older, without naming a version.
- **SC-002**: Adding or updating a package whose newest release fits makes no more requests than
  today (measured in the step cases' fixture server log).
- **SC-003**: Every error that stops `vo package` for a toolchain reason names a version that would
  work, or says that none does.
- **SC-004**: Existing golden and step cases are unchanged, except where a report gains the
  `passed_over` or `needs` information.

## Assumptions

- The `vo` line of a package's manifest stays a minimum with no upper bound (Review).
- "A possibly-breaking step" is the same rule W0707 uses: another major version, or before 1.0
  another minor version.
- The note of User Story 4 needs the package's version and `vo` line, which `pkg_requirements`
  already reads.
- Out of scope:
  - stepping back a requiring package to satisfy a requirement's toolchain (User Story 3 explains
    instead)
  - continuous testing of packages against new vo releases (that's for package repositories, such
    as a CI job in vo-e2e)
  - toolchain management
