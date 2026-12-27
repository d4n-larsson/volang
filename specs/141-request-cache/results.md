# Results, phase 1: how much work repeats across requests

Measured on x86-64, 2026-12-27, with `prototype/study.patch` on `015cb2e7` (spec 140). It caches nothing. In
each worker it notes which calls of functions without effects had arguments, by contents, that the worker had
seen return before, and times three things: those calls, making the keys, and a walk over each result (in place of a copy).

## Services and traffic

- **kvitter** (PostgreSQL): five made-up users, 60 posts, then 1,500 requests over ten GET routes, one in 25 a new post.
- **vopodium** (SQLite): three made-up users, 3,000 requests over twelve GET routes, one in 50 a chat
  message. Its fetches from other sites were turned off.

Both ran from private copies, with one client and scripted requests. No user data.

## Figures

| | kvitter | vopodium |
|---|---|---|
| VM instructions in repeated calls | 94% | 81% |
| Worker CPU in repeated calls | 75–76% | 46% |
| **The same, less keys and copies** | **59–60%** | **35%** |
| CPU in the VM's loop itself (`vm_run`) | 30–32% | 10–12% |

Shares of CPU leave out the study's own work and, in kvitter, password hashing (setting up the users).
The instruction counts come from the first version of the study. The net figure is from two runs.

Where the net saving is, in percent of worker CPU:

| kvitter | | vopodium | |
|---|---|---|---|
| postgres `rewrite` (`?` to `$1` in SQL) | 19.5 | `std.sqlite.row_as` | 20.9 |
| postgres `wire.statement` | 15.6 | `std.web.json_reply` | 5.4 |
| `std.web.json_reply` | 6.2 | `extras_by_race` | 2.8 |
| `std.web.match_path` | 3.0 | `std.web.match_path` | 1.9 |
| postgres `column_index` | 2.8 | `std.json.parse_json` | 1.5 |

## What the figures leave out

- **They are ceilings.** The study remembers up to a million calls, trusts a hash, and walks a result where
  a cache would allocate a copy. D6's 16 MiB would hold less.
- **Function values count as repeatable** in the study, which spec 140's rule does not allow.
- **The traffic repeats more than real traffic**: few users, few rows, few writes. That matters for
  `json_reply` and `row_as`. It does not for `rewrite` and `wire.statement`, whose SQL is constant in the program.
- **D4 is not checked**: some of these functions may return part of an argument.

## Against D1

- Repeated work, at least 15% of the VM's instructions: **met** (94%, 81%).
- The VM at least a third of worker CPU: **not met** if the VM is its loop (30–32%, 10–12%).

The second condition was there to make sure the first one meant CPU time. The study then measured CPU time
directly, and it says the opposite: a repeated call also skips the builtins, allocation and collection it
does. By the letter of D1 this spec is closed; by what D1 was for, it goes on. **Decision (2026-12-27): fix the
functions at the top of the table first, then measure again** (below).

## The cheaper alternative

About 35% of kvitter's CPU is two functions of the postgres package working on SQL text that never changes. The package could keep
the rewritten text itself, and `row_as` could be made faster in the library. That needs no new cache, but helps only those callers.

# Results, phase 2: after fixing the functions themselves

Changed: `std.sqlite.row_as` makes a plain row's record directly (`row_record` in `src/json_derive.c`; anything
else goes the old way, so errors are the same). In the postgres package, `rewrite` passes over ordinary
bytes inline, and `wire.message` and `wire.statement` leave the copying to `std.bytes`.

## CPU per request

Ordinary builds, ten alternated rounds, medians.

| | Before | After | |
|---|---|---|---|
| vopodium, the workers | 1.45 ms | 1.10 ms | 22% less (paired) |
| kvitter, the whole test run: workers, client, sign-up hashing | 4.07 ms | 3.42 ms | 0.70 ms less (paired) |

kvitter's workers without the hashing took 1.5 to 1.8 ms in the study, so 0.70 ms is about 40% of that. This is
an estimate: the hashing and the client cannot be told apart in the ordinary build.

`query_as` of 200 rows a thousand times, SQLite's own work included: 0.22 s before, 0.12 s after.

## What still repeats

The study again, three rounds:

| | kvitter before | after | vopodium before | after |
|---|---|---|---|---|
| Worker CPU in repeated calls | 78% | 67–71% | 47% | 31–32% |
| **Less keys and copies (a ceiling)** | 60% | **41–44%** | 35% | **16–17%** |
| `vm_run` | 28–32% | 32–35% | 10–12% | 8–9% |
| Marking live objects in collections (`mark_range`) | 35–37% | 23–25% | 22–23% | 18–19% |

The largest that remain are `json_reply` (9.3% in kvitter, 5.5% in vopodium), `rewrite` (7.0%), `match_path`
(6.4%, 1.6%), `data_row` (3.9%) and `extras_by_race` (3.2%), then many small ones.
The limits listed for phase 1 apply here too.

# Results, phase 3: after the collector change

Measured on 2026-12-27, the same services, traffic and study as before, four alternated rounds. **Before** is `c349a8c0`
(phase 2's "after"). **Now** is 0.42.2, whose collections no longer read the program's own syntax and types. **Now,
spec 140's rule** also leaves out functions that call function values, as a real cache would have to.

| | kvitter before | now | now, 140's rule | vopodium before | now | now, 140's rule |
|---|---|---|---|---|---|---|
| Worker CPU in repeated calls | 68–70% | 64–67% | 63–64% | 31–33% | 19–21% | 15–18% |
| **Less keys and copies (a ceiling)** | 42–43% | **31–33%** | **31–32%** | 17–18% | **10%** | **8%** |
| `mark_range` (collections) | 22–23% | 1–2% | 1–2% | 19–20% | 1–2% | 1–2% |

"Before" gives phase 2's figures again, so the three can be compared.

- **A third of the saving was collection.** A repeated call allocates, and collections were dear. They no longer are.
- **What is left in kvitter is spread out**: `json_reply` 9%, `rewrite` 5%, `time_of` 3%, `data_row` 3%, then
  under 2% each. `json_reply` and `data_row` repeat because five users read the same 60 posts. In real traffic
  they repeat less.
- **It is still a ceiling**, for the reasons listed in phase 1, except for function values, which the third column settles.
- In time, the ceiling is about 0.3 ms of a request in kvitter and 0.07 ms in vopodium.

**Decision (2026-12-27): closed.** A cache across requests needs keys by contents, copies in and out, a memory bound per
worker and rules for what may be kept. For services like vopodium that buys at most 8%. In kvitter the largest
part that does not depend on the traffic is `rewrite`, whose SQL is constant: the package can keep that itself.
