# Results: embedding a folder (2026-12-29)

| | Result | How it was checked |
|---|---|---|
| FR-001 | met | `tests/cases/embed_steps/folder` (what is taken and left out, serving, `vo build`, replay, `vo impact`) and `folder_errors` |
| FR-002 | met | the names are sorted, and the folder is read once for each `embed_dir` call |
| FR-003 | met | `docs/security.md` S3; the reference stays within its budget: three sentences in it were shortened |
| SC-001 | met for the 12 files the function served | a copy of `spy_vs_spy`: `show_file` is one call of `web.embedded`, and the 12 files answer with the same bytes and content types as before |
| SC-002 | met | 1,000 files of 2 KB: 38 ms against 1 ms without (median of 15) |

The 13th file, `index.html`, is the page itself, which the game sends from other routes with `embed`. It has no route under
`/web/`, before or after.

Choices made on the way:

- A deleted file is in no list of embedded files, so `vo impact` compares its path with the embedded folders.
- `embedded` adds no `Cache-Control`: the game wants `no-cache`, another program may want the opposite.
- The body is text when the file is UTF-8, whatever its ending, since that is how a response carries text.
