# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.  After each step that
changes how storage is allocated or laid out, re-run the production-size
benchmarks, replace the figures in `docs/storage.md` section 2.11 (the old
ones go to `docs/history/storage.md`) and revisit the default sizes.

Tumbler CPU (scheduled 2026-12-31; measurements in `docs/design/tumblers.md`):

1. Fewer and cheaper per-son walks: cached sonsbytes(), an in-place absadd(), a digit count in the tumbler (TODO 69)

Large data (scheduled 2026-12-27; design in `docs/design/large-data.md`):

2. Segment rewrites: sealing, compression (TODO 44; set aside 2026-12-29)
