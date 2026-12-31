# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.  After each step that
changes how storage is allocated or laid out, re-run the production-size
benchmarks, replace the figures in `docs/storage.md` section 2.11 (the old
ones go to `docs/history/storage.md`) and revisit the default sizes.

Storage and setup (scheduled 2026-12-31):

1. Log uploads by stream address instead of a checkpoint each (TODO 64)
2. Fix: a granfilade leaf's slab is sized for an apex record per son, though text crums need none (`slabextra()`, the `src/corediskin.c` note in `docs/KNOWN_BUGS.md`)

Tumbler representation (scheduled 2026-12-31):

3. Measure the CPU of tumbler packing, copying and comparing, and what a variable-length form would save; decides the order of TODO 9, 69 and 70 (TODO 71)

Large data (scheduled 2026-12-27; design in `docs/design/large-data.md`):

4. Segment rewrites: sealing, compression (TODO 44; set aside 2026-12-29)
