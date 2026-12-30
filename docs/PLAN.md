# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.  After each step that
changes how storage is allocated or laid out, re-run the production-size
benchmarks, replace the figures in `docs/storage.md` section 2.11 (the old
ones go to `docs/history/storage.md`) and revisit the default sizes.

Protocol and server (agreed 2026-12-27, reordered 2026-12-29; design in `docs/design/protocol-2.md`):

1. A simple TUI to drive the protocol (TODO 62)
2. Daemon access: loopback by default, optional Unix-domain socket (TODO 53)

Large data (scheduled 2026-12-27; design in `docs/design/large-data.md`):

3. Large-scale tests (TODO 49)
4. Backup and copying a live store (TODO 48)
5. Segment rewrites: sealing, compression (TODO 44; set aside 2026-12-29)
