# Results

2026-12-30. `bytes.to_gzip` (Story 1) and the step `web.compressed` (Story 2) are built. Zip files (Story 3) wait for a program, as D6 says.

## D3: which compressor

Bytes, and size against `gzip -6`:

| | Input | `gzip -6` | stb | vo's own |
|---|---|---|---|---|
| JSON, repetitive | 1,048,576 | 73,156 | 1.20 | 1.00 |
| JSON, varied | 100,000 | 36,830 | 1.31–1.32 | 1.00 |
| `docs/reference.md` | 73,522 | 27,666 | 1.33–1.34 | 1.00 |
| `std/web.vo` | 73,760 | 18,486 | 1.32–1.34 | 1.00 |
| Repeated text | 65,536 | 276 | 3.03 | 1.00 |
| Part of vo's executable | 3,145,728 | 1,502,466 | 1.20–1.21 | 1.02 |
| Random bytes | 1,048,576 | 1,048,754 | 1.00 | 1.00 |

- **stb is out**: it always uses DEFLATE's fixed codes, and is outside the 15%.
- **zlib** would give `gzip -6`'s sizes. It means vendoring its compressor and keeping it up to date. For 100 KB of varied JSON it took 3.9 ms at level 6.
- **Our own, `src/deflate.c`**, about 370 lines beside vo's own reader. It looks for matches of at least 4 bytes where zlib takes 3, which
  loses almost nothing on text and saves about half the time. Chosen.

## Success criteria

| | Result |
|---|---|
| SC-001 | 10,000 random and mutated inputs and the corpus come back through the `gzip` tool; no report from the ASan and UBSan build. The results have the same hash on x86-64, and on aarch64 and riscv64 under qemu |
| SC-002 | At most 2% larger than `gzip -6` (the executable); on text at most 0.4% |
| SC-003 | 2.1 ms for 100 KB of varied JSON on x86-64, with other work running on the machine. On a server, a compressed list of 95 KB took 3.4 ms at the median against 2.0 |
| SC-004 | GC stress at interval 1 passes on the new cases. `make test` passes, with 1,802 golden cases and 101 scripts. (Afterwards one new case was shortened, since it ran out of time under GC stress, and run again.) |

The function that limits code lengths was also run alone on 300,000 made-up counts, 136,525 of which reached the limit: every code was complete.

## Choices the spec left open

- **The step takes a path**, `compressed("/reports")`, where the spec has `compressed()`. The program then has to say where compressing is safe.
- **`Vary` is set on answers that could be compressed**, whether or not they were. Images, short answers and the like do not get it, as they are the
  same for every client.
- **`HEAD`** runs the rest of the chain as `GET`, since only the body says whether it would be compressed.
- A 206 answer is left alone: it is a part of a file.

## Found on the way

A `HEAD` answer says `Content-Length: 0`, with or without the step, where it should give the length of `GET`'s body or none. That is how
`std.http` was before, and it is not changed here.
