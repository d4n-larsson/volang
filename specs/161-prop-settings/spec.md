# Feature Specification: a test's own number of cases and time limit

**Created**: 2027-01-01

**Status**: Implemented (2027-01-01), see [results.md](results.md)

**Input**: point 4 of the notes of the agent that built vodling: "A property has 100 cases and 10 seconds, and neither can be set where it is
written." Growing a body takes 30 to 60 ms, so its two properties first ran out of time. The ways out were a smaller dish and work shared
between checks; `--timeout` helps only the one who types the command, and says nothing to the next one.

## Decisions

- **D1. Two annotations, `@cases(N)` and `@timeout(SEC)`**, on the line above, where `@spec` and `@allow` stand. Not arguments of `prop`: its
  parentheses hold the inputs. Not `vo.toml`: the number belongs to one test.
- **D2. `@timeout` also goes on a `test`.** The limit is the same one, and a slow example has the same need. `@cases` is for a `prop` only.
- **D3. `--timeout` on the command line goes before `@timeout`.** It is the choice of the one running the tests now, in either
  direction, and one rule is easier to know than the larger of two.
- **D4. Fewer cases still reach the large inputs.** The size of an input grows with the number of the case, 1 to 100. A property with 20
  cases would try the 20 smallest only, and pass for that reason. Below 100 cases the sizes are spread over 1 to 100.
- **D5. Limits: 1 to 10,000 cases, 1 to 3,600 seconds.** No `@timeout(0)`: a test without a limit is a choice for the command line, where
  somebody is there to stop it.

## Requirements

- **FR-001**: `@cases(N)` above a `prop` makes `vo test` run it on N inputs. At most ten times as many are tried when `assume`
  discards some, and the message says that number.
- **FR-002**: `@timeout(SEC)` above a `test` or `prop` is its time limit, for all cases of a property together, unless `--timeout` is given.
  R0009 says that the limit comes from the annotation. Without one, R0009 names both ways to give a test more.
- **FR-003**: the argument is one whole number, written as a literal, within D5; anything else is E0130. On another item it is E0117,
  twice on one item E0119 (its fix removes the second). A misspelled name is E0116, with the closest name that takes such an argument as its fix.
- **FR-004**: a property without annotations runs on the same inputs as before, for every seed.
- **FR-005**: `vo fmt` keeps them; `vo mutate`, `vo spec status` and the others that run tests follow them.
- **FR-006**: the reference, the site, `vo explain` and the changelog say this, and the reference stays within its budget.

## Success Criteria

- **SC-001**: a property with 10 cases finds a failure that only a large input shows.
- **SC-002**: vo's own tests pass, and no expected output of a property without annotations changes.
