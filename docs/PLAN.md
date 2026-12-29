# Plan

The order in which we intend to do things, one line each; details are in
`docs/TODO.md` (numbers refer to its permanent item numbers) and
`docs/KNOWN_BUGS.md`.  Remove a line when it is done; reorder freely.
TODO items not listed here are not scheduled yet.  After each step that
changes how storage is allocated or laid out, re-run the production-size
benchmarks, replace the figures in `docs/storage.md` section 2.11 (the old
ones go to `docs/history/storage.md`) and revisit the default sizes.

Large data (scheduled 2026-12-27, moved ahead of the protocol and server work 2026-12-28; design in `docs/design/large-data.md`):

1. Requests up to 10 MB (TODO 60)
2. Local imports: cloned or copied files (TODO 45)
3. Backup and copying a live store (TODO 48)

Protocol and server (agreed 2026-12-27; design in `docs/design/protocol-2.md`):

4. Request log with replay; less frequent checkpoints (TODO 4)
5. Protocol-level tests: a C FEBE client and session files for backend and backenddaemon (TODO 19)
6. The daemon: per-connection state, bert by connection, safe signal handlers (TODO 52)
7. The daemon as a poll() event loop with per-connection buffers (TODO 15)
8. Streamed uploads into a fresh segment (TODO 61)
9. Group commit: one log sync per round of requests (TODO 51)
10. Daemon access: loopback by default, optional Unix-domain socket (TODO 53)

Large data, continued:

11. Large-scale tests (TODO 49)
12. Segment rewrites: sealing, compression (TODO 44; set aside 2026-12-29)
