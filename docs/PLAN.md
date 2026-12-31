# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.  After each step that
changes how storage is allocated or laid out, re-run the production-size
benchmarks, replace the figures in `docs/storage.md` section 2.11 (the old
ones go to `docs/history/storage.md`) and revisit the default sizes.

Large data (scheduled 2026-12-27; design in `docs/design/large-data.md`):

1. Backup and copying a live store (TODO 48)

Storage and setup (scheduled 2026-12-31):

2. The server's node address, set once when a store is created (TODO 65)
3. Block size per file; tests that pass at any block size (TODO 29)
4. Log uploads by stream address instead of a checkpoint each (TODO 64)

Large data, continued:

5. Segment rewrites: sealing, compression (TODO 44; set aside 2026-12-29)
