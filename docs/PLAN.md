# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.  After each step that
changes how storage is allocated or laid out, re-run the production-size
benchmarks, replace the figures in `docs/storage.md` section 2.11 (the old
ones go to `docs/history/storage.md`) and revisit the default sizes.

Error handling (scheduled 2026-12-30):

1. Restart in-process after an internal error, keeping the connections (TODO 5)

Large data (scheduled 2026-12-27; design in `docs/design/large-data.md`):

2. Large-scale tests (TODO 49)
3. Backup and copying a live store (TODO 48)
4. Segment rewrites: sealing, compression (TODO 44; set aside 2026-12-29)
