# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.  After each step that
changes how storage is allocated or laid out, re-run the production-size
benchmarks, replace the figures in `docs/storage.md` section 2.11 (the old
ones go to `docs/history/storage.md`) and revisit the default sizes.

Edits and tumblers (scheduled 2026-12-31; measurements in
`docs/history/algorithms.md` section 5 and `docs/history/tumblers.md`):
fewer operations first (editing by descent, done), then cheaper ones
(the inline tumblers, done), then shorter ones, each sized by measuring
again (`tools/bench.py run --measure`):

1. Typed tumblers, on the inline form (TODO 7)
2. Fix: RETRIEVEDOCVSPANSET merges only pairs of adjacent spans (the `src/orglinks.c` note in `docs/KNOWN_BUGS.md`)
3. Shorter keys: the I-side walks compare relative to the node, shared prefixes in memory, then on disk (TODO 70)

Large data (scheduled 2026-12-27; design in `docs/design/large-data.md`):

4. Segment rewrites: sealing, compression (TODO 44; set aside 2026-12-29)
