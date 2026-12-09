# Results: A worker that follows changing settings (guide)

**Spec**: [spec.md](spec.md) | **Date**: 2026-12-09

`site/docs/guide/workers.md` has the section "A worker that follows changing settings": the pattern,
an example that drains every waiting message and keeps the last, and notes on the delay bound,
`timed_out`, and restarting instead. `tests/site_examples.py` runs the example (`last token: t3`):
5 of 5 runs pass; the output depends only on message order. No toolchain, library or reference change.

For veamo: its `take_news` (`src/trouter.vo`) takes one message per round; with two renewals queued it
uses the older session for one more round. The guide's `take_news` loops until `timed_out`.
