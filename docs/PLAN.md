# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.  After each step that
changes how storage is allocated or laid out, re-run the production-size
benchmarks, replace the figures in `docs/storage.md` section 2.11 (the old
ones go to `docs/history/storage.md`) and revisit the default sizes.

Edits and tumblers (scheduled 2026-12-31; measurements in
`docs/design/edit-by-descent.md` and `docs/design/tumblers.md`): fewer
operations first, then cheaper ones, then shorter ones, each sized by
measuring again (`tools/bench.py run --measure`):

1. Editing by descent: deletes, then a 2D crum's sons in V order, then rearranges (inserts done; TODO 67)
2. Variable-length tumblers in memory, sized to the operations left after 67 (TODO 9)
3. Shorter keys: the I-side walks compare relative to the node, shared prefixes in memory, then on disk (TODO 70)

Large data (scheduled 2026-12-27; design in `docs/design/large-data.md`):

4. Segment rewrites: sealing, compression (TODO 44; set aside 2026-12-29)
