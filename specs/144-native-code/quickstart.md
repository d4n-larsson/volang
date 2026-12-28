# Quickstart: checking native code

From the repository root. The rules behind each check are in
[contracts/equivalence.md](contracts/equivalence.md).

## Behaviour

```sh
make && make NATIVE=0                                  # build/vo and build-interp/vo, the reference
make test
VO_BIN=$PWD/build-interp/vo tests/run.sh               # the interpreter alone still passes
python3 tests/diff_engines.py --oracle build-interp/vo --count 10000
make STRESS=1 && tests/run.sh --stress 1
python3 tests/gc_faults.py
make instrumented
```

Expected: everything passes, 0 disagreements, and no expected output changed.

## Safety

```sh
python3 tests/native.py         # the encoder's self-test, the memory maps, and memory refused
```

Expected: no mapping both writable and executable, and the `run` cases pass with executable memory refused.

## Speed

```sh
python3 tests/speed.py --vm --baseline build-interp/vo   # SC-001, SC-002
make PROFILE=1 NATIVE=1 && python3 tests/vm_profile.py --native   # how often native code hands over
```

Expected: a geometric mean of at least 1.9× over the VM-bound programs, `calls` at least 2.5×, and at most
one hand-over per 1,000 steps. Repeat a surprising figure in three separate rounds (research R1).

## A real program

```sh
bin/vo test examples/helpdesk/src/main.vo
```

Its start is timed against `build-interp/vo` (SC-004). Requests per second are measured on
`examples/notes-api`, on both.
