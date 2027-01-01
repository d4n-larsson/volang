# Feature Specification: one mistake in a generic call is one error

**Created**: 2027-01-01

**Status**: Implemented (2027-01-01), see [results.md](results.md)

**Input**: point 14 of the notes of the agent that built vofka with vo 0.49.0. `start_worker(fn(link) { ... })` with nothing that fixes the
message types is E0343. With it came "does not declare E" (E0501) for the function and for every test that called it, a dozen in all.

After E0343 everything still open became the error type, the effect parameter `E` too. An error has no effects to put in its place, so
`start_worker`'s own `E` stood as an effect of the caller, and its callers needed it as well.

## Decisions

- **D1. An effect parameter never becomes an error.** It gets the effects of the function that was passed, or none.
- **D2. An argument that is wrong itself is the one error.** A type parameter that it would have given is not missed again (E0343, E0310).
- **D3. After a wrong call the effects of the function are not known**, as after an undefined name. No effect is reported as never needed (W0501).
- **D4. Not silent about every type with an error in it.** A function that only returns `err(...)` has an open type and no mistake. Only the parameter
  of an anonymous function is always an error that was reported.

## Requirements

- **FR-001**: an anonymous function whose parameter types cannot be told gives E0343 and no error because of it, in the function or its callers.
- **FR-002**: a wrong argument of a generic call gives its own error, and none for the type or effect parameters that depend on it.
- **FR-003**: a program without errors checks as before.
