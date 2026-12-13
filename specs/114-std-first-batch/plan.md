# Implementation Plan: First batch of shared std functions from the apps sweep

**Branch**: `114-std-first-batch` | **Date**: 2026-12-13 | **Spec**: [spec.md](spec.md)

## Summary

The batch adds:
- one module, `std.path` (pure path functions), and HTML escaping in std.text;
- functions in std.text, std.http, std.web, std.fs, std.workers, std.collections, std.lists and
  std.time.

Nearly all of it is vo. Native work is limited to:
- one cell-splitting builtin and a letter table, next to the display-width code;
- two file operations: an atomic write (`__fsb` ops 4 and 5) and a real path (an `io_fs`
  operation). They come with two new recording event kinds.

Three documented behaviours change: `align_*` count columns, `Url` gains `user`, and `set_mode`
accepts directories. The two new reference rows are paid for by cutting item names from the longest
rows.

Decisions are in [research.md](research.md) (R1–R16), and the surface is in
[contracts/functions.md](contracts/functions.md).

## Technical Context

**Language/Version**: vo (std modules), plus C11 for two text builtins, one table, and three `std.fs`
operations (two atomic writes and the real path)

**Primary Dependencies**: none at run time. Development-time inputs are pinned and hashed:
- Unicode 16 `UnicodeData.txt`, through the existing `tools/unicode_width.py`;
- the W3C HTML 4.01 entity sets, through a new `tools/html_entities.py`.

**Storage**: N/A

**Testing**:
- 6 golden cases in `tests/cases/library/` (two of them `vo test` cases with `prop`), small R0012
  cases, and fs step cases in `tests/cases/fs_steps/`;
- doc examples;
- `tests/std_batch.py` (cross-checks and round trips);
- `make quick` per area, and `make test` per story change.

**Target Platform**: Linux x86-64, ARM64, RISC-V 64

**Project Type**: compiler/toolchain and standard library

**Performance Goals**:
- linear text functions, except `distance` (O(n·m));
- O(n log n) intervals and `top_k_by`;
- business days O(days).

None is on a hot path of the toolchain.

**Constraints**:
- the reference is at 15,200 of 15,200 tokens: net zero words (R2);
- the recording schema stays at 1, with additive event kinds only;
- every new path argument is checked against scopes, statically and at run time.

**Scale/Scope**:
- about 1,400 lines of vo;
- about 250 lines of C, plus the generated tables;
- 2 generator changes, 1 test script, 7 golden cases, 18 `Url` literals updated.

## Constitution Check

| Principle | Check | Status |
|---|---|---|
| I. Agent-first | One function per need, named for what it does. No overloading: `header_in` over `list[Header]` serves every request and response type (R9). `retry` has one form, with jitter always on (R12). Misuse is R0012 from a `requires` (as std.decimal and std.time do), so a wrong call surfaces at the caller's line, with no std frames in the trace. | Pass |
| II. Machine-readable feedback | No new codes. Errors follow std's existing texts. The two event kinds are additive within schema 1 and documented in the record and replay contract. | Pass |
| III. Determinism | All pure except the fs operations (recorded and replayed) and `retry`'s jitter, which comes from `random` and is fixed by `vo test` and `--seed`. The tables are integer-only, so they are identical on every platform. | Pass |
| IV. Test-first | Each story's golden case lands first and fails with E0201. Every error path gets a case. | Pass |
| V. Minimal surface | Reference net zero (R2). Four requested items were dropped as already covered (spec Review). One implementation each: std's private form, bearer and header code switches to the exported functions. **YAGNI for story 7:** no vo program uses intervals, durations, period bounds or business days yet. They ship on the user's decision of 2026-12-13, which weighed the generic candidates list above these 8 programs (feedback finding 18). They are pure, need no runtime, cost two reference words, and can change at little cost. Shortcuts carry `ponytail:` comments: no directory fsync in `write_atomic`, and day-by-day business days. | Pass, justified |
| VI. Backend services | See the table below. | Pass |
| Third-party data | Not vendored: generator scripts fetch pinned, SHA-256-checked files (Unicode 16, W3C HTML 4.01 entity sets) and write tables that name their source, as spec 088 did. | Pass |
| Compatibility | Three changes, each a CHANGELOG line with the fix: `align_*` by columns (ASCII unchanged); `Url.user` (add `user: ""` to a `new Url`); `set_mode` accepts directories (was an err). | Noted |

**How each story serves an agent-written network service (VI):**

| Story | Write | Review | Operate |
|---|---|---|---|
| 1 html | Mail bodies and error pages without a hand-written escaper | One audited escaper instead of one per program (vositegen's misses `'`) | — |
| 2 text | Summaries, truncated titles and validation of stored text | Control-character stripping is the guard against terminal and log injection | Readable command-line output for operators |
| 3 http | API clients build forms and queries, and follow `Location` | No concatenated query strings (kvitter's tests had no encoding); credentials never leave in a URL | — |
| 4 path | Upload and storage paths | `join_path` cannot be escaped by an absolute part | — |
| 5 fs | State files written atomically | No shell-outs (`rm -rf`) to review | A crash never leaves half a file |
| 6 retry | Clients of flaky dependencies | One correct retry loop with a budget and jitter | No synchronized retry storms |
| 7 pure | Booking, scheduling and billing APIs | Edge cases (half-open, DST) decided once | — |

Re-checked after design: unchanged. The retry change (always jitter) and the `Url` record change
are reflected in spec.md.

## Project Structure

### Documentation (this feature)

```text
specs/114-std-first-batch/
├── spec.md, plan.md, research.md, data-model.md, quickstart.md
├── contracts/functions.md
└── checklists/requirements.md
```

### Source Code (repository root)

```text
std/path.vo                 # new: base, dir, stem, ext, clean, join_path, relative, glob_match
std/text.vo                 # html_escape, html_unescape (+ generated entity match); truncate, fit, wrap, align_* by columns, is_*, has/strip_control, squish, slug, distance, closest
std/http.vo                 # Pair, Url.user, form_encode, with_query, header_in, resolve_url, parse_url, client refusal
std/web.vo                  # bearer_token, text_reply, with_response_header; private lookups → header_in
std/fs.vo                   # write_atomic, delete_tree, copy, copy_tree, walk_relative, real_path
std/workers.vo              # RetryOptions, backoff_ms, retry, supervise
std/collections.vo          # Interval, interval, overlaps, in_interval, merge_intervals, subtract_intervals
std/lists.vo                # Partition, top_k_by, unique_by, partition, chunks
std/time.vo                 # Period, parse_duration, duration_text, start_of, end_of, business days
src/text_width.c            # __text_cells (shares rt_text_width's loop), __text_letter
src/text_width_table.c      # + letter ranges (generated)
src/fs.c                    # ops: atomic write (mode text), real path; set_mode on directories
src/replay.c                # event kinds write_atomic, real_path
src/check_effects.c         # std_targets for the new fs functions
src/doc.c                   # doc_modules += path
src/vo.h, src/check_expr.c, src/rt_call.c   # the two text builtins
Makefile                    # STD_FILES += std/path.vo
tools/unicode_width.py      # + category L ranges
tools/html_entities.py      # new generator
tools/quick.sh              # areas html, path; new case names in text, http, fs, workers, time, collections
tests/std_batch.py          # cross-checks and round trips
tests/cases/library/{html_text,text_columns,http_helpers,paths,retry,intervals_lists_durations}.* (+ R0012 cases)
tests/cases/fs_steps/{operations,operations_replay}/   tests/cases/fs/operations_scope.*
docs/reference.md           # 2 rows, 2 words, cuts (R2)
CHANGELOG.md, site/docs/guide/standard-library.md
```

**Structure Decision**: the new modules are one file each, as every std module is. C changes stay in
the files that already own display width and `std.fs` operations.

## Complexity Tracking

| Addition | Why needed | Simpler alternative rejected because |
|---|---|---|
| `__text_cells` builtin | `truncate`, `wrap` and `fit_columns` must agree with `display_width` on what one character is | A vo copy of the rules drifts from the C ones; veamo's window hack is wrong for long sequences |
| Letter table (category L) | `is_letter` over every script | About 650 ranges as vo literals would be rebuilt on every call |
| Two native fs operations and event kinds | An atomic replace and resolving links need the kernel; voke shells out for them | A replacing `rename` breaks its documented refusal; `O_TMPFILE` cannot replace |
| `Url.user` record field | kvitter must see user parts, and the clients must refuse them | A second URL parser |
| Entity generator script | 253 names, checkable and regenerable | A hand-typed table cannot be checked |
