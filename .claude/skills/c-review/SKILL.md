---
name: c-review
description: Reviews vo's own C code (src/*.c, src/*.h) for memory safety under the collector, undefined behavior, security, performance and formatting. Use when reviewing, auditing or bug-sweeping C in this repository, when checking a C diff before a commit, or when writing C that allocates, opens files, parses outside input, handles connections or runs on a hot path.
---

# Reviewing vo's C

The toolchain is freestanding GNU C11 on x86-64, ARM64 and RISC-V: no libc, its own collector, raw system
calls. Most general C advice (`malloc`/`free`, `strncpy`, `FILE *`, pthreads) has nothing to apply to here.
The checks below are ordered by how often they have found real bugs in this code. The evidence is in the
"Root causes" sections of `docs/reports/bug-sweep-*.md` and `docs/reports/security-review-1.md`. What vo
promises, and the limits it accepts, are in `docs/security.md`.

Do not review `third_party/`. Its rules are in the constitution.

## How to review

1. Read each changed function whole, with its callers and what it calls. Most past bugs were in how two
   functions fit together, not in one line.
2. Go through the sections below that fit the change.
3. For each suspicion, find the input or the order of events that makes it fail, and run it if you can. Say
   "by reading only" when you could not. Drop what you cannot give a failing scenario.
4. When one is real, look for the same mistake in sibling functions. Earlier fixes have been incomplete.
5. Report `file:line`, the failing scenario, the fix, and the golden case that would catch it.

Do not report what the tools already report: `-Wall -Wextra -Wshadow -Wvla -Wimplicit-fallthrough` and the
rest of `CWARN` are errors, and run on every edit. `gcc -fanalyzer` has given only false reports here.

## 1. Rooting (the most common serious bug)

The collector sees the value stack, globals and `GC_ROOT` entries. It does **not** see C locals, registers or
the permanent arena. Any call that can allocate can collect. Objects do not move, so the danger is a freed
object, not a stale address.

- A local that holds a heap pointer and is read after an allocating call needs `GC_ROOT(&local)` before that
  call. This includes builders (`SB *`), parameters, and a result held while a log or recording is written.
- Two allocating calls in one argument list are a bug: `msg(t, int_to_str(a), int_to_str(b), 0)` loses the
  first text while the second is made. `msg` roots its arguments only once it has them.
- Assume a function allocates until you have read it. `ty_name`, `sb_*`, `make_result`, `str_*`,
  `rt_resolve` and `call_value` do. For a number in a builder, `int_to_dec(sb, n)` makes no string.
- The local is rooted by address: set it to 0 or a valid pointer before `GC_ROOT`, and never let its scope
  end first.
- `GC_UNROOT(n)` matches the number of roots on **every** path out, early returns included. A jump by
  `rt_raise` restores the count itself.
- Nothing in the permanent arena (`perm_alloc`, `perm_begin`) may be the only pointer to a heap object.
- The checker runs with the collector off, so unrooted code there is fine. Unless it is also called at run
  time: `ty_name` is, and so is what renders trace lines and error reports.

Check: a golden case that reaches the line, then `make STRESS=1` and `tests/run.sh --stress 1 <case dir>`.
Interval 64 misses most of these.

## 2. State across calls and jumps

- **After a vo callback** (`call_value`), a list may have shrunk, a map may have been rebuilt, and any global may
  have changed. Read the length again, take a snapshot, or refuse the change, as `hof_sort_by` does.
- **`rt_raise`, `rt_timeout` and a failed `expect` jump out.** Descriptors, locks, transactions and flags held
  at that point leak unless they are released first or swept by a mark (`tcp_mark`, `sql_tx_mark`,
  `proc_mark` in `rt_serve_call_n`). A new kind of resource needs its own mark there.
- **A local changed after `jmp_save`** and read after the jump must be `volatile`.
- **A cache, flag or static**: what makes it wrong, and who clears it then? Think of the next test, the next
  request, a nested call, a schema change, a moved directory, a forked worker.

## 3. Outside input

Outside input is: source files, manifests, recordings, HTTP, WebSocket and DNS bytes, database contents,
paths, and arguments. A recording is not trusted because vo wrote it.

- **Sizes**: could `n * size + header` wrap, or a negative `long` reach an allocator or `mem_copy`? Compare as
  `n > limit - used`, never `used + n > limit`. Use `__builtin_*_overflow` where the value comes from outside.
- **Narrowing** a `long` to `int` or `uint32_t` (lengths, offsets, timeouts): is it bounded before the cast?
- **Fixed-size tables and buffers**: the bound is checked before the write. Indexes from a file are checked
  against both ends.
- **Recursion** over input or types has a depth limit.
- **Node unions** (`a.n`, `b.v`, `pay.p`): test `kind` or `tag` before reading a member.
- **Text**: `Str` has a length and may hold a NUL or invalid UTF-8. A NUL cuts the name the kernel sees, so refuse it in
  paths, hosts and headers. Refuse CR and LF in headers.
- **`char` is signed on x86-64 and unsigned on ARM64 and RISC-V.** Cast to `unsigned char` before comparing,
  widening or indexing a table.

## 4. Files, descriptors and secrets

- A path that was checked and is then opened by its text can be swapped in between. Use `rt_open_file` or
  `rt_open_parent`, or open once and judge the descriptor. Never `sys_open` a path a program supplied.
- The checked form is the form used: normalise (`..`, `//`, `%61`, case, trailing `/`) once, then check and use
  that value.
- `O_CLOEXEC` on every descriptor. `O_NOFOLLOW` below a scope. `O_EXCL` and `tmp_suffix()` for temporary files.
- Every system call's result is looked at. Reads and writes can be partial: `read_full`, and `write_checked`
  when success is reported. `write_all` discards the error.
- Secrets are wiped with `crypto_wipe`, compared in constant time, and redacted on **every** path that logs or
  records them.
- An unknown state or a failed lookup refuses. It never allows.
- Memory is never writable and executable at once.

## 5. Servers

- One limit covers all siblings: requests, responses, queues, and messages still arriving. Count headers and
  empty items too, or many small ones pass.
- Every wait has one deadline for the whole operation. A deadline that restarts at each byte or ping never ends.
- Consider clients that do not read, send half a message, or reset, and a worker killed while it holds a lock.
- A stop must neither wait for a slow client nor cut off an answer that is being sent.
- Data shared between processes goes through `__atomic_*`, and a dead lock holder must not block the rest.

## 6. Undefined behavior

The constitution forbids relying on it, and the flags do not hide it: there is no `-fwrapv`.

- Signed overflow, `LONG_MIN / -1`, `-LONG_MIN`, shifts by a negative count or by the width or more. Language
  arithmetic goes through `vo_int_op`, `vo_div` and `vo_rem`.
- A test for overflow written after the overflow (`a + b < a` on signed values) may be removed by the compiler.
- Unaligned access goes through `LD8` and `ST8` or `mem_copy`. x86-64 forgives what RISC-V may not.
- Two calls with side effects in one argument list run in an unspecified order, so output could differ by
  platform.
- Floating point: nothing that depends on contraction or on more precision than double.

Aliasing is not a finding (`-fno-strict-aliasing`).

## 7. Performance

- Look for complexity first. Quadratic code on outside input is a security bug as well: a scan repeated from the
  start per item, `slice` in a loop, a linear lookup in a loop, a string built by joining.
- Long loops call `POLL(n)`, so `--timeout` works.
- On hot paths: no allocation per element, no `strlen`-like scan before a comparison, no general comparison
  where the key type is known.
- Do not suggest `inline`, `restrict`, `__builtin_expect` or unrolling without a measurement. Measure against
  the commit before with alternated runs. If the object code is the same, a difference is layout, not the change.
- Leave the VM's repeated fast paths alone. They are deliberate and measured.

## 8. Form

There is no formatter; match the file. These are nits: report them last, briefly, and never instead of a bug.

- Four spaces, no tabs. A function's brace on its own line, others on the same line. `Type *name`. `case` level
  with `switch`. Aim for at most 120 columns.
- `static` unless used elsewhere. What is shared is declared once in `vo.h`, with `NORETURN` when it never returns.
- `goto` only forward, to one cleanup label (`done`, `finish`, `fail`).
- A macro only when a `static inline` function cannot do it. Several statements go in `do { } while (0)`.
- A comment says why, or what must hold ("rooted: both are read after allocations"), not what the line does.
- Layouts that other code depends on have `CHECK_OFFSET` and `CHECK_SIZE`.
- An existing helper is used rather than a second copy: search `vo.h` first.
- A deliberate limit has a `ponytail:` comment naming it.

## Which checks to run

| Change | Run |
|---|---|
| any C | `make lint` (three architectures), `make quick` |
| allocates or roots | `make STRESS=1`, then `tests/run.sh --stress 1 <case dir>` |
| buffers, casts, arithmetic | `make INSTRUMENTED=1`, then `VO_BIN=$PWD/build-instrumented/vo tests/run.sh <case dir>` |
| paths, scopes, packages | `make security-check` |
| the VM or a runtime primitive | `make speed` |

Run one suite at a time. `make test` completes a change. `make gate` only when the user asks.

## Where the general rules come from

SEI CERT C, for looking up examples: INT30 to INT34 (wrap, conversion, overflow, division, shifts), ARR30 (bounds),
STR34 (`char` sign), EXP30 (evaluation order), EXP33 and EXP34 (uninitialized, null), MEM30 and MEM35 (use after
free, size), FIO45 and POS35 (file races), POS54 (unchecked results).
<https://cmu-sei.github.io/secure-coding-standards/sei-cert-c-coding-standard/rules>
