# Results: vo run --profile (2027-01-01)

`src/profile.c`: a handler for the kernel's profiling timer, about 1,000 times per second of CPU time, that counts the functions on the value
stack in a table made before `main` runs.

| | Result | How it was checked |
|---|---|---|
| FR-001 | met | `tests/profile.py`: a normal end, `exit(3)`, a runtime error, a time limit |
| FR-002, FR-003, FR-004 | met | `tests/profile.py` |
| FR-005 | met | see "At any instruction" |
| FR-006 | met | `tests/profile.py` with the build without native code, with ARM64 native code and on RISC-V (both under qemu) |
| SC-001 | met | functions with 75% and 25% of the work: 75.1% and 24.9% |
| SC-002 | met for a program like it | the example on the site's `vo run` page; not tried with vo 0.47.0's `any`, which has no profiler |
| SC-003 | met | fastest of 9 to 11 runs, against the build before: without the option 0.999, 1.003 and 1.000; with it 0.999, 1.003 and 0.998 |

**At any instruction.** 1,000 samples per second seldom meet a half-made frame, so another process sent the signal without pause to running
programs, and their output and exit status were compared with a plain run: 21 programs (vodling for 2,000 ticks, recursion, the
native code and collector cases), with native code and without, 6.3 million signals, 0 differences. This is not in `make test`.

**An interrupted wait.** The signal can end a `ppoll` early. `sys_wait_fd` took that for "ready" and `net_wait_both` for the limit; both now wait for
what was left. The other waits already went on.

**Limits.** In a recursion deeper than 2,048 frames, the functions further out (but not `main`) miss samples in `total`. RISC-V runs the interpreter and passes under qemu.
