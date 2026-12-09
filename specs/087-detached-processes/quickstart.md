# Quickstart: validating spec 087

Prerequisite: `make`. Uses fake programs only (never a real browser).

```sh
tests/run.sh tests/cases/process/detached_test      # vo test: nothing starts, started() lists it
python3 tests/detached.py --quick                   # survive, no zombies, env, replay, tests
make quick AREA=process
python3 tests/ref_examples.py
```

`tests/detached.py` groups (see tasks.md): `survive` (a helper that sleeps 0.5 s then writes a file
outlives the call, a normal end, a runtime error, `--timeout` and SIGKILL of vo, 10 runs each),
`leaks` (1,000 starts: no zombie child, descriptor count unchanged), `env` (`inherited` passes exactly
the named, set variables), `errors` (not found, not granted), `replay` (replay starts nothing),
`opener` (veamo's opener with a fake `xdg-open` and `process("xdg-open")` only).

End to end (veamo's shape), in a scratch directory with a fake `xdg-open` on `PATH` that writes its
argument to a file:

```vo
import std.process;

effects Opening = env("DISPLAY", "WAYLAND_DISPLAY", "DBUS_SESSION_BUS_ADDRESS"), process("xdg-open");

fn open(url: str) -> result[void] uses Opening {
    return process.start_detached("xdg-open", [url], process.inherited(["DISPLAY", "WAYLAND_DISPLAY", "DBUS_SESSION_BUS_ADDRESS"]));
}
```
