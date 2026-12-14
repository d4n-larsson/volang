# Quickstart: checking a faster interpreter

What to run to reproduce the figures and confirm nothing changed. Commands are from the repository
root.

## Starting figures

```sh
make && make baseline                        # build/vo and build-base/vo (BASE_REV, research R8)
python3 tests/speed.py --vm --baseline build-base/vo   # the eight programs: baseline vs new, ratios
make PROFILE=1 && python3 tests/vm_profile.py          # top opcodes and pairs per program
```

Expected before any engine change: ratios of about 1.00, within noise.

## After each technique (research R10)

```sh
make test
tests/run.sh --stress 1
python3 tests/diff_engines.py --oracle build-base/vo --count 2000
python3 tests/speed.py --vm --baseline build-base/vo
```

- Kept if it meets D3's bar against the previous kept state, and recorded in `results.md`.
- Otherwise reverted, and recorded under "Tried and dropped".

## At each kept commit

```sh
make instrumented                                                     # ASan/UBSan: the golden cases
make ARCH=aarch64 && make ARCH=riscv64                               # cross builds; suites under qemu
```

## At the end

```sh
python3 tests/speed.py --vm --baseline build-base/vo   # SC-001 (six VM-bound), SC-002 (fib), SC-003
make gate                                              # now includes the baseline speed step (D5)
```

The regression check under qemu (R9) compares each architecture's baseline with its new build, for "no
program slower".

User Story 2 (once, not committed): add a no-op to `NEXT`, rebuild, and confirm that the gate's speed
step exits 1.
